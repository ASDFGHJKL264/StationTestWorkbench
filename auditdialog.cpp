#include "auditdialog.h"
#include <QJsonArray>
#include <QTableWidget>
#include <QVBoxLayout>

using MaintenanceUi::makeTable;

namespace
{
// 将后台记录中的操作类型转成易读的中文名称。
QString actionLabel(const QString &action)
{
    // 统一比较大小写不同的操作代码。
    const auto name = action.toLower();
    if (name == "timeout" || name == "run_timeout")
        return QStringLiteral("测试超时");
    if (name == "manual_resolution" || name == "manual_resolve" || name == "manual_disposition")
        return QStringLiteral("人工结算");
    if (name == "station_suspended" || name == "station_suspend")
        return QStringLiteral("停用工位");
    if (name == "station_resumed" || name == "station_resume" || name == "resume_station")
        return QStringLiteral("重新启用工位");
    if (name == "admin_configured")
        return QStringLiteral("首次设置管理员");
    if (name == "login_failed")
        return QStringLiteral("管理员登录失败");
    if (name == "login")
        return QStringLiteral("管理员登录");
    if (name == "logout")
        return QStringLiteral("管理员退出");
    if (name == "backup_failed")
        return QStringLiteral("数据库备份失败");
    if (name == "backup")
        return QStringLiteral("数据库备份");
    if (name == "restore_failed")
        return QStringLiteral("恢复失败");
    if (name == "restore_staged")
        return QStringLiteral("恢复到新目录");
    if (name == "restore_activated")
        return QStringLiteral("切换恢复数据");
    if (name == "restored_database_opened")
        return QStringLiteral("打开恢复数据库");
    if (name == "timeout_settings")
        return QStringLiteral("修改测试时限");
    return action;
}

} // namespace

AuditDialog::AuditDialog(QWidget *parent)
    : MaintenancePage(parent, "maintenanceAuditDialog", QStringLiteral("操作记录"),
                      QSize(1000, 580), QSize(700, 360))
{
    // 将可滚动的审计表格作为窗口主体。
    auto *layout = new QVBoxLayout(this);
    m_audit =
        makeTable({QStringLiteral("时间（本地）"), QStringLiteral("操作人"), QStringLiteral("操作"),
                   QStringLiteral("测试编号"), QStringLiteral("工位"), QStringLiteral("原因")},
                  this);
    m_audit->setObjectName("maintenanceAuditTable");
    layout->addWidget(m_audit, 1);
    addStatus(layout);
}

void AuditDialog::showOverview(const QJsonObject &overview)
{
    m_audit->setRowCount(0);
    for (const auto &value : overview.value("audit").toArray())
    {
        // 保存当前需要展示的维护事件。
        const auto record = value.toObject();
        // 保存当前维护事件的显示行。
        const int row = m_audit->rowCount();
        m_audit->insertRow(row);
        m_audit->setItem(
            row, 0,
            new QTableWidgetItem(MaintenanceUi::localTime(record.value("occurredAt").toString())));
        m_audit->setItem(row, 1, new QTableWidgetItem(record.value("actor").toString()));
        m_audit->setItem(row, 2,
                         new QTableWidgetItem(actionLabel(record.value("action").toString())));
        m_audit->setItem(row, 3, new QTableWidgetItem(record.value("runId").toString()));
        m_audit->setItem(
            row, 4,
            new QTableWidgetItem(record.value("stationId").toInt() > 0
                                     ? QString::number(record.value("stationId").toInt())
                                     : QString()));
        m_audit->setItem(row, 5, new QTableWidgetItem(record.value("reason").toString()));
    }
}

void AuditDialog::setAccess(bool authorized, bool)
{
    m_audit->setEnabled(authorized);
}

void AuditDialog::clearSensitive()
{
    m_audit->setRowCount(0);
}
