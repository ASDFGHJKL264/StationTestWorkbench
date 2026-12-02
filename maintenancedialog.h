#pragma once
#include <QDialog>
#include <QJsonObject>
#include <QList>

class WorkbenchController;
class BackupRestoreDialog;
class TimeoutDialog;
class ExceptionDialog;
class AuditDialog;
class MaintenancePage;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

// 维护中心只负责管理员认证及四个业务子窗口的会话协调。
class MaintenanceDialog final : public QDialog
{
    Q_OBJECT
  public:
    // 创建管理员维护窗口，由 controller 再次核验所有敏感操作。
    explicit MaintenanceDialog(WorkbenchController *controller, QWidget *parent = nullptr);

  protected:
    // 关闭维护中心时关闭子窗口并退出认证，后台任务继续运行。
    void done(int result) override;

  private:
    // 构建管理员首次设置和登录区域。
    void buildAuthentication(QVBoxLayout *layout);
    // 核验会话后打开指定维护子窗口。
    void openWindow(QDialog *window);
    // 将已认证的后台快照分发给各业务窗口。
    void showOverview(const QJsonObject &overview);
    // 按当前登录和后台任务状态更新控件权限。
    void updateAuthorization();
    // 向维护中心及各子窗口同步操作结果。
    void showMessage(const QString &message, bool error = false);
    // 负责认证与后台维护操作的应用控制器。
    WorkbenchController *m_controller;
    // 管理员名、密码和首次设置的密码确认。
    QLineEdit *m_user, *m_password, *m_confirmation;
    // 显示管理员设置及会话状态。
    QLabel *m_authState;
    // 首次设置、登录和立即退出会话入口。
    QPushButton *m_setup, *m_login, *m_logout;
    // 独立负责数据库备份恢复的业务窗口。
    BackupRestoreDialog *m_dataWindow;
    // 独立负责新测试超时设置的业务窗口。
    TimeoutDialog *m_timeoutWindow;
    // 独立负责异常任务和工位处置的业务窗口。
    ExceptionDialog *m_exceptionWindow;
    // 独立负责操作记录展示的业务窗口。
    AuditDialog *m_auditWindow;
    // 统一转发状态和权限到四个维护业务窗口。
    QList<MaintenancePage *> m_pages;
    // 四个入口仅在管理员会话有效时可用。
    QPushButton *m_openData, *m_openTimeouts, *m_openExceptions, *m_openAudit;
    // 与首次确认输入框一起隐藏的标题。
    QLabel *m_confirmationLabel;
    // 显示当前维护操作的结果和失败原因。
    QLabel *m_status;
    // 重新读取待处置任务和维护记录。
    QPushButton *m_refresh;
    // 标记备份或恢复任务仍在执行。
    bool m_busy = false;
    // 记录上一次权限状态，识别会话过期或退出。
    bool m_authorized = false;
    // 标记已请求重启，避免连续打开维护窗口。
    bool m_restartRequested = false;
};
