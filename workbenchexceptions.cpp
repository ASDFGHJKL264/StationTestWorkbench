#include "workbenchcontroller.h"
#include "testengine.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTimer>
#include <QUuid>

// 连接异常冻结、人工结算与工位恢复的回报。
void WorkbenchController::initializeExceptionConnections()
{
    connect(m_engine, &TestEngine::manualDispositionPrepared, this,
            [this](int stationId, const QString &runId, bool ok, const QString &error)
            {
                if (m_stopping || !m_pendingDispositions.contains(runId))
                    return;
                if (!ok)
                {
                    m_pendingDispositions.remove(runId);
                    maintenanceNotice(error, true);
                    return;
                }
                // 保留发起动作时已经通过认证的处置身份和原因。
                const auto context = m_pendingDispositions.value(runId);
                QMetaObject::invokeMethod(
                    m_repository, [r = m_repository, stationId, runId, context]
                    { r->resolveManually(stationId, runId, context.actor, context.reason, true); });
            });
    connect(m_repository, &Repository::manualDispositionSaved, this,
            [this](int stationId, const QString &runId, bool ok, const QString &error)
            {
                if (m_stopping)
                    return;
                m_pendingDispositions.remove(runId);
                QMetaObject::invokeMethod(
                    m_engine, [e = m_engine, stationId, runId, ok, error]
                    { e->manualDispositionRecorded(stationId, runId, ok, error); });
                maintenanceNotice(
                    ok ? QStringLiteral("人工结算已记录，工位保持停用；请复位设备后再启用")
                       : QStringLiteral("人工结算失败，原任务仍保留：") + error,
                    !ok);
                refreshMaintenance();
                refreshFilteredHistory(m_historyFilter);
            });
    connect(m_repository, &Repository::stationResumed, this,
            [this](int stationId, bool ok, const QString &error)
            {
                if (m_stopping)
                    return;
                if (ok)
                    QMetaObject::invokeMethod(m_engine, [e = m_engine, stationId]
                                              { e->resumeStation(stationId); });
                maintenanceNotice(
                    ok ? QStringLiteral("工位%1已允许重新连接，旧运行仍受隔离保护").arg(stationId)
                       : QStringLiteral("启用工位失败：") + error,
                    !ok);
                refreshMaintenance();
            });
}

void WorkbenchController::resolveException(int stationId, const QString &runId,
                                           const QString &reason, bool confirmedStopped)
{
    // 接收处置权限或输入条件的错误。
    QString error;
    if (!requireAdministrator(&error) || !confirmedStopped || reason.trimmed().size() < 5 ||
        reason.size() > 1000 || runId.isEmpty() || m_restoreInFlight ||
        m_pendingDispositions.contains(runId))
    {
        maintenanceNotice(error.isEmpty()
                              ? QStringLiteral("请确认设备已经停止，并填写5至1000字的处置原因")
                              : error,
                          true);
        return;
    }
    m_pendingDispositions.insert(runId, {adminActor(), reason.trimmed()});
    QMetaObject::invokeMethod(m_engine, [e = m_engine, stationId, runId]
                              { e->prepareManualDisposition(stationId, runId); });
}
void WorkbenchController::resumeStation(int stationId, const QString &reason, bool confirmedReset)
{
    // 接收启用工位的权限或复位确认错误。
    QString error;
    if (!requireAdministrator(&error) || !confirmedReset || reason.trimmed().size() < 5 ||
        reason.size() > 1000 || m_restoreInFlight ||
        !m_stationViews.value(stationId)["safetySuspended"].toBool())
    {
        maintenanceNotice(error.isEmpty()
                              ? QStringLiteral("请选择停用工位，确认旧设备已复位并填写启用原因")
                              : error,
                          true);
        return;
    }
    QMetaObject::invokeMethod(m_repository,
                              [r = m_repository, stationId, actor = adminActor(), reason]
                              { r->resumeStation(stationId, actor, reason.trimmed()); });
}
