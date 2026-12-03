#include "testengine.h"
#include <QTcpSocket>

// 断线只读核对、人工结算、迟到结果隔离和数据恢复期间的接入门禁。
void TestEngine::loadSafetyState(const QJsonArray &closedRuns, const QJsonArray &suspendedStations)
{
    if (m_timer)
    {
        emit logMessage(QStringLiteral("工位接入后不能覆盖安全处置状态"), true);
        return;
    }
    m_closedRunIds.clear();
    m_suspendedStations.clear();
    for (const auto &value : closedRuns)
    {
        // 保存需要隔离的已人工结算运行编号。
        const auto id = value.toObject().value("runId").toString();
        if (!id.isEmpty() && id.size() <= 64)
            m_closedRunIds.insert(id);
    }
    for (const auto &value : suspendedStations)
    {
        // 取出持久化停用工位编号。
        const int station = value.toObject().value("stationId").toInt();
        if (station >= 1 && station <= 4)
            m_suspendedStations.insert(station);
    }
}

QString TestEngine::reconciliationRunId(const Link &l) const
{
    if (m_stopping || m_restorePaused || l.safetySuspended || l.manualPending || !l.online ||
        l.interrupting || !l.ackPending.isEmpty() || (!l.run.isEmpty() && !l.dispatched))
        return {};
    // 优先取本地运行编号，无本地运行时使用远端占用编号。
    const auto id = l.run.isEmpty() ? l.remoteRun : l.run.value("runId").toString();
    return m_results.contains(id) ? QString() : id;
}

bool TestEngine::canReconcile(const Link &l) const
{
    return (l.reconciling || l.cancelling) && !l.queryDeadline &&
           m_clock.elapsed() - l.lastQueryAt >= 1000 && !reconciliationRunId(l).isEmpty();
}

void TestEngine::resetReconciliation(Link &l)
{
    l.reconciling = false;
    l.queryDeadline = 0;
    l.queryRetryAt = 0;
    l.cancelDeadline = 0;
    l.queryBackoff = 1000;
}

void TestEngine::query(Link &l, const QString &id)
{
    if (id.isEmpty() || id != reconciliationRunId(l) || l.queryDeadline)
        return;
    // 取得单调计时时刻，计算查询限频和应答期限。
    const auto now = m_clock.elapsed();
    l.reconciling = true;
    if (now - l.lastQueryAt < 1000)
    {
        l.queryRetryAt = l.lastQueryAt + 1000;
        return;
    }
    l.queryRetryAt = 0;
    l.cancelDeadline = 0;
    l.lastQueryAt = now;
    l.queryDeadline = now + 3000;
    if (!send(l, "query", {{"runId", id}}))
        return;
    publish(l, QStringLiteral("状态核对中"), QStringLiteral("按测试编号查询，不自动重启测试"));
}

void TestEngine::retryReconciliation(int stationId)
{
    // 定位用户请求重新核对的工位连接。
    const auto found = m_links.find(stationId);
    if (found == m_links.end() || !canReconcile(*found->second))
        return;
    // 引用可核对工位，提交一次只读状态查询。
    auto &l = *found->second;
    query(l, reconciliationRunId(l));
}

void TestEngine::receiveRunState(Link &l, const QJsonObject &m)
{
    // 保存状态应答中的测试编号，拒绝无关运行的回报。
    const auto id = m["runId"].toString();
    if (id.isEmpty() || id != (l.run.isEmpty() ? l.remoteRun : l.run.value("runId").toString()))
        return;
    if (m["state"] == "terminal")
    {
        terminal(l, m["result"].toObject());
        return;
    }
    if (m["state"] == "unknown")
    {
        l.remoteUnknown = true;
        clearUnknown(l, QStringLiteral("工位无可恢复执行记录，记为中断/未知；未自动重发"));
        return;
    }
    if (m["state"] == "executing")
    {
        if (m_results.contains(id) || !l.ackPending.isEmpty() || l.interrupting)
            return;
        resetReconciliation(l);
        l.remoteUnknown = false;
        l.awaitingAck = false;
        if (l.run.isEmpty())
        {
            l.reconciling = true;
            l.queryRetryAt = m_clock.elapsed() + 3000;
            publish(l, QStringLiteral("设备有其他测试，保持占用"),
                    QStringLiteral("设备仍在执行 %1，本地没有该轮恢复身份；继续只读核对")
                        .arg(l.remoteRun));
            return;
        }
        if (l.cancelling)
        {
            l.reconciling = true;
            l.cancelDeadline = m_clock.elapsed() + 3000;
        }
        publish(l, l.cancelling ? QStringLiteral("取消处理中") : QStringLiteral("执行中"),
                l.cancelling ? QStringLiteral("工位仍在执行，保留占用并继续核对取消结果")
                             : QStringLiteral("已核对原测试仍在执行，未重发测试动作"));
        return;
    }
}

