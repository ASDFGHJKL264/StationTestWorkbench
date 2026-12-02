#pragma once
#include "maintenancepage.h"
#include <QJsonObject>

class WorkbenchController;
class QCheckBox;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

// 负责人工结算异常任务及停用工位的恢复确认。
class ExceptionDialog final : public MaintenancePage
{
    Q_OBJECT
  public:
    // 创建异常任务和停用工位处置窗口。
    explicit ExceptionDialog(WorkbenchController *controller, QWidget *parent = nullptr);
    // 同步异常列表并保持当前选中身份。
    void showOverview(const QJsonObject &overview);
    // 按会话和共享维护任务状态更新操作权限。
    void setAccess(bool authorized, bool busy) override;
    // 会话结束后清空任务、原因和设备确认。
    void clearSensitive();

  private:
    // 按所选身份、填写原因和设备确认状态更新按钮。
    void updateSelectionActions();
    // 固定选中运行后确认设备停止并请求人工处置。
    void resolveSelected();
    // 固定选中工位后确认设备复位并请求重新启用。
    void resumeSelected();
    // 执行权限核验及处置流程的应用控制器。
    WorkbenchController *m_controller;
    // 分别显示待核对任务和已停用工位。
    QTableWidget *m_exceptions, *m_suspended;
    // 分别填写人工结算原因及重新启用原因。
    QPlainTextEdit *m_manualReason, *m_resumeReason;
    // 分别确认旧设备已停止及已复位。
    QCheckBox *m_stopped, *m_reset;
    // 分别提交人工结算和重新启用。
    QPushButton *m_resolve, *m_resume;
    // 标记共享的备份或恢复任务仍在执行。
    bool m_busy = false;
};
