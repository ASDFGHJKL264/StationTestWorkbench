#include "maintenancestore.h"
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>

using namespace StoreSql;

namespace
{
// 限制维护输入长度并拒绝控制字符，避免审计内容被截断或混淆。
bool maintenanceText(const QString &text, int minimum, int maximum)
{
    if (text.trimmed().size() < minimum || text.size() > maximum)
        return false;
    for (const auto character : text)
        if (!character.isPrint())
            return false;
    return true;
}
} // namespace

MaintenanceStore::MaintenanceStore(QSqlDatabase &database, const bool &ready, QObject *parent)
    : DatabaseStore(database, ready, parent)
{
}

bool MaintenanceStore::insertAudit(const QString &actor, const QString &action,
                                   const QString &runId, int stationId, const QString &reason,
                                   QString *error)
{
    // 审计与业务变更复用调用者事务，保证不会只改状态而漏记操作。
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO operational_events(occurred_at,actor,action,run_id,station_id,"
                  "reason) VALUES(?,?,?,?,?,?)");
    query.addBindValue(now());
    query.addBindValue(actor);
    query.addBindValue(action);
    query.addBindValue(runId.isNull() ? QStringLiteral("") : runId);
    query.addBindValue(stationId);
    query.addBindValue(reason);
    return exec(query, error);
}

void MaintenanceStore::queryMaintenance()
{
    if (!checkThread())
        return;
    // 保存维护读取失败原因及待回报的三个列表。
    QString error;
    // 分别收集待核对任务、审计记录和停用工位。
    QJsonArray exceptions, audit, suspended;
    if (!ready(&error))
    {
        emit operationError(error);
        return;
    }
    // 统一读取未结算运行，已归档结果不进入人工处置候选。
    QSqlQuery query(m_db);
    if (!query.exec("SELECT station_id,run_id,sn,execution,verdict,reason,recovery_pending,"
                    "started_at FROM runs WHERE execution='RESERVED' OR recovery_pending=1 "
                    "ORDER BY id DESC"))
    {
        emit operationError(query.lastError().text());
        return;
    }
    while (query.next())
        exceptions.append(QJsonObject{{"stationId", query.value(0).toInt()},
                                      {"runId", query.value(1).toString()},
                                      {"sn", query.value(2).toString()},
                                      {"execution", query.value(3).toString()},
                                      {"verdict", query.value(4).toString()},
                                      {"reason", query.value(5).toString()},
                                      {"recoveryPending", query.value(6).toBool()},
                                      {"startedAt", query.value(7).toString()}});
    query.finish();
    if (!query.exec("SELECT station_id,run_id,reason FROM station_suspensions ORDER BY station_id"))
    {
        emit operationError(query.lastError().text());
        return;
    }
    while (query.next())
        suspended.append(QJsonObject{{"stationId", query.value(0).toInt()},
                                     {"runId", query.value(1).toString()},
                                     {"reason", query.value(2).toString()}});
    query.finish();
    if (!query.exec("SELECT occurred_at,actor,action,run_id,station_id,reason FROM "
                    "operational_events ORDER BY id DESC LIMIT 100"))
    {
        emit operationError(query.lastError().text());
        return;
    }
    while (query.next())
        audit.append(QJsonObject{{"occurredAt", query.value(0).toString()},
                                 {"actor", query.value(1).toString()},
                                 {"action", query.value(2).toString()},
                                 {"runId", query.value(3).toString()},
                                 {"stationId", query.value(4).toInt()},
                                 {"reason", query.value(5).toString()}});
    emit maintenanceReady(QJsonObject{
        {"exceptions", exceptions}, {"audit", audit}, {"suspendedStations", suspended}});
}

