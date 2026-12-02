#pragma once
#include "databasestore.h"
#include <QJsonArray>

// 只负责测试预约、终态归档和中断记录事务。
class RunStore final : public DatabaseStore
{
    Q_OBJECT
  public:
    // 复用数据库线程的唯一连接，由 Repository 管理生命周期。
    RunStore(QSqlDatabase &database, const bool &ready, QObject *parent);
    // 持久化 request 的测试身份，同时独占产品 SN 和工位。
    void reserveRun(const QJsonObject &request);
    // 校验 result 并在同一事务中保存终态和步骤，重复结果按编号核对。
    void saveResult(const QJsonObject &result);
    // 按 reason 将 runId 记为中断，并解除已核对的恢复占用。
    void markInterrupted(const QString &runId, const QString &reason);
  signals:
    // 回报 request 预约的 ok 成功状态及 error 失败原因。
    void runReserved(const QJsonObject &request, bool ok, const QString &error);
    // 回报 result 归档状态，ok 为成功，duplicate 为重复，error 为失败原因。
    void resultSaved(const QJsonObject &result, bool ok, bool duplicate, const QString &error);
    // 回报 runId 中断事务的 ok 成功状态及 error 失败原因。
    void runInterrupted(const QString &runId, bool ok, const QString &error);
    // 发布 message 数据库操作错误，供控制器记录日志。
    void operationError(const QString &message);
};
