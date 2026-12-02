#include "testengine.h"
#include <QTcpSocket>
#include <QTimer>
#include <cmath>

// 工位连接上的帧收发、会话身份校验与业务消息分派。
quint32 TestEngine::send(Link &l, const QString &kind, QJsonObject message)
{
    if (m_stopping || m_restorePaused || l.safetySuspended || l.manualPending ||
        l.socket->state() != QAbstractSocket::ConnectedState)
        return 0;
    if (++l.sequence == 0)
        ++l.sequence;
    message["kind"] = kind;
    message["session"] = l.session;
    message["sequence"] = double(l.sequence);
    // 保存编码后的完整传输帧，并检查发送缓冲上限。
    const auto bytes = Wire::encode(message);
    if (bytes.isEmpty() || l.socket->bytesToWrite() + bytes.size() > 128 * 1024 ||
        l.socket->write(bytes) != bytes.size())
    {
        l.socket->abort();
        return 0;
    }
    return l.sequence;
}

void TestEngine::read(Link &l)
{
    // 收集本轮读取并解析出的完整业务报文。
    const auto packets = l.parser.append(l.socket->read(64 * 1024));
    // 取走解析器最近一次格式或校验失败原因。
    const auto error = l.parser.takeError();
    if (!error.isEmpty())
        emit logMessage(QStringLiteral("工位%1 协议拒绝：%2").arg(l.endpoint.stationId).arg(error),
                        true);
    for (const auto &message : packets)
        receive(l, message);
    if (l.socket->bytesAvailable() > 0)
        // 安排下一轮读取 l，避免一次读完大量数据长时间占用事件循环。
        QTimer::singleShot(0, this, [this, &l] { read(l); });
}

void TestEngine::receive(Link &l, const QJsonObject &m)
{
    if (l.safetySuspended || l.manualPending || m_restorePaused)
        return;
    if (m["session"].toString() != l.session)
        return;
    // 取出收到的报文序号，校验整数范围和有效性。
    const auto sequence = m["sequence"].toDouble();
    if (!m["sequence"].isDouble() || !std::isfinite(sequence) || sequence < 1 ||
        sequence != std::floor(sequence) || sequence > 4294967295.0)
        return;
    // 取出报文类型，决定握手、进度、终态或核对的处理分支。
    const auto kind = m["kind"].toString();
    if (kind == "helloAck")
    {
        receiveHelloAck(l, m);
        return;
    }
    if (!l.online)
        return;
    l.lastRx = m_clock.elapsed();
    if (kind == "pong")
        return;
    if (kind == "resultConfirmed")
    {
        receiveResultConfirmed(l, m);
        return;
    }
    if (kind == "accepted")
    {
        receiveAccepted(l, m);
        return;
    }
    if (kind == "progress")
    {
        receiveProgress(l, m);
        return;
    }
    if (kind == "terminal")
    {
        terminal(l, m["result"].toObject());
        return;
    }
    if (kind == "runState")
    {
        receiveRunState(l, m);
        return;
    }
    if (kind == "error")
    {
        emit logMessage(
            QStringLiteral("工位%1：%2").arg(l.endpoint.stationId).arg(m["message"].toString()),
            true);
    }
}

void TestEngine::receiveHelloAck(Link &l, const QJsonObject &m)
{
    if (m["stationId"].toInt() != l.endpoint.stationId)
    {
        emit logMessage(QStringLiteral("端口返回的工位身份与配置不一致，拒绝连接"), true);
        l.socket->abort();
        return;
    }
    if (m["busy"].toBool() && m_closedRunIds.contains(m["runId"].toString()))
    {
        suspendForClosedRun(l, m["runId"].toString());
        return;
    }
    l.online = true;
    l.backoff = 1000;
    l.queryBackoff = 1000;
    l.lastRx = m_clock.elapsed();
    if (!l.recipePreview.isEmpty())
        send(l, "recipePreview", {{"recipe", l.recipePreview}});
    l.remoteRun = m["busy"].toBool() ? m["runId"].toString() : QString();
    if (!l.remoteRun.isEmpty())
        l.remoteUnknown = false;
    if (l.remoteRun.isEmpty())
        l.ackPending.clear();
    if (!l.run.isEmpty() && l.dispatched)
    {
        armExecutionTimeouts(l);
        query(l, l.run.value("runId").toString());
    }
    else if (!l.remoteRun.isEmpty())
        query(l, l.remoteRun);
    else
        publish(l, QStringLiteral("就绪"), QStringLiteral("独立TCP工位已连接，等待产品SN"));
    return;
}
