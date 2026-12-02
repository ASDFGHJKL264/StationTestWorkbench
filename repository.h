#pragma once
#include <QObject>
#include <QSqlDatabase>
#include <QJsonObject>
#include <QJsonArray>
#include <QDate>

struct HistoryFilter
{
    // 保存需要精确匹配的产品 SN，空字符串表示不限。
    QString sn;
    // startDate、endDate 分别限定开始和结束的本地日期，无效日期表示不限。
    QDate startDate, endDate;
    // 限定查询的工位编号，0 表示全部工位。
    int stationId = 0;
    // 限定质量判定，空字符串表示全部判定。
    QString verdict;
    // 限定已发布配方版本，空字符串表示全部配方。
    QString recipeVersion;

    // 比较 other 与当前筛选条件是否完全一致。
    bool operator==(const HistoryFilter &other) const
    {
        return sn == other.sn && startDate == other.startDate && endDate == other.endDate &&
               stationId == other.stationId && verdict == other.verdict &&
               recipeVersion == other.recipeVersion;
    }
};

class RecipeStore;
class RunStore;
class HistoryStore;
class MaintenanceStore;

// 统一数据库线程入口；连接初始化之外的业务交给专用存储组件。
class Repository final : public QObject
{
    Q_OBJECT
  public:
    // 创建追溯存储对象，由 parent 管理生命周期。
    explicit Repository(QObject *parent = nullptr);
    // 销毁前关闭并移除本线程的数据库连接。
    ~Repository() override;
  public slots:
    // 打开 databasePath 数据库，初始化表结构并恢复待核对占用。
    void initialize(const QString &databasePath);
    // 持久化 request 的测试身份，同时独占产品 SN 和工位。
    void reserveRun(const QJsonObject &request);
    // 校验 result 并在同一事务中保存终态和步骤，重复结果按编号核对。
    void saveResult(const QJsonObject &result);
    // 按 snFilter 精确查询历史，beforeId 为上一页末尾编号。
    void queryHistory(const QString &snFilter, int beforeId = 0);
    // 按 filter 查询历史页，beforeId 为分页游标，requestId 用于关联异步回报。
    void queryFilteredHistory(const HistoryFilter &filter, int beforeId = 0, quint64 requestId = 0);
    // 按组合条件导出全部运行、步骤及统计，输出 UTF-8 CSV。
    void exportFilteredCsv(const HistoryFilter &filter, const QString &path);
    // 读取全部已发布配方，供界面选择和预览。
    void listRecipes();
    // 发布 recipe 新版本，相同版本仅允许相同内容。
    void publishRecipe(const QJsonObject &recipe);
    // 按 reason 将 runId 记为中断，并解除已核对的恢复占用。
    void markInterrupted(const QString &runId, const QString &reason);
    // 读取仍需核对的测试、停用工位及最近操作记录。
    void queryMaintenance();
    // 在确认设备停止后，审计结算 runId 并停用所属工位。
    void resolveManually(int stationId, const QString &runId, const QString &actor,
                         const QString &reason, bool confirmedStopped);
    // 记录 actor 的复位确认，并解除 stationId 工位的持久停用。
    void resumeStation(int stationId, const QString &actor, const QString &reason);
    // 保存 runId 的本地超时记录，不替代设备终态和质量判定。
    void recordTimeout(const QString &runId, int stationId, const QString &reason);
    // 因已人工处置的旧结果重新出现，持久停用 stationId 工位。
    void recordStationSuspension(int stationId, const QString &runId, const QString &reason);
    // 保存维护操作的操作者、动作、关联测试和原因。
    void recordAudit(const QString &actor, const QString &action, const QString &runId,
                     int stationId, const QString &reason);
    // 关闭数据库连接并清理连接名，允许安全退出线程。
    void shutdown();
  signals:
    // 回报重启后仍需与工位核对的 requests 请求列表。
    void recoverableRuns(const QJsonArray &requests);
    // 回报已人工结算测试和停用工位，供网络引擎恢复安全隔离。
    void safetyStateReady(const QJsonArray &closedRuns, const QJsonArray &suspendedStations);
    // 回报异常列表、停用工位和最近审计记录。
    void maintenanceReady(const QJsonObject &overview);
    // 回报 stationId/runId 人工结算事务是否成功。
    void manualDispositionSaved(int stationId, const QString &runId, bool ok, const QString &error);
    // 回报工位重新启用事务是否成功。
    void stationResumed(int stationId, bool ok, const QString &error);
    // 回报 runId 中断事务的 ok 成功状态及 error 失败原因。
    void runInterrupted(const QString &runId, bool ok, const QString &error);
    // 回报初始化的 ok 成功状态及 error 失败原因。
    void initialized(bool ok, const QString &error);
    // 回报 request 预约的 ok 成功状态及 error 失败原因。
    void runReserved(const QJsonObject &request, bool ok, const QString &error);
    // 回报 result 归档状态，ok 为成功，duplicate 为重复，error 为失败原因。
    void resultSaved(const QJsonObject &result, bool ok, bool duplicate, const QString &error);
    // 回报 rows 历史记录，more 表示还有下一页。
    void historyReady(const QJsonArray &rows, bool more);
    // 携带 requestId 回报 rows 历史页，more 表示还有下一页。
    void historyQueryReady(quint64 requestId, const QJsonArray &rows, bool more);
    // 携带 requestId 回报 error，供界面忽略过时查询的失败。
    void historyQueryFailed(quint64 requestId, const QString &error);
    // 回报 CSV 导出结果，count 为导出的测试轮次数而非步骤或去重 SN 数。
    void historyCsvExported(const QString &path, bool ok, qint64 count, const QString &error);
    // 回报可用的 recipes 已发布配方列表。
    void recipesReady(const QJsonArray &recipes);
    // 回报 recipe 已实际提交或发布失败，error 保留可显示的失败原因。
    void recipePublishFinished(const QJsonObject &recipe, bool ok, const QString &error);
    // 发布 message 数据库操作错误，供控制器记录日志。
    void operationError(const QString &message);

  private:
    // 确认当前调用发生在数据库对象所属线程。
    bool checkThread() const;
    // 持有仅允许数据库线程访问的 SQLite 连接。
    QSqlDatabase m_db;
    // 保存 Qt 数据库连接的唯一名称，供关闭时移除。
    QString m_connectionName;
    // 标记表结构、默认配方和恢复记录均已初始化。
    bool m_ready = false;
    // 负责已发布配方的读取和发布。
    RecipeStore *m_recipes;
    // 负责测试占用、终态和中断归档。
    RunStore *m_runs;
    // 负责历史查询及文件导出。
    HistoryStore *m_history;
    // 负责异常结算、隔离和操作记录。
    MaintenanceStore *m_maintenance;
};
