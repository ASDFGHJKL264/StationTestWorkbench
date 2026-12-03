#include "testengine.h"
#include "domain.h"
#include <QTcpSocket>
#include <QTimer>
#include <QUuid>
#include <QThread>

// 生命周期、统一调度及工位快照；通信、执行和异常核对分属独立业务单元。
// 创建测试引擎，由 parent 管理对象生命周期。
TestEngine::TestEngine(QObject *parent) : QObject(parent)
{
    m_clock.start();
}

void TestEngine::initialize(const QList<StationEndpoint> &endpoints, const QJsonArray &recovery)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (m_timer)
        return;
    // 补齐没有连接配置的恢复/停用工位，让占用仍可见且可人工处置。
    QList<StationEndpoint> stations;
    QSet<int> configuredStations;
    for (const auto &endpoint : endpoints)
        if (endpoint.stationId >= 1 && endpoint.stationId <= 4 &&
            !endpoint.host.isEmpty() && endpoint.port)
        {
            configuredStations.insert(endpoint.stationId);
            stations.append(endpoint);
        }
    QSet<int> offlineStations = m_suspendedStations;
    for (const auto &item : recovery)
    {
        const auto run = item.toObject();
        if (Domain::validateRun(run) && !m_closedRunIds.contains(run["runId"].toString()))
            offlineStations.insert(run["stationId"].toInt());
    }
    for (const auto station : offlineStations)
        if (!configuredStations.contains(station))
            stations.append({station, {}, 0});
    for (const auto &ep : stations)
    {
        if (ep.stationId < 1 || ep.stationId > 4 || m_links.count(ep.stationId))
            continue;
        // 创建并独占管理该工位的连接状态对象。
        auto owned = std::make_unique<Link>();
        // 临时引用连接对象，供后续 socket 回调访问。
        auto *l = owned.get();
        l->endpoint = ep;
        l->connectionConfigured = configuredStations.contains(ep.stationId);
        l->safetySuspended = m_suspendedStations.contains(ep.stationId);
        l->socket = new QTcpSocket(this);
        l->socket->setReadBufferSize(128 * 1024);
        l->view = {{"stationId", ep.stationId},
                   {"execution", QStringLiteral("待连接")},
                   {"verdict", "PENDING"},
                   {"stored", false}};
        for (const auto &item : recovery)
        {
            // 保存从数据库恢复的单次测试请求快照。
            const auto run = item.toObject();
            if (run["stationId"].toInt() != ep.stationId || !Domain::validateRun(run) ||
                m_closedRunIds.contains(run.value("runId").toString()))
                continue;
            l->run = run;
            l->dispatched = true;
            l->view = {{"stationId", ep.stationId},
                       {"runId", run["runId"]},
                       {"sn", run["sn"]},
                       {"recipeVersion", run["recipeVersion"]},
                       {"recipe", run["recipe"]},
                       {"execution", QStringLiteral("恢复后待对账")},
                       {"verdict", "UNKNOWN"},
                       {"stored", false},
                       {"detail", QStringLiteral("保留上次产品占用，查询工位后再决定终态")}};
            for (const auto &value : run["recipe"].toObject()["steps"].toArray())
            {
                // 将配方步骤转换为尚无测量值的进度行。
                auto row = value.toObject();
                row["stepId"] = row.take("id");
                l->progress.append(row);
            }
            break;
        }
        // 连接成功后为 l 工位建立新会话，并发送身份握手。
        connect(l->socket, &QTcpSocket::connected, this,
                [this, l]
                {
                    if (l->safetySuspended || l->manualPending || m_restorePaused)
                    {
                        l->socket->abort();
                        return;
                    }
                    l->session = QUuid::createUuid().toString(QUuid::WithoutBraces);
                    l->parser.reset();
                    l->lastRx = m_clock.elapsed();
                    l->lastPing = l->lastRx;
                    publish(*l, QStringLiteral("验证工位身份"));
                    send(*l, "hello");
                });
        // 收到可读通知时，继续解析 l 工位的网络报文。
        connect(l->socket, &QTcpSocket::readyRead, this, [this, l] { read(*l); });
        // 断线后保留 l 的测试身份，并安排退避重连。
        connect(l->socket, &QTcpSocket::disconnected, this,
                [this, l]
                {
                    l->online = false;
                    l->parser.reset();
                    l->queryDeadline = 0;
                    l->queryRetryAt = 0;
                    l->cancelDeadline = 0;
                    l->reconnectAt = m_clock.elapsed() + l->backoff;
                    l->backoff = qMin(8000, l->backoff * 2);
                    if (l->safetySuspended || l->manualPending || m_restorePaused)
                    {
                        publish(*l);
                        return;
                    }
                    publish(*l,
                            l->run.isEmpty() ? QStringLiteral("连接中断")
                                             : QStringLiteral("断线，结果待对账"),
                            QStringLiteral("保留测试身份；重连后查询，不自动重发测试动作"));
                });
        // 收到 socket 错误类型后，读取 l 的错误详情并安排重连。
        connect(l->socket, &QTcpSocket::errorOccurred, this,
                [this, l](QAbstractSocket::SocketError)
                {
                    if (m_stopping || l->safetySuspended || l->manualPending || m_restorePaused)
                        return;
                    if (l->socket->state() == QAbstractSocket::UnconnectedState)
                    {
                        l->reconnectAt = m_clock.elapsed() + l->backoff;
                        l->backoff = qMin(8000, l->backoff * 2);
                        publish(*l,
                                l->run.isEmpty() ? QStringLiteral("连接失败")
                                                 : QStringLiteral("断线，结果待对账"),
                                l->socket->errorString());
                    }
                });
        m_links.emplace(ep.stationId, std::move(owned));
        publish(*l, !l->connectionConfigured ? QStringLiteral("未配置连接，保留离线占用")
                     : l->safetySuspended ? QStringLiteral("工位已停用") : QString(),
                !l->connectionConfigured
                    ? QStringLiteral("本次启动未配置该工位；可在确认设备停止后人工结算，或恢复原工位配置后重新启动")
                    : l->safetySuspended
                          ? QStringLiteral("管理员确认设备复位后，才能恢复工位接入") : QString());
    }
    m_timer = new QTimer(this);
    m_timer->setInterval(100);
    connect(m_timer, &QTimer::timeout, this, &TestEngine::tick);
    m_timer->start();
    tick();
}

