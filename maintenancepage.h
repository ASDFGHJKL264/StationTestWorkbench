#pragma once
#include <QDialog>
#include <QStringList>

class QLabel;
class QTableWidget;
class QVBoxLayout;

namespace MaintenanceUi
{
// 创建可换行的状态或字段标签。
QLabel *note(const QString &text, QWidget *parent);
// 创建整行选择且只读的维护表格。
QTableWidget *makeTable(const QStringList &headers, QWidget *parent);
// 将后台事件时间转为本地显示。
QString localTime(const QString &value);
} // namespace MaintenanceUi

// 提供维护子窗口共用的外观和结果显示。
class MaintenancePage : public QDialog
{
    Q_OBJECT
  public:
    // 创建可重复打开、适配屏幕的维护子窗口。
    MaintenancePage(QWidget *parent, const char *name, const QString &title, const QSize &preferred,
                    const QSize &minimum);
    // 显示由维护中心统一转发的操作结果。
    void displayMessage(const QString &message, bool error);
    // 按会话和后台任务状态更新当前业务的控件。
    virtual void setAccess(bool authorized, bool busy) = 0;
  signals:
    // 将本窗口操作结果转交维护中心及其它维护窗口。
    void messageRequested(const QString &message, bool error = false);

  protected:
    // 为当前窗口添加可选择文字的结果标签。
    void addStatus(QVBoxLayout *layout);

  private:
    // 显示本窗口最近一次维护操作结果。
    QLabel *m_status = nullptr;
};
