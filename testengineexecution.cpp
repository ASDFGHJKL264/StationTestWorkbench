#include "testengine.h"
#include "domain.h"
#include <cmath>

// 从测试准入、下发到测量进度、终态归档和设备确认的执行流程。
void TestEngine::previewRecipe(int stationId, const QJsonObject &recipe)
{
    if (m_stopping || !Domain::validateRecipe(recipe))
        return;
    // 查找需要更新只读配方预览的工位连接。
    const auto found = m_links.find(stationId);
    if (found == m_links.end())
        return;
    // 引用目标工位连接，更新其预览缓存并按需发送。
    auto &link = *found->second;
    if (link.recipePreview == recipe)
        return;
    link.recipePreview = recipe;
    if (link.online)
        send(link, "recipePreview", {{"recipe", recipe}});
}

void TestEngine::requestStart(const QJsonObject &run)
{
    if (m_stopping || m_restorePaused)
        return;
    // 接收测试请求身份及配方校验失败的原因。
    QString error;
    if (!Domain::validateRun(run, &error))
    {
        emit logMessage(error, true);
        return;
    }
    // 按测试请求中的工位编号定位连接状态。
    const auto found = m_links.find(run["stationId"].toInt());
    if (found == m_links.end())
        return;
    // 引用目标工位的连接和运行状态。
    auto &l = *found->second;
    // 标记该工位是否存在尚未提交的结果，防止重复准入。
    bool pending = false;
    for (const auto &item : m_results)
        if (item.result["stationId"].toInt() == l.endpoint.stationId)
            pending = true;
    if (!l.online || !l.run.isEmpty() || !l.remoteRun.isEmpty() || !l.ackPending.isEmpty() ||
        l.interrupting || pending || l.safetySuspended || l.manualPending || m_restorePaused)
    {
        emit logMessage(QStringLiteral("工位未就绪或仍有未结算测试"), true);
        return;
    }
    l.run = run;
    l.dispatched = false;
    l.cancelling = false;
    l.awaitingAck = false;
    l.remoteUnknown = false;
    l.timing.reset();
    l.timeoutCancelSent = false;
    resetReconciliation(l);
    l.lastQueryAt = -1000;
    l.progress = {};
    l.archivedResult = {};
    l.view = {{"stationId", l.endpoint.stationId},
              {"runId", run["runId"]},
              {"sn", run["sn"]},
              {"recipeVersion", run["recipeVersion"]},
              {"recipe", run["recipe"]},
              {"stored", false},
              {"verdict", "PENDING"}};
    for (const auto &v : run["recipe"].toObject()["steps"].toArray())
    {
        // 将配方步骤转换为新测试的初始进度行。
        auto row = v.toObject();
        row["stepId"] = row.take("id");
        l.progress.append(row);
    }
    publish(l, QStringLiteral("准备测试"), QStringLiteral("先持久化产品与配方身份，再下发动作"));
    emit reserveRequested(run);
}

void TestEngine::reserved(const QJsonObject &run, bool ok, const QString &error)
{
    // 查找预约回报所属的工位连接。
    const auto found = m_links.find(run["stationId"].toInt());
    if (found == m_links.end())
        return;
    // 引用预约回报对应的连接，核对 runId 后决定是否下发。
    auto &l = *found->second;
    if (l.run.value("runId") != run["runId"])
        return;
    if (!ok)
    {
        l.run = {};
        publish(l, QStringLiteral("创建失败"), error);
        emit logMessage(error, true);
        return;
    }
    if (!l.online)
    {
        clearUnknown(l, QStringLiteral("持久化后工位已断开，未发送测试动作"));
        return;
    }
    l.dispatched = true;
    l.awaitingAck = true;
    l.startDeadline = m_clock.elapsed() + 3000;
    l.startSequence = send(l, "start", {{"run", run}});
    if (l.startSequence)
        armExecutionTimeouts(l);
    publish(l, QStringLiteral("等待受理"), QStringLiteral("已记录测试身份，等待工位ACK"));
}

bool TestEngine::isCurrentRun(const Link &l, const QString &runId) const
{
    if (!l.run.isEmpty())
        return l.run.value("runId").toString() == runId;
    return l.remoteRun == runId ||
           (l.remoteRun.isEmpty() && l.view.value("runId").toString() == runId);
}