bool TestEngine::canManuallyDispose(const Link &l) const
{
    if (m_stopping || m_restorePaused || l.online || l.manualPending || l.run.isEmpty() ||
        !l.dispatched || l.run.value("runId").toString().isEmpty() || !l.ackPending.isEmpty() ||
        l.interrupting || l.interruptionWriting ||
        l.socket->state() == QAbstractSocket::ConnectedState)
        return false;
    for (const auto &pending : m_results)
        if (pending.result.value("stationId").toInt() == l.endpoint.stationId)
            return false;
    return true;
}

void TestEngine::prepareManualDisposition(int stationId, const QString &runId)
{
    // 定位需要冻结并人工核对的离线测试。
    const auto found = m_links.find(stationId);
    if (found == m_links.end() || !canManuallyDispose(*found->second) || runId.isEmpty() ||
        found->second->run.value("runId").toString() != runId)
    {
        emit manualDispositionPrepared(
            stationId, runId, false,
            QStringLiteral("仅能处置离线且没有终态或归档事务在途的原测试"));
        return;
    }
    // 冻结后断开尚未建立的连接，避免处置事务与重连回报竞争。
    auto &l = *found->second;
    l.manualPending = true;
    l.socket->abort();
    l.online = false;
    publish(l, QStringLiteral("人工处置提交中"), QStringLiteral("保留测试占用，等待处置事务提交"));
    emit manualDispositionPrepared(stationId, runId, true, {});
}

void TestEngine::manualDispositionRecorded(int stationId, const QString &runId, bool ok,
                                           const QString &error)
{
    // 只接受对应冻结运行的处置事务回报。
    const auto found = m_links.find(stationId);
    if (found == m_links.end() || !found->second->manualPending ||
        found->second->run.value("runId").toString() != runId)
        return;
    // 保持失败时的原运行身份，只有成功后才解除产品占用。
    auto &l = *found->second;
    l.manualPending = false;
    if (!ok)
    {
        l.reconnectAt = m_clock.elapsed() + l.backoff;
        publish(l, QStringLiteral("人工处置失败，保持占用"), error);
        return;
    }
    m_closedRunIds.insert(runId);
    m_suspendedStations.insert(stationId);
    l.safetySuspended = true;
    clearExecutionTimeouts(l);
    resetReconciliation(l);
    l.run = {};
    l.remoteRun.clear();
    l.ackPending.clear();
    l.archivedResult = {};
    l.dispatched = false;
    l.awaitingAck = false;
    l.cancelling = false;
    l.view["verdict"] = "UNKNOWN";
    l.view["stored"] = false;
    l.view["manualResolved"] = true;
    publish(l, QStringLiteral("人工结算，工位停用"),
            QStringLiteral("人工结算不代表测试通过；确认设备停止并复位后，由管理员恢复工位"));
}

void TestEngine::resumeStation(int stationId)
{
    // 定位已由管理员解除持久化停用的工位。
    const auto found = m_links.find(stationId);
    if (found == m_links.end())
        return;
    // 尚有实际测试或归档工作时，不能通过恢复入口绕过占用。
    auto &l = *found->second;
    if (m_stopping || m_restorePaused || !l.safetySuspended || l.manualPending ||
        !l.run.isEmpty() || !l.remoteRun.isEmpty() || !l.ackPending.isEmpty() || l.interrupting)
        return;
    for (const auto &pending : m_results)
        if (pending.result.value("stationId").toInt() == stationId)
            return;
    l.safetySuspended = false;
    m_suspendedStations.remove(stationId);
    l.reconnectAt = m_clock.elapsed();
    l.view["manualResolved"] = false;
    l.view["runId"] = QString();
    l.view["sn"] = QString();
    publish(l, l.connectionConfigured ? QStringLiteral("等待重新核对设备")
                                     : QStringLiteral("工位未配置连接"),
            l.connectionConfigured
                ? QStringLiteral("恢复接入后重新验证身份，旧人工结算结果仍会被隔离")
                : QStringLiteral("已解除停用；恢复该工位的启动连接配置后，重新启动才能接入"));
}

void TestEngine::prepareRestore()
{
    if (m_stopping || m_restorePaused || !m_results.isEmpty())
    {
        emit restorePrepared(false, QStringLiteral("仍有测试结果待归档或恢复切换已在进行"));
        return;
    }
    for (const auto &[station, owned] : m_links)
    {
        Q_UNUSED(station);
        // 检查工位实际运行及数据库事务，避免只依赖界面快照判断闲置。
        const auto &l = *owned;
        if (!l.run.isEmpty() || !l.remoteRun.isEmpty() || !l.ackPending.isEmpty() ||
            l.interrupting || l.interruptionWriting || l.manualPending)
        {
            emit restorePrepared(false,
                                 QStringLiteral("所有工位完成测试、归档和核对后才能切换数据"));
            return;
        }
    }
    m_restorePaused = true;
    for (auto &[station, owned] : m_links)
    {
        Q_UNUSED(station);
        // 全部检查通过后一次性冻结接入，再断开已确认闲置的连接。
        auto &l = *owned;
        l.socket->abort();
        l.online = false;
        publish(l, QStringLiteral("恢复数据切换中"), QStringLiteral("已冻结新测试和工位连接"));
    }
    emit restorePrepared(true, {});
}

