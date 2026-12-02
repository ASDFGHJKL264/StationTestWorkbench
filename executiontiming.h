#pragma once
#include <QSet>
#include <QString>
#include <QtGlobal>

// 管理单次测试的整轮和步骤期限，不参与网络发送或数据库操作。
class ExecutionTiming final
{
  public:
    // 捕获本轮限时；重复握手或超时后不能重新延长期限。
    void arm(qint64 now, qint64 runLimitMs, qint64 stepLimitMs);
    // 新测试开始时清空期限、已见步骤和上轮超时原因。
    void reset();
    // 结束执行计时，保留本轮超时记录供界面显示。
    void stop();
    // 仅在首次收到某步骤进度时延后下一步骤期限。
    void recordProgress(int index, qint64 now);
    // 首次到期时记录原因并返回 true，之后保持超时状态。
    bool expire(qint64 now);
    // 返回本轮是否已经触发过执行超时。
    bool isTimedOut() const;
    // 返回最近一次执行超时的可显示原因。
    const QString &reason() const;

  private:
    // 分别限定整轮和下一步骤完成的单调时刻。
    qint64 m_runDeadline = 0, m_stepDeadline = 0;
    // 保存本轮捕获的限时，后续设置不影响已经开始的测试。
    qint64 m_runLimitMs = 0, m_stepLimitMs = 0;
    // 记录首次有效进度，防止重复消息延长步骤期限。
    QSet<int> m_progressedSteps;
    // 标记本轮已超时，避免重复产生超时事件。
    bool m_timedOut = false;
    // 保留超时原因，结束计时后仍可供界面读取。
    QString m_reason;
};
