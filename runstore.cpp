#include "runstore.h"
#include "domain.h"
#include <QSqlError>
#include <QSqlQuery>

using namespace StoreSql;

namespace
{
// 从 r 终态提取测量与身份字段，形成用于幂等核对的结果内容。
QJsonObject envelope(const QJsonObject &r)
{
    // 收集决定终态身份和测量内容的规范字段。
    QJsonObject out;
    for (const char *key : {"runId", "stationId", "sn", "recipeVersion", "outcome"})
        out[key] = r[key];
    // 收集仅含步骤编号和测量值的原始步骤列表。
    QJsonArray steps;
    for (const auto &v : r["steps"].toArray())
    {
        // 取出单个测量步骤，去除不参与终态核对的附加字段。
        const auto s = v.toObject();
        steps.append(QJsonObject{{"stepId", s["stepId"]}, {"value", s["value"]}});
    }
    out["steps"] = steps;
    return out;
}
} // namespace

RunStore::RunStore(QSqlDatabase &database, const bool &ready, QObject *parent)
    : DatabaseStore(database, ready, parent)
{
}

void RunStore::reserveRun(const QJsonObject &request)
{
    if (!checkThread())
        return;
    // 保存测试预约校验或数据库写入失败的原因。
    QString error;
    if (!ready(&error) || !Domain::validateRun(request, &error) || !begin(&error))
    {
        emit runReserved(request, false, error);
        return;
    }
    // 记录本次预约事务是否可以提交。
    bool ok = false;
    {
        // 读取已发布配方的摘要，核对请求绑定的内容。
        QSqlQuery recipe(m_db);
        recipe.prepare("SELECT sha256 FROM recipes WHERE version=?");
        recipe.addBindValue(request["recipeVersion"].toString());
        // 停用工位即使被其他调用绕过界面也不能预约。
        QSqlQuery suspension(m_db);
        suspension.prepare("SELECT 1 FROM station_suspensions WHERE station_id=?");
        suspension.addBindValue(request["stationId"].toInt());
        if (!exec(suspension, &error))
        {
            m_db.rollback();
            emit runReserved(request, false, error);
            return;
        }
        if (suspension.next())
        {
            m_db.rollback();
            emit runReserved(request, false, QStringLiteral("工位已停用，需管理员确认复位后启用"));
            return;
        }
        suspension.finish();
        if (exec(recipe, &error) && recipe.next() &&
            recipe.value(0).toString() == Domain::recipeHash(request["recipe"].toObject()))
        {
            recipe.finish();
            // 插入测试身份和预约占用记录。
            QSqlQuery q(m_db);
            q.prepare("INSERT INTO "
                      "runs(run_id,station_id,sn,recipe_version,request_json,execution,verdict,"
                      "started_at) VALUES(?,?,?,?,?,'RESERVED','PENDING',?)");
            q.addBindValue(request["runId"].toString());
            q.addBindValue(request["stationId"].toInt());
            q.addBindValue(request["sn"].toString());
            q.addBindValue(request["recipeVersion"].toString());
            q.addBindValue(json(request));
            q.addBindValue(now());
            ok = exec(q, &error);
        }
        else if (error.isEmpty())
            error = QStringLiteral("配方未发布或其版本内容与发布记录不一致");
    }
    if (ok)
        ok = commit(&error);
    else
        m_db.rollback();
    emit runReserved(request, ok, error);
}

