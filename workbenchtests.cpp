#include "workbenchcontroller.h"
#include "testengine.h"
#include "domain.h"
#include <QTimer>
#include <QFile>
#include <QJsonDocument>
#include <QDir>
#include <QDateTime>
#include <QUuid>
#include <QCoreApplication>
#include <QEvent>

void WorkbenchController::startTest(int stationId, const QString &sn, const QString &version)
{
    if (!m_ready || m_stopping || m_restoreInFlight)
    {
        log(QStringLiteral("后台尚未就绪或正在恢复数据库，暂不能开始测试"), true);
        return;
    }
    // 保存按用户所选版本找到的已发布配方。
    QJsonObject recipe;
    for (const auto &v : m_recipes)
        if (v.toObject()["version"] == version)
        {
            recipe = v.toObject();
            break;
        }
    // 绑定新 runId、工位、SN 和配方快照，形成一次测试请求。
    QJsonObject run{{"runId", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                    {"stationId", stationId},
                    {"sn", sn.trimmed()},
                    {"recipeVersion", version},
                    {"recipe", recipe}};
    // 接收测试请求校验失败的具体原因。
    QString error;
    if (!Domain::validateRun(run, &error))
    {
        log(error, true);
        return;
    }
    // 捕获 e 引擎指针和 run 请求副本，排队到网络线程申请开始。
    QMetaObject::invokeMethod(m_engine, [e = m_engine, run] { e->requestStart(run); });
}

void WorkbenchController::previewRecipe(int stationId, const QString &version)
{
    if (!m_ready || m_stopping || stationId < 1 || stationId > 4)
        return;
    for (const auto &value : m_recipes)
    {
        // 保存当前候选配方，供版本匹配后发送预览。
        const auto recipe = value.toObject();
        if (recipe["version"].toString() != version)
            continue;
        // 捕获 engine 引擎指针和配方副本，在网络线程更新工位预览。
        QMetaObject::invokeMethod(m_engine, [engine = m_engine, stationId, recipe]
                                  { engine->previewRecipe(stationId, recipe); });
        return;
    }
}

void WorkbenchController::cancelTest(int id)
{
    if (m_ready && !m_stopping)
        // 捕获 e 引擎指针和 id 工位编号，在网络线程申请取消。
        QMetaObject::invokeMethod(m_engine, [e = m_engine, id] { e->cancel(id); });
}
void WorkbenchController::retryReconciliation(int stationId)
{
    if (m_ready && !m_stopping)
        // 捕获 engine 引擎指针和工位编号，排队进行手动状态核对。
        QMetaObject::invokeMethod(m_engine, [engine = m_engine, stationId]
                                  { engine->retryReconciliation(stationId); });
}

bool WorkbenchController::setExecutionTimeouts(int runSeconds, int stepSeconds)
{
    // 接收期限设置的权限或写入错误。
    QString error;
    if (!requireAdministrator(&error))
    {
        maintenanceNotice(error, true);
        return false;
    }
    // 保存校验通过后的新测试期限。
    const RuntimeConfiguration::ExecutionLimits limits{runSeconds, stepSeconds};
    if (!RuntimeConfiguration::saveLimits(m_dataDirectory, limits, &error))
    {
        maintenanceNotice(error, true);
        return false;
    }
    m_executionLimits = limits;
    QMetaObject::invokeMethod(
        m_engine, [e = m_engine, limits]
        { e->configureTimeouts(limits.runSeconds * 1000LL, limits.stepSeconds * 1000LL); });
    audit(adminActor(), "TIMEOUT_SETTINGS",
          QStringLiteral("整轮%1秒；步骤%2秒；仅对新测试生效").arg(runSeconds).arg(stepSeconds));
    maintenanceNotice(QStringLiteral("测试时限已保存，将从下一次新测试开始生效"), false);
    refreshMaintenance();
    return true;
}
