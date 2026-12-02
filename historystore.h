#pragma once
#include "databasestore.h"
#include <QJsonArray>
struct HistoryFilter;

// 只负责历史筛选、明细读取及包含质量统计的 CSV 导出。
class HistoryStore final : public DatabaseStore
{
    Q_OBJECT
  public:
    // 复用数据库线程的唯一连接，由 Repository 管理生命周期。
    HistoryStore(QSqlDatabase &database, const bool &ready, QObject *parent);
    // 按 snFilter 精确查询历史，beforeId 为上一页末尾编号。
    void queryHistory(const QString &snFilter, int beforeId = 0);
    // 按 filter 查询历史页，beforeId 为分页游标，requestId 用于关联异步回报。
    void queryFilteredHistory(const HistoryFilter &filter, int beforeId = 0, quint64 requestId = 0);
    // 按组合条件导出全部测试和步骤，末尾附测试及项目不合格统计。
    void exportFilteredCsv(const HistoryFilter &filter, const QString &path);
  signals:
    // 回报 rows 历史记录，more 表示还有下一页。
    void historyReady(const QJsonArray &rows, bool more);
    // 携带 requestId 回报 rows 历史页，more 表示还有下一页。
    void historyQueryReady(quint64 requestId, const QJsonArray &rows, bool more);
    // 携带 requestId 回报 error，供界面忽略过时查询的失败。
    void historyQueryFailed(quint64 requestId, const QString &error);
    // 文件提交后回报导出结果，count 是本次导出的测试运行数量。
    void historyCsvExported(const QString &path, bool ok, qint64 count, const QString &error);
    // 发布 message 数据库操作错误，供控制器记录日志。
    void operationError(const QString &message);

  private:
    // 按 runId 读取已归档步骤，查询失败时填写 error。
    QJsonArray loadSteps(const QString &runId, QString *error);
};
