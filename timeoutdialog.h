#pragma once
#include "maintenancepage.h"
#include <QJsonObject>

class WorkbenchController;
class QSpinBox;
class QPushButton;

// 负责新测试超时规则的编辑、快照同步和提交。
class TimeoutDialog final : public MaintenancePage
{
    Q_OBJECT
  public:
    // 创建整轮和单步超时规则窗口。
    explicit TimeoutDialog(WorkbenchController *controller, QWidget *parent = nullptr);
    // 同步后台设置，保留尚未保存的编辑。
    void showOverview(const QJsonObject &overview);
    // 按会话和后台任务状态更新输入及保存权限。
    void setAccess(bool authorized, bool busy) override;

  private:
    // 保存超时配置并再次核验权限的应用控制器。
    WorkbenchController *m_controller;
    // 分别设置整轮和单步的秒数上限。
    QSpinBox *m_runSeconds, *m_stepSeconds;
    // 提交之后新测试使用的超时规则。
    QPushButton *m_saveTimeouts;
    // 标记控件中存在尚未保存的修改。
    bool m_timeoutDirty = false;
    // 标记首次后台配置已填入控件。
    bool m_settingsLoaded = false;
};
