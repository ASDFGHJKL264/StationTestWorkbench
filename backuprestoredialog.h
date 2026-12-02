#pragma once
#include "maintenancepage.h"
#include <QJsonObject>

class WorkbenchController;
class QLabel;
class QPushButton;

// 负责备份、验证、恢复和切换数据库的界面流程。
class BackupRestoreDialog final : public MaintenancePage
{
    Q_OBJECT
  public:
    // 创建备份恢复窗口并订阅对应后台完成事件。
    explicit BackupRestoreDialog(WorkbenchController *controller, QWidget *parent = nullptr);
    // 接收备份位置和可切换的数据目录。
    void showOverview(const QJsonObject &overview);
    // 按会话和共享维护任务状态更新操作入口。
    void setAccess(bool authorized, bool busy) override;
    // 清除失败的重启请求，允许重新操作。
    void clearRestartRequest();
  signals:
    // 同步备份维护任务状态，让其它窗口暂缓敏感操作。
    void busyChanged(bool busy);
    // 同步已请求切换重启的状态。
    void restartPendingChanged(bool pending);

  private:
    // 根据本窗口状态刷新备份与切换按钮。
    void updateActions();
    // 更新任务状态并通知维护中心。
    void setBusy(bool busy);
    // 选择新的备份文件名并请求一致性备份。
    void backup();
    // 选择备份并请求内容和完整性检查。
    void validateBackup();
    // 选择备份及新空目录，确认后请求还原。
    void restore();
    // 负责实际备份恢复及权限核验的应用控制器。
    WorkbenchController *m_controller;
    // 显示当前数据目录下的自动备份位置。
    QLabel *m_backupDirectoryLabel;
    // 分别触发备份、验证、恢复和切换重启。
    QPushButton *m_backup, *m_validate, *m_restore, *m_activate;
    // 保存最近一次后台快照中的自动备份目录。
    QString m_backupDirectory;
    // 保存成功恢复的新数据目录，供切换使用。
    QString m_restoredDirectory;
    // 标记最近一次维护中心核验后的会话状态。
    bool m_authorized = false;
    // 标记共享的备份或恢复任务仍在执行。
    bool m_busy = false;
    // 防止连续请求重启切换数据目录。
    bool m_restartRequested = false;
};
