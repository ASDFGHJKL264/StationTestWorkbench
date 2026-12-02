#include "workbenchcontroller.h"
#include "adminaccess.h"
#include "databasemaintenance.h"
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

void WorkbenchController::maintenanceNotice(const QString &message, bool error)
{
    emit maintenanceMessage(message, error);
    log(message, error);
}
void WorkbenchController::audit(const QString &actor, const QString &action, const QString &reason)
{
    if (m_ready && !m_stopping)
        QMetaObject::invokeMethod(m_repository, [r = m_repository, actor, action, reason]
                                  { r->recordAudit(actor, action, {}, 0, reason); });
}

void WorkbenchController::initializeMaintenance()
{
    m_adminAccess = std::make_unique<AdminAccess>(
        QDir(m_dataDirectory).filePath("maintenance/admin-auth.json"));
    m_maintenance = new DatabaseMaintenance;
    m_maintenanceThread.setObjectName("WorkbenchMaintenanceThread");
    m_maintenance->moveToThread(&m_maintenanceThread);
    connect(&m_maintenanceThread, &QThread::finished, m_maintenance, &QObject::deleteLater);
    connect(m_repository, &Repository::safetyStateReady, this,
            [this](const QJsonArray &closed, const QJsonArray &suspended)
            {
                m_closedRuns = closed;
                m_suspendedStations = suspended;
            });
    connect(m_engine, &TestEngine::runTimedOut, m_repository, &Repository::recordTimeout);
    connect(m_engine, &TestEngine::stationSuspensionRequired, m_repository,
            &Repository::recordStationSuspension);
    connect(m_repository, &Repository::maintenanceReady, this,
            [this](QJsonObject overview)
            {
                if (!adminAuthorized() || m_stopping)
                    return;
                overview["runTimeoutSeconds"] = m_executionLimits.runSeconds;
                overview["stepTimeoutSeconds"] = m_executionLimits.stepSeconds;
                overview["backupDirectory"] = m_backupDirectory;
                overview["dataDirectory"] = m_dataDirectory;
                overview["restoredDirectory"] = m_restoredDirectory;
                emit maintenanceReady(overview);
            });
    initializeExceptionConnections();
    initializeBackupConnections();
    m_maintenanceThread.start();
    m_maintenanceTimer = new QTimer(this);
    m_maintenanceTimer->setInterval(60000);
    connect(m_maintenanceTimer, &QTimer::timeout, this,
            &WorkbenchController::checkAutomaticMaintenance);
    m_maintenanceTimer->start();
}

void WorkbenchController::refreshMaintenance()
{
    // 接收后台或管理员会话检查失败原因。
    QString error;
    if (!requireAdministrator(&error, false))
    {
        emit maintenanceMessage(error, true);
        return;
    }
    if (!m_ready)
    {
        // 原库损坏时仍显示本机备份位置，供管理员恢复到新目录。
        emit maintenanceReady(QJsonObject{{"exceptions", QJsonArray{}},
                                          {"audit", QJsonArray{}},
                                          {"suspendedStations", QJsonArray{}},
                                          {"runTimeoutSeconds", m_executionLimits.runSeconds},
                                          {"stepTimeoutSeconds", m_executionLimits.stepSeconds},
                                          {"backupDirectory", m_backupDirectory},
                                          {"dataDirectory", m_dataDirectory},
                                          {"restoredDirectory", m_restoredDirectory}});
        return;
    }
    QMetaObject::invokeMethod(m_repository, &Repository::queryMaintenance);
}
