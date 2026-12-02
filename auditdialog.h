#pragma once
#include "maintenancepage.h"
#include <QJsonObject>

class QTableWidget;

// 展示最近一百条管理员和异常处理操作记录。
class AuditDialog final : public MaintenancePage
{
    Q_OBJECT
  public:
    // 创建只读的维护操作记录窗口。
    explicit AuditDialog(QWidget *parent = nullptr);
    // 将后台操作事件转换为本地时间及中文名称。
    void showOverview(const QJsonObject &overview);
    // 根据当前会话启用或禁用记录表。
    void setAccess(bool authorized, bool busy) override;
    // 会话结束后清空操作记录。
    void clearSensitive();

  private:
    // 展示操作时间、操作者、关联测试和原因。
    QTableWidget *m_audit;
};
