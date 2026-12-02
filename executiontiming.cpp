#include "executiontiming.h"

void ExecutionTiming::arm(qint64 now, qint64 runLimitMs, qint64 stepLimitMs)
{
    if (m_timedOut || m_runDeadline || m_stepDeadline)
        return;
    m_runLimitMs = runLimitMs;
    m_stepLimitMs = stepLimitMs;
    m_runDeadline = now + m_runLimitMs;
    m_stepDeadline = now + m_stepLimitMs;
}

void ExecutionTiming::reset()
{
    stop();
    m_progressedSteps.clear();
    m_timedOut = false;
    m_reason.clear();
}

void ExecutionTiming::stop()
{
    m_runDeadline = 0;
    m_stepDeadline = 0;
    m_runLimitMs = 0;
    m_stepLimitMs = 0;
}

void ExecutionTiming::recordProgress(int index, qint64 now)
{
    if (m_progressedSteps.contains(index))
        return;
    m_progressedSteps.insert(index);
    if (!m_timedOut && m_stepDeadline)
        m_stepDeadline = now + m_stepLimitMs;
}

bool ExecutionTiming::expire(qint64 now)
{
    if (m_timedOut ||
        !((m_runDeadline && now >= m_runDeadline) || (m_stepDeadline && now >= m_stepDeadline)))
        return false;
    m_timedOut = true;
    m_reason =
        m_runDeadline && now >= m_runDeadline
            ? QStringLiteral("整轮测试超过 %1 毫秒，结果待设备核对").arg(m_runLimitMs)
            : QStringLiteral("步骤或终态等待超过 %1 毫秒，结果待设备核对").arg(m_stepLimitMs);
    return true;
}

bool ExecutionTiming::isTimedOut() const
{
    return m_timedOut;
}

const QString &ExecutionTiming::reason() const
{
    return m_reason;
}