void TestEngine::publish(Link &l, const QString &execution, const QString &detail)
{
    if (!execution.isEmpty())
        l.view["execution"] = execution;
    if (!detail.isNull())
        l.view["detail"] = detail;
    l.view["online"] = l.online;
    l.view["connectionConfigured"] = l.connectionConfigured;
    // 标记该工位是否仍有等待数据库提交的终态。
    bool pending = false;
    for (const auto &item : m_results)
        if (item.result["stationId"].toInt() == l.endpoint.stationId)
            pending = true;
    l.view["canStart"] = l.online && l.run.isEmpty() && l.remoteRun.isEmpty() &&
                         l.ackPending.isEmpty() && !pending && !l.interrupting &&
                         !l.safetySuspended && !l.manualPending && !m_restorePaused;
    l.view["canCancel"] = l.online && !l.run.isEmpty() && l.dispatched && !l.cancelling &&
                          !m_results.contains(l.run.value("runId").toString()) && !l.interrupting &&
                          !l.safetySuspended && !l.manualPending && !m_restorePaused;
    l.view["canReconcile"] = canReconcile(l);
    l.view["canManualDisposition"] = canManuallyDispose(l);
    l.view["safetySuspended"] = l.safetySuspended;
    l.view["manualPending"] = l.manualPending;
    l.view["timedOut"] = l.timing.isTimedOut();
    l.view["timeoutReason"] = l.timing.reason();
    l.view["busy"] = !l.run.isEmpty() || !l.remoteRun.isEmpty() || !l.ackPending.isEmpty() ||
                     pending || l.interrupting || l.manualPending;
    l.view["stepResults"] = l.progress;
    emit stationUpdated(l.view);
}

void TestEngine::configureTimeouts(qint64 runMs, qint64 stepMs)
{
    if (runMs < 100 || runMs > 86400000 || stepMs < 100 || stepMs > 86400000)
    {
        emit logMessage(QStringLiteral("测试超时配置超出允许范围"), true);
        return;
    }
    m_runTimeoutMs = runMs;
    m_stepTimeoutMs = stepMs;
}

void TestEngine::armExecutionTimeouts(Link &l)
{
    if (l.run.isEmpty() || !l.dispatched)
        return;
    l.timing.arm(m_clock.elapsed(), m_runTimeoutMs, m_stepTimeoutMs);
}

void TestEngine::clearExecutionTimeouts(Link &l)
{
    l.timing.stop();
}