void TestEngine::finishRestorePause()
{
    if (!m_restorePaused || m_stopping)
        return;
    m_restorePaused = false;
    for (auto &[station, owned] : m_links)
    {
        Q_UNUSED(station);
        // 恢复取消后重新安排连接；持久化停用状态继续生效。
        auto &l = *owned;
        l.reconnectAt = m_clock.elapsed();
        publish(l, l.safetySuspended ? QStringLiteral("工位已停用") : QStringLiteral("待连接"),
                QStringLiteral("已结束恢复切换暂停"));
    }
}

void TestEngine::suspendForClosedRun(Link &l, const QString &runId)
{
    // 旧设备的迟到回报不能覆盖管理员已经结算的运行。
    const auto reason =
        QStringLiteral("收到已人工结算测试 %1 的回报，工位已隔离；请确认设备停止并复位").arg(runId);
    l.safetySuspended = true;
    m_suspendedStations.insert(l.endpoint.stationId);
    l.socket->abort();
    l.online = false;
    publish(l, QStringLiteral("旧测试回报，工位停用"), reason);
    emit stationSuspensionRequired(l.endpoint.stationId, runId, reason);
}

void TestEngine::clearUnknown(Link &l, const QString &reason)
{
    clearExecutionTimeouts(l);
    resetReconciliation(l);
    if (m_results.contains(l.run.value("runId").toString()) || m_results.contains(l.remoteRun))
    {
        publish(l, QStringLiteral("等待归档"),
                QStringLiteral("工位已无记录，但已收到的终态必须先提交数据库"));
        return;
    }
    if (!l.ackPending.isEmpty() && l.view["stored"].toBool())
    {
        const auto acknowledged = l.ackPending;
        l.ackPending.clear();
        if (l.remoteRun == acknowledged)
            l.remoteRun.clear();
        publish(l, {}, QStringLiteral("工位已无待确认结果；本地已归档记录保留"));
        return;
    }
    if (!l.run.isEmpty())
    {
        if (!l.interrupting)
        {
            l.interrupting = true;
            l.interruptionWriting = true;
            l.interruptionReason = reason;
            l.awaitingAck = false;
            l.queryDeadline = 0;
            emit interrupted(l.run.value("runId").toString(), reason);
        }
        publish(l, QStringLiteral("中断确认待归档"), reason);
        return;
    }
    l.view["verdict"] = "UNKNOWN";
    l.view["stored"] = false;
    l.run = {};
    l.remoteRun.clear();
    l.dispatched = false;
    l.awaitingAck = false;
    l.cancelling = false;
    l.ackPending.clear();
    publish(l, QStringLiteral("中断 / 未完成"), reason);
    emit logMessage(reason, true);
}

void TestEngine::interruptionRecorded(const QString &id, bool ok, const QString &error)
{
    for (auto &[station, owned] : m_links)
    {
        Q_UNUSED(station);
        // 引用当前连接，查找需要处理该中断回报的运行。
        auto &l = *owned;
        if (!l.interrupting || l.run.value("runId").toString() != id)
            continue;
        l.interruptionWriting = false;
        if (m_results.contains(id))
        {
            l.interrupting = false;
            return;
        }
        if (!ok)
        {
            l.interruptionRetryAt = m_clock.elapsed() + 1000;
            publish(l, QStringLiteral("中断归档失败，保持占用"), error);
            return;
        }
        // 在清空运行状态前保留已持久化的中断原因。
        const auto reason = l.interruptionReason;
        resetReconciliation(l);
        l.interrupting = false;
        l.run = {};
        if (l.remoteRun == id)
            l.remoteRun.clear();
        l.dispatched = false;
        l.awaitingAck = false;
        l.cancelling = false;
        l.ackPending.clear();
        l.view["stored"] = false;
        l.view["verdict"] = "UNKNOWN";
        if (!l.remoteRun.isEmpty())
        {
            // 本地旧任务的中断不能解除设备正在执行的另一轮占用。
            l.remoteUnknown = false;
            l.view["runId"] = l.remoteRun;
            l.view["sn"] = QString();
            l.view["recipeVersion"] = QString();
            l.view["recipe"] = QJsonObject{};
            l.progress = {};
            l.reconciling = true;
            query(l, l.remoteRun);
            publish(l, QStringLiteral("设备有其他测试，保持占用"),
                    QStringLiteral("旧测试已记为未知，设备仍占用测试 %1，继续核对该轮状态")
                        .arg(l.remoteRun));
        }
        else
            publish(l, QStringLiteral("中断 / 未完成"), reason);
        emit logMessage(reason, true);
        return;
    }
}
