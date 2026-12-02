#include "workbenchcontroller.h"
#include "adminaccess.h"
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

bool WorkbenchController::adminConfigured() const
{
    return m_adminAccess && m_adminAccess->isConfigured();
}
bool WorkbenchController::adminAuthorized() const
{
    return m_adminAccess && m_adminAccess->isAuthorized();
}
QString WorkbenchController::adminActor() const
{
    return m_adminAccess ? m_adminAccess->actor() : QString();
}
bool WorkbenchController::configureAdministrator(const QString &user, const QString &password,
                                                 const QString &confirmation, QString *error)
{
    if (!m_adminAccess || m_stopping)
    {
        if (error)
            *error = QStringLiteral("维护模块尚未就绪");
        return false;
    }
    // 接收认证失败原因，避免将密码拼入任何日志。
    QString failure;
    // 保存首次管理员设置是否成功。
    const bool ok = m_adminAccess->configure(user, password, confirmation, &failure);
    if (ok)
        audit(adminActor(), "ADMIN_CONFIGURED", QStringLiteral("首次设置本机管理员"));
    if (error)
        *error = failure;
    return ok;
}
bool WorkbenchController::loginAdministrator(const QString &user, const QString &password,
                                             QString *error)
{
    if (!m_adminAccess || m_stopping)
    {
        if (error)
            *error = QStringLiteral("维护模块尚未就绪");
        return false;
    }
    // 接收账号校验结果，不记录任何认证材料。
    QString failure;
    // 保存本次管理员认证是否成功。
    const bool ok = m_adminAccess->login(user, password, &failure);
    audit(ok ? adminActor() : QStringLiteral("未认证"), ok ? "LOGIN" : "LOGIN_FAILED",
          ok ? QStringLiteral("管理员登录") : QStringLiteral("管理员认证未通过"));
    if (error)
        *error = failure;
    return ok;
}
void WorkbenchController::logoutAdministrator()
{
    if (m_adminAccess)
    {
        if (adminAuthorized())
            audit(adminActor(), "LOGOUT", QStringLiteral("管理员退出登录"));
        m_adminAccess->logout();
    }
}
bool WorkbenchController::requireAdministrator(QString *error, bool requireDatabase) const
{
    if (!m_started || (requireDatabase && !m_ready) || m_stopping)
        *error = QStringLiteral("后台尚未就绪");
    else if (!adminAuthorized())
        *error = QStringLiteral("请先登录管理员；登录有效期为5分钟");
    else
        return true;
    return false;
}