void TestEngine::receiveResultConfirmed(Link &l, const QJsonObject &m)
{
    if (m["runId"].toString() != l.ackPending || l.ackPending.isEmpty())
        return;
    l.ackPending.clear();
    if (l.remoteRun == m["runId"].toString())
        l.remoteRun.clear();
    if (!l.remoteRun.isEmpty())
    {
        l.reconciling = true;
        query(l, l.remoteRun);
        publish(l, QStringLiteral("设备仍有其他测试，保持占用"),
                QStringLiteral("已确认归档，但设备仍占用测试 %1，继续只读核对").arg(l.remoteRun));
    }
    else
        publish(l, {}, QStringLiteral("归档已提交，工位已持久化确认，可进行下一次测试"));
    return;
}

void TestEngine::receiveAccepted(Link &l, const QJsonObject &m)
{
    if (l.run.isEmpty() || !l.dispatched || m["runId"] != l.run.value("runId") ||
        m["sequence"].toDouble() != l.startSequence || !l.awaitingAck)
        return;
    l.awaitingAck = false;
    if (!m["accepted"].toBool())
    {
        clearUnknown(l, QStringLiteral("工位明确拒绝测试：") + m["reason"].toString());
        return;
    }
    publish(l, l.cancelling ? QStringLiteral("取消处理中") : QStringLiteral("执行中"),
            QStringLiteral("命令已受理，等待实际步骤和终态"));
    return;
}

void TestEngine::receiveProgress(Link &l, const QJsonObject &m)
{
    if (l.run.isEmpty() || !l.dispatched || m["runId"] != l.run.value("runId") ||
        m_results.contains(l.run.value("runId").toString()))
        return;
    // 保存进度报文中的步骤位置，用于对应配方规则。
    const int index = m["stepIndex"].toInt(-1);
    // 读取当前运行绑定的步骤规则，防止按其他配方解释测量值。
    const auto rules = l.run["recipe"].toObject()["steps"].toArray();
    if (!m["stepIndex"].isDouble() || m["stepIndex"].toDouble() != index || index < 0 ||
        index >= rules.size() || m["stepId"] != rules[index].toObject()["id"] ||
        !m["value"].isDouble() || !std::isfinite(m["value"].toDouble()))
        return;
    l.timing.recordProgress(index, m_clock.elapsed());
    // 取出对应进度行，准备更新测量值及本地判定。
    auto row = l.progress[index].toObject();
    row["value"] = m["value"];
    row["passed"] = m["value"].toDouble() >= row["min"].toDouble() &&
                    m["value"].toDouble() <= row["max"].toDouble();
    l.progress[index] = row;
    publish(l, l.cancelling ? QStringLiteral("取消处理中") : QStringLiteral("执行中"));
    return;
}

void TestEngine::terminal(Link &l, const QJsonObject &result)
{
    // 取出终态测试编号，用于核对归属、重复结果和冲突。
    const auto id = result["runId"].toString();
    if (id.isEmpty() || id.size() > 64 || result["stationId"].toInt() != l.endpoint.stationId)
        return;
    if (m_closedRunIds.contains(id))
    {
        suspendForClosedRun(l, id);
        return;
    }
    if (id != l.run.value("runId").toString() && id != l.remoteRun &&
        id != l.view["runId"].toString())
    {
        emit logMessage(QStringLiteral("拒绝不属于当前工位会话的迟到/未知测试结果"), true);
        return;
    }
    if (!l.archivedResult.isEmpty() && id == l.archivedResult.value("runId").toString())
    {
        if (Domain::canonical(l.archivedResult) != Domain::canonical(result))
        {
            emit logMessage(QStringLiteral("已归档测试收到冲突终态，拒绝覆盖并保留原结果"), true);
            return;
        }
        send(l, "resultAck", {{"runId", id}});
        return;
    }
    if (m_results.contains(id))
    {
        if (Domain::canonical(m_results[id].result) != Domain::canonical(result))
            emit logMessage(QStringLiteral("同一测试编号收到冲突终态，拒绝覆盖"), true);
        return;
    }
    if (m_results.size() >= 8)
    {
        emit logMessage(QStringLiteral("结果暂存额度已满，保留远端待确认结果并停止准入"), true);
        return;
    }
    const bool current = isCurrentRun(l, id);
    if (!l.run.isEmpty() && l.run.value("runId") == result["runId"])
    {
        // 接收按运行配方重新计算的步骤测量和判定。
        QJsonArray evaluated;
        // verdict 保存本地总判定，error 保存终态校验失败原因。
        QString verdict, error;
        if (!Domain::evaluate(l.run, result, &evaluated, &verdict, &error))
        {
            emit logMessage(error, true);
            return;
        }
        l.progress = evaluated;
        l.view["verdict"] = verdict;
        l.view["stored"] = false;
        l.awaitingAck = false;
    }
    if (current)
    {
        l.remoteUnknown = false;
        clearExecutionTimeouts(l);
        resetReconciliation(l);
    }
    m_results.insert(id, {result, true, 0});
    publish(l, current ? QStringLiteral("等待归档") : QString(),
            current ? QStringLiteral("已收到测试终态，事务提交前不确认结果") : QString());
    emit saveRequested(result);
}