void MaintenanceStore::resolveManually(int stationId, const QString &runId, const QString &actor,
                                       const QString &reason, bool confirmedStopped)
{
    if (!checkThread())
        return;
    // 接收校验或事务失败原因，失败时保留全部占用与原记录。
    QString error;
    if (stationId < 1 || stationId > 4 || !maintenanceText(runId, 1, 64) ||
        !maintenanceText(actor, 1, 80) || !maintenanceText(reason, 5, 1000) || !confirmedStopped)
    {
        emit manualDispositionSaved(
            stationId, runId, false,
            QStringLiteral("人工处置须确认设备已停止，并填写操作者及至少5字原因"));
        return;
    }
    if (!begin(&error))
    {
        emit manualDispositionSaved(stationId, runId, false, error);
        return;
    }
    // 将状态、人工结算、停用和审计作为不可分割的事务。
    const auto resolve = [&]() -> bool
    {
        // 只允许处置尚未归档且身份一致的未结算运行。
        QSqlQuery query(m_db);
        query.prepare("SELECT execution,recovery_pending,EXISTS(SELECT 1 FROM results WHERE "
                      "results.run_id=runs.run_id) FROM runs WHERE run_id=? AND station_id=?");
        query.addBindValue(runId);
        query.addBindValue(stationId);
        if (!exec(query, &error))
            return false;
        if (!query.next() ||
            (query.value(0).toString() != "RESERVED" && !query.value(1).toBool()) ||
            query.value(2).toBool())
        {
            error = QStringLiteral("测试已结算或已有真实结果，拒绝人工覆盖");
            return false;
        }
        query.finish();
        query.prepare("UPDATE runs SET execution='INTERRUPTED',verdict='UNKNOWN',finished_at=?,"
                      "reason=?,recovery_pending=0 WHERE run_id=? AND station_id=?");
        query.addBindValue(now());
        query.addBindValue(QStringLiteral("人工结算：") + reason);
        query.addBindValue(runId);
        query.addBindValue(stationId);
        if (!exec(query, &error))
            return false;
        query.prepare("INSERT INTO manual_resolutions(run_id,actor,reason,resolved_at) "
                      "VALUES(?,?,?,?)");
        query.addBindValue(runId);
        query.addBindValue(actor);
        query.addBindValue(reason);
        query.addBindValue(now());
        if (!exec(query, &error))
            return false;
        query.prepare(
            "INSERT INTO station_suspensions(station_id,run_id,actor,reason,created_at) "
            "VALUES(?,?,?,?,?) ON CONFLICT(station_id) DO UPDATE SET run_id=excluded."
            "run_id,actor=excluded.actor,reason=excluded.reason,created_at=excluded.created_at");
        query.addBindValue(stationId);
        query.addBindValue(runId);
        query.addBindValue(actor);
        query.addBindValue(reason);
        query.addBindValue(now());
        return exec(query, &error) &&
               insertAudit(actor, "MANUAL_RESOLUTION", runId, stationId, reason, &error);
    };
    // 仅在四部分全部成功后提交并通知网络线程释放旧运行。
    bool ok = resolve();
    if (ok)
        ok = commit(&error);
    else
        m_db.rollback();
    emit manualDispositionSaved(stationId, runId, ok, error);
}

void MaintenanceStore::resumeStation(int stationId, const QString &actor, const QString &reason)
{
    if (!checkThread())
        return;
    // 保存启用校验或事务的失败原因。
    QString error;
    if (stationId < 1 || stationId > 4 || !maintenanceText(actor, 1, 80) ||
        !maintenanceText(reason, 5, 1000))
    {
        emit stationResumed(stationId, false,
                            QStringLiteral("启用工位须填写操作者及至少5字复位说明"));
        return;
    }
    if (!begin(&error))
    {
        emit stationResumed(stationId, false, error);
        return;
    }
    // 在同一事务中读出原关联、解除停用并保存审计。
    bool ok = false;
    {
        // 工位尚有未结算运行时不能单独解除停用，避免界面与设备准入失配。
        QSqlQuery active(m_db);
        active.prepare("SELECT 1 FROM runs WHERE station_id=? AND "
                       "(execution='RESERVED' OR recovery_pending=1) LIMIT 1");
        active.addBindValue(stationId);
        if (!exec(active, &error) || active.next())
        {
            if (error.isEmpty())
                error = QStringLiteral("该工位仍有未结算测试，请先核对或人工结算");
            active.finish();
            m_db.rollback();
            emit stationResumed(stationId, false, error);
            return;
        }
        active.finish();
        // 取得停用关联的旧运行编号，保留启用动作的追溯身份。
        QSqlQuery query(m_db);
        query.prepare("SELECT run_id FROM station_suspensions WHERE station_id=?");
        query.addBindValue(stationId);
        if (exec(query, &error) && query.next())
        {
            // 保存恢复启用所对应的原停用运行编号。
            const auto runId = query.value(0).toString();
            query.finish();
            query.prepare("DELETE FROM station_suspensions WHERE station_id=?");
            query.addBindValue(stationId);
            ok = exec(query, &error) &&
                 insertAudit(actor, "RESUME_STATION", runId, stationId, reason, &error);
        }
        else if (error.isEmpty())
            error = QStringLiteral("该工位未被停用");
    }
    if (ok)
        ok = commit(&error);
    else
        m_db.rollback();
    emit stationResumed(stationId, ok, error);
}

