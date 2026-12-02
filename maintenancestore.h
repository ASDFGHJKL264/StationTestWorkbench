#pragma once
#include "databasestore.h"
#include <QJsonArray>

// 只负责异常结算、工位隔离和操作记录事务。
class MaintenanceStore final : public DatabaseStore
{
    Q_OBJECT
  public:
    // 复用数据库线程的唯一连接，由 Repository 管理生命周期。
    MaintenanceStore(QSqlDatabase &database, const bool &ready, QObject *parent);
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
  signals:
    // 回报异常列表、停用工位和最近审计记录。
    void maintenanceReady(const QJsonObject &overview);
    // 回报 stationId/runId 人工结算事务是否成功。
    void manualDispositionSaved(int stationId, const QString &runId, bool ok, const QString &error);
    // 回报工位重新启用事务是否成功。
    void stationResumed(int stationId, bool ok, const QString &error);
    // 发布 message 数据库操作错误，供控制器记录日志。
    void operationError(const QString &message);

  private:
    // 将一条操作记录加入当前事务，失败时填写 error。
    bool insertAudit(const QString &actor, const QString &action, const QString &runId,
                     int stationId, const QString &reason, QString *error);
};