void TestEngine::resultSaved(const QJsonObject &result, bool ok, bool duplicate,
                             const QString &error)
{
    // 取出数据库回报所属的测试编号。
    const auto id = result["runId"].toString();
    // 定位尚待确认的终态缓存，失败时保留并安排重试。
    auto pending = m_results.find(id);
    if (pending == m_results.end())
        return;
    // 定位归档回报所属的工位连接。
    const auto found = m_links.find(result["stationId"].toInt());
    if (found == m_links.end())
        return;
    // 引用对应连接，更新归档状态及远端确认流程。
    auto &l = *found->second;
    if (!ok)
    {
        pending->writing = false;
        pending->retryAt = m_clock.elapsed() + 1000;
        if (isCurrentRun(l, id))
            publish(l, QStringLiteral("保存失败，待重试"), error);
        emit logMessage(QStringLiteral("终态未确认，等待重新提交：") + error, true);
        return;
    }
    // 保留待提交终态原文，供后续重复终态进行内容核对。
    const auto archived = pending->result;
    send(l, "resultAck", {{"runId", id}});
    m_results.erase(pending);
    if (isCurrentRun(l, id))
    {
        // 接收归档后用于界面显示的已判定步骤列表。
        QJsonArray evaluated;
        // verdict 保存最终质量判定，ignored 接收已完成校验后的备用错误输出。
        QString verdict, ignored;
        if (!l.run.isEmpty())
            Domain::evaluate(l.run, result, &evaluated, &verdict, &ignored);
        else
        {
            evaluated = result["evaluatedSteps"].toArray();
            verdict = result["verdict"].toString("UNKNOWN");
        }
        l.view["runId"] = id;
        l.view["sn"] = result["sn"];
        l.view["recipeVersion"] = result["recipeVersion"];
        l.view["verdict"] = verdict;
        l.view["stored"] = true;
        l.archivedResult = archived;
        if (!evaluated.isEmpty())
            l.progress = evaluated;
        l.interrupting = false;
        l.interruptionWriting = false;
        l.interruptionRetryAt = 0;
        l.interruptionReason.clear();
        resetReconciliation(l);
        l.run = {};
        if (l.remoteRun.isEmpty() || l.remoteRun == id)
            l.remoteRun = id;
        l.ackPending = id;
        l.ackDeadline = m_clock.elapsed() + 500;
        if (l.remoteUnknown && l.remoteRun == id)
        {
            l.remoteRun.clear();
            l.ackPending.clear();
        }
        l.awaitingAck = false;
        l.dispatched = false;
        l.cancelling = false;
        publish(l,
                result["outcome"] == "cancelled" ? QStringLiteral("已取消并归档")
                                                 : QStringLiteral("已完成并归档"),
                duplicate ? QStringLiteral("重复结果已核对，等待工位确认")
                          : QStringLiteral("事务提交成功，等待工位持久化确认"));
    }
    else
        // 旧归档回报只刷新队列门禁，不覆盖另一轮测试的界面或计时。
        publish(l);
    emit logMessage(
        QStringLiteral("测试 %1 归档%2")
            .arg(id, duplicate ? QStringLiteral("已存在，重复确认") : QStringLiteral("成功")),
        false);
}

void TestEngine::cancel(int stationId)
{
    // 查找用户请求取消的目标工位。
    const auto found = m_links.find(stationId);
    if (found == m_links.end())
        return;
    // 引用目标连接，检查取消资格并发送取消请求。
    auto &l = *found->second;
    if (!l.online || l.run.isEmpty() || !l.dispatched || l.cancelling || l.interrupting ||
        l.safetySuspended || l.manualPending || m_restorePaused ||
        m_results.contains(l.run.value("runId").toString()))
        return;
    l.cancelling = true;
    l.cancelDeadline = m_clock.elapsed() + 3000;
    send(l, "cancel", {{"runId", l.run.value("runId")}});
    publish(l, QStringLiteral("取消处理中"),
            QStringLiteral("已请求取消，等待工位真实终态；不把点击当作停止完成"));
}