void RunStore::saveResult(const QJsonObject &result)
{
    if (!checkThread())
        return;
    // error 保存失败原因，verdict 保存按绑定配方计算的总判定。
    QString error, verdict;
    // 保存通过本地规则复核后的步骤明细。
    QJsonArray evaluated;
    // 在原始终态上附加本地判定，作为归档成功的回报。
    QJsonObject enriched = result;
    // ok 表示事务成功，duplicate 表示该 runId 的相同终态已存在。
    bool ok = false, duplicate = false;
    if (!begin(&error))
    {
        emit resultSaved(result, false, false, error);
        return;
    }
    {
        // 封装一次终态事务的校验、去重以及各表写入操作。
        const auto write = [&]() -> bool
        {
            // 人工结算的运行保持 UNKNOWN，迟到终态不能覆盖处置记录。
            QSqlQuery resolution(m_db);
            resolution.prepare("SELECT 1 FROM manual_resolutions WHERE run_id=?");
            resolution.addBindValue(result["runId"].toString());
            if (!exec(resolution, &error))
                return false;
            if (resolution.next())
            {
                error = QStringLiteral("该测试已人工结算，拒绝迟到终态覆盖");
                return false;
            }
            resolution.finish();
            // 读取 runId 对应的原始测试请求快照。
            QSqlQuery run(m_db);
            run.prepare("SELECT request_json FROM runs WHERE run_id=?");
            run.addBindValue(result["runId"].toString());
            if (!exec(run, &error))
                return false;
            if (!run.next())
            {
                error = QStringLiteral("终态没有对应的已持久化测试身份");
                return false;
            }
            // 还原已预约的测试身份和配方，防止使用当前配方重新解释旧结果。
            const auto request = parse(run.value(0));
            run.finish();
            if (!Domain::evaluate(request, result, &evaluated, &verdict, &error))
                return false;
            // 保存规范终态文本，用于比较同一 runId 的重复或冲突结果。
            const auto bytes = json(envelope(result));
            // 查询该测试编号是否已经保存过结果。
            QSqlQuery existing(m_db);
            existing.prepare("SELECT envelope_json FROM results WHERE run_id=?");
            existing.addBindValue(result["runId"].toString());
            if (!exec(existing, &error))
                return false;
            if (existing.next())
            {
                duplicate = existing.value(0).toString() == bytes;
                if (!duplicate)
                    error = QStringLiteral("同一测试编号的终态内容冲突，拒绝覆盖原始结果");
                return duplicate;
            }
            existing.finish();
            // 写入终态内容并更新运行的执行和质量状态。
            QSqlQuery q(m_db);
            q.prepare("INSERT INTO results(run_id,envelope_json,verdict) VALUES(?,?,?)");
            q.addBindValue(result["runId"].toString());
            q.addBindValue(bytes);
            q.addBindValue(verdict);
            if (!exec(q, &error))
                return false;
            for (qsizetype i = 0; i < evaluated.size(); ++i)
            {
                // 保存当前已复核步骤的限值、测量值与判定。
                const auto s = evaluated[i].toObject();
                // 向步骤表插入一条完整追溯明细。
                QSqlQuery step(m_db);
                step.prepare("INSERT INTO steps(run_id,step_index,step_id,label,unit,min_value,"
                             "max_value,value,passed) VALUES(?,?,?,?,?,?,?,?,?)");
                step.addBindValue(result["runId"].toString());
                step.addBindValue(int(i));
                step.addBindValue(s["stepId"].toString());
                step.addBindValue(s["label"].toString());
                step.addBindValue(s["unit"].toString());
                step.addBindValue(s["min"].toDouble());
                step.addBindValue(s["max"].toDouble());
                step.addBindValue(s["value"].toDouble());
                step.addBindValue(s["passed"].toBool() ? 1 : 0);
                if (!exec(step, &error))
                    return false;
            }
            q.prepare(
                "UPDATE runs SET execution=?,verdict=?,finished_at=?,reason=CASE WHEN EXISTS("
                "SELECT 1 FROM operational_events WHERE operational_events.run_id=runs.run_id "
                "AND action='TIMEOUT') THEN reason ELSE '' END,recovery_pending=0 "
                "WHERE run_id=?");
            q.addBindValue(result["outcome"] == "cancelled" ? "CANCELLED" : "COMPLETED");
            q.addBindValue(verdict);
            q.addBindValue(now());
            q.addBindValue(result["runId"].toString());
            return exec(q, &error);
        };
        ok = write();
    }
    if (ok)
        ok = commit(&error);
    else
        m_db.rollback();
    if (ok)
    {
        enriched["evaluatedSteps"] = evaluated;
        enriched["verdict"] = verdict;
    }
    emit resultSaved(enriched, ok, ok && duplicate, error);
}

void RunStore::markInterrupted(const QString &id, const QString &reason)
{
    if (!checkThread())
        return;
    // 保存中断记录事务失败的原因，供保持占用并重试。
    QString error;
    if (!begin(&error))
    {
        emit operationError(error);
        emit runInterrupted(id, false, error);
        return;
    }
    // 记录中断状态更新是否成功并可提交。
    bool ok;
    {
        // 将目标运行更新为中断，并解除已核对的恢复占用。
        QSqlQuery q(m_db);
        q.prepare("UPDATE runs SET "
                  "execution='INTERRUPTED',verdict='UNKNOWN',finished_at=?,reason=?,recovery_"
                  "pending=0 WHERE run_id=? AND (execution='RESERVED' OR recovery_pending=1)");
        q.addBindValue(now());
        q.addBindValue(reason.left(1000));
        q.addBindValue(id);
        ok = exec(q, &error);
    }
    if (ok)
        ok = commit(&error);
    else
        m_db.rollback();
    if (!ok)
        emit operationError(error);
    emit runInterrupted(id, ok, error);
}