void MaintenanceStore::recordTimeout(const QString &runId, int stationId, const QString &reason)
{
    if (!checkThread() || !m_ready)
        return;
    // 保存超时审计失败原因；短暂写锁冲突会稍后重试。
    QString error;
    if (!maintenanceText(runId, 1, 64) || stationId < 1 || stationId > 4 ||
        !maintenanceText(reason, 1, 1000))
    {
        emit operationError(QStringLiteral("超时审计参数无效"));
        return;
    }
    // 确认同一次超时没有重复审计，并关联到真实预约身份。
    bool ok = begin(&error);
    if (ok)
    {
        // 查询超时事件是否已在前次尝试中提交。
        QSqlQuery query(m_db);
        query.prepare("SELECT 1 FROM operational_events WHERE run_id=? AND action='TIMEOUT'");
        query.addBindValue(runId);
        ok = exec(query, &error);
        if (ok && query.next())
        {
            query.finish();
            m_db.rollback();
            return;
        }
        query.finish();
        if (ok)
        {
            query.prepare("UPDATE runs SET reason=? WHERE run_id=? AND station_id=? AND NOT "
                          "EXISTS(SELECT 1 FROM manual_resolutions WHERE run_id=?)");
            query.addBindValue(reason);
            query.addBindValue(runId);
            query.addBindValue(stationId);
            query.addBindValue(runId);
            ok = exec(query, &error);
            if (ok && query.numRowsAffected() != 1)
            {
                query.finish();
                m_db.rollback();
                return;
            }
        }
        if (ok)
            ok = insertAudit("system", "TIMEOUT", runId, stationId, reason, &error);
        if (ok)
            ok = commit(&error);
        else
            m_db.rollback();
    }
    if (!ok)
    {
        emit operationError(QStringLiteral("超时审计待重试：") + error);
        QTimer::singleShot(1000, this, [this, runId, stationId, reason]
                           { recordTimeout(runId, stationId, reason); });
    }
}

void MaintenanceStore::recordStationSuspension(int stationId, const QString &runId,
                                               const QString &reason)
{
    if (!checkThread() || !m_ready)
        return;
    // 保存自动隔离持久化的失败原因。
    QString error;
    if (stationId < 1 || stationId > 4 || !maintenanceText(runId, 1, 64) ||
        !maintenanceText(reason, 1, 1000))
        return;
    // 保存安全隔离和审计，确保重启后仍不能向旧设备准入。
    bool ok = begin(&error);
    if (ok)
    {
        // 避免同一旧设备反复连接时产生重复隔离记录。
        QSqlQuery query(m_db);
        query.prepare("INSERT OR IGNORE INTO station_suspensions(station_id,run_id,actor,reason,"
                      "created_at) VALUES(?,?,'system',?,?)");
        query.addBindValue(stationId);
        query.addBindValue(runId);
        query.addBindValue(reason);
        query.addBindValue(now());
        ok = exec(query, &error);
        if (ok && query.numRowsAffected() > 0)
            ok = insertAudit("system", "STATION_SUSPENDED", runId, stationId, reason, &error);
        if (ok)
            ok = commit(&error);
        else
            m_db.rollback();
    }
    if (!ok)
    {
        emit operationError(QStringLiteral("工位隔离待重试：") + error);
        QTimer::singleShot(1000, this, [this, stationId, runId, reason]
                           { recordStationSuspension(stationId, runId, reason); });
    }
}

void MaintenanceStore::recordAudit(const QString &actor, const QString &action,
                                   const QString &runId, int stationId, const QString &reason)
{
    if (!checkThread())
        return;
    // 接收维护审计校验或写入失败原因。
    QString error;
    if (!maintenanceText(actor, 1, 80) || !maintenanceText(action, 1, 80) ||
        (!runId.isEmpty() && !maintenanceText(runId, 1, 64)) || stationId < 0 || stationId > 4 ||
        !maintenanceText(reason, 1, 1000))
    {
        emit operationError(QStringLiteral("维护审计参数无效"));
        return;
    }
    if (!begin(&error))
    {
        emit operationError(error);
        return;
    }
    if (!insertAudit(actor, action, runId, stationId, reason, &error))
        m_db.rollback();
    else if (commit(&error))
        return;
    emit operationError(error);
}