void TestEngine::checkExecutionTimeout(Link &l, qint64 now)
{
    if (l.run.isEmpty() || !l.dispatched || l.interrupting ||
        m_results.contains(l.run.value("runId").toString()))
        return;
    if (l.timing.expire(now))
    {
        // 用户已经发过取消时，超时处理也不重复执行取消动作。
        l.timeoutCancelSent = l.cancelling;
        l.cancelling = true;
        l.reconciling = true;
        emit runTimedOut(l.run.value("runId").toString(), l.endpoint.stationId, l.timing.reason());
        emit logMessage(
            QStringLiteral("工位%1：%2").arg(l.endpoint.stationId).arg(l.timing.reason()), true);
        publish(l, QStringLiteral("测试超时，结果待核对"), l.timing.reason());
    }
    if (l.timing.isTimedOut() && l.online && !l.timeoutCancelSent)
    {
        l.timeoutCancelSent = true;
        l.cancelDeadline = now + 3000;
        send(l, "cancel", {{"runId", l.run.value("runId")}});
        query(l, reconciliationRunId(l));
    }
}

void TestEngine::tick()
{
    if (m_stopping || m_restorePaused)
        return;
    // 保存本轮统一计时时刻，比较各类超时与重试期限。
    const auto now = m_clock.elapsed();
    for (auto &[id, owned] : m_links)
    {
        Q_UNUSED(id);
        // 引用当前工位连接，推进其超时和恢复流程。
        auto &l = *owned;
        if (l.safetySuspended || l.manualPending)
            continue;
        checkExecutionTimeout(l, now);
        if (l.interrupting && !l.interruptionWriting &&
            !l.run.value("runId").toString().isEmpty() && now >= l.interruptionRetryAt)
        {
            l.interruptionWriting = true;
            emit interrupted(l.run.value("runId").toString(), l.interruptionReason);
        }
        if (!l.connectionConfigured)
            continue;
        if (l.socket->state() == QAbstractSocket::UnconnectedState)
        {
            if (now >= l.reconnectAt)
            {
                l.connectStarted = now;
                l.socket->connectToHost(l.endpoint.host, l.endpoint.port);
            }
            continue;
        }
        if (l.socket->state() != QAbstractSocket::ConnectedState)
        {
            if (now - l.connectStarted >= 4000)
                l.socket->abort();
            continue;
        }
        if (now - l.lastRx > 6500)
        {
            l.socket->abort();
            continue;
        }
        if (l.online && now - l.lastPing >= 1000)
        {
            l.lastPing = now;
            send(l, "ping");
        }
        if (l.online && !l.ackPending.isEmpty() && now >= l.ackDeadline)
        {
            l.ackDeadline = now + 500;
            send(l, "resultAck", {{"runId", l.ackPending}});
        }
        if (l.online && l.awaitingAck && now >= l.startDeadline)
        {
            l.awaitingAck = false;
            query(l, l.run.value("runId").toString());
        }
        if (l.online && l.cancelling && l.cancelDeadline && now >= l.cancelDeadline)
        {
            l.cancelDeadline = 0;
            query(l, reconciliationRunId(l));
        }
        if (l.online && l.queryDeadline && now >= l.queryDeadline)
        {
            l.queryDeadline = 0;
            l.queryRetryAt = now + l.queryBackoff;
            l.queryBackoff = qMin(8000, l.queryBackoff * 2);
            publish(l, QStringLiteral("结果未知，保持占用"),
                    QStringLiteral("查询未获响应，保留占用；将自动重试只读核对"));
        }
        if (l.online && l.queryRetryAt && now >= l.queryRetryAt)
            query(l, reconciliationRunId(l));
        if (l.view["canReconcile"].toBool() != canReconcile(l) ||
            l.view["canManualDisposition"].toBool() != canManuallyDispose(l))
            publish(l);
    }
    for (auto it = m_results.begin(); it != m_results.end(); ++it)
        if (!it->writing && now >= it->retryAt)
        {
            it->writing = true;
            emit saveRequested(it->result);
        }
}

void TestEngine::shutdown()
{
    if (m_stopping)
        return;
    m_stopping = true;
    if (m_timer)
        m_timer->stop();
    for (auto &[id, owned] : m_links)
    {
        Q_UNUSED(id);
        // 引用当前工位连接，断开回调并终止 socket。
        auto &l = *owned;
        disconnect(l.socket, nullptr, this, nullptr);
        l.socket->abort();
    }
}
