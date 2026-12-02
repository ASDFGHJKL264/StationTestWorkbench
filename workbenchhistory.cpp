#include "workbenchcontroller.h"
#include "repository.h"
#include <QTimer>
#include <QFile>
#include <QJsonDocument>
#include <QDir>
#include <QDateTime>
#include <QUuid>
#include <QCoreApplication>
#include <QEvent>

// 连接历史查询及导出的后台回报。
void WorkbenchController::initializeHistoryConnections()
{
    // 按 requestId 核对查询新旧，转发 rows 历史页和 more 下一页标志。
    connect(m_repository, &Repository::historyQueryReady, this,
            [this](quint64 requestId, const QJsonArray &rows, bool more)
            {
                if (requestId == m_historyRequestId)
                    emit historyReady(rows, more);
            });
    // 仅转发当前 requestId 对应的 error 查询失败原因。
    connect(m_repository, &Repository::historyQueryFailed, this,
            [this](quint64 requestId, const QString &error)
            {
                if (requestId == m_historyRequestId)
                    emit historyFailed(error);
            });
    // 接收完整筛选结果的 CSV 导出回报。
    connect(m_repository, &Repository::historyCsvExported, this,
            [this](const QString &path, bool ok, qint64 count, const QString &error)
            {
                emit historyCsvExported(path, ok, count, error);
                log(ok ? QStringLiteral("已导出 %1 条测试及统计：%2").arg(count).arg(path)
                       : QStringLiteral("测试 CSV 导出失败：") + error,
                    !ok);
            });
}

void WorkbenchController::refreshHistory(const QString &snFilter, int beforeId)
{
    // 将旧的单一 SN 查询参数包装为复合筛选条件。
    HistoryFilter filter;
    filter.sn = snFilter;
    refreshFilteredHistory(filter, beforeId);
}
void WorkbenchController::refreshFilteredHistory(const HistoryFilter &filter, int beforeId)
{
    if (!m_ready || m_stopping)
        return;
    m_historyFilter = filter;
    m_historyCursor = qMax(0, beforeId);
    // 为本次查询生成递增标识，用于屏蔽过时回报。
    const auto requestId = ++m_historyRequestId;
    // 捕获 r 存储对象、filter 条件、beforeId 游标和 requestId 标识，在数据库线程查询。
    QMetaObject::invokeMethod(m_repository, [r = m_repository, filter, beforeId, requestId]
                              { r->queryFilteredHistory(filter, beforeId, requestId); });
}
void WorkbenchController::exportFilteredCsv(const HistoryFilter &filter, const QString &path)
{
    if (!m_ready || m_stopping)
    {
        emit historyCsvExported(path, false, 0, QStringLiteral("后台尚未就绪"));
        return;
    }
    // 按值固定导出条件，后台读取全量匹配记录，不使用当前页或选中行。
    QMetaObject::invokeMethod(m_repository,
                              [r = m_repository, filter, path]
                              { r->exportFilteredCsv(filter, path); });
}
