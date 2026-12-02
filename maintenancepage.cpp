#include "maintenancepage.h"
#include "toolstyle.h"
#include <QDateTime>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QScreen>
#include <QTableWidget>
#include <QVBoxLayout>

namespace MaintenanceUi
{
QLabel *note(const QString &text, QWidget *parent)
{
    // 保存需要加入页面的说明控件。
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    return label;
}

QTableWidget *makeTable(const QStringList &headers, QWidget *parent)
{
    // 保存用于展示后台身份快照的表格。
    auto *table = new QTableWidget(0, headers.size(), parent);
    table->setHorizontalHeaderLabels(headers);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setSortingEnabled(false);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    return table;
}

QString localTime(const QString &value)
{
    // 保存后台传来的 ISO 时间。
    const auto parsed = QDateTime::fromString(value, Qt::ISODateWithMs);
    return parsed.isValid() ? parsed.toLocalTime().toString("yyyy-MM-dd HH:mm:ss") : value;
}
} // namespace MaintenanceUi

MaintenancePage::MaintenancePage(QWidget *parent, const char *name, const QString &title,
                                 const QSize &preferred, const QSize &minimum)
    : QDialog(parent)
{
    setObjectName(name);
    setWindowTitle(title);
    setWindowModality(Qt::NonModal);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setPalette(ToolStyle::lightPalette());
    setStyleSheet(ToolStyle::stylesheet());
    // 保存当前屏幕允许使用的窗口大小。
    QSize available(1280, 900);
    if (auto *screen = QGuiApplication::primaryScreen())
        available = screen->availableGeometry().size() - QSize(40, 60);
    setMinimumSize(minimum.boundedTo(available));
    resize(preferred.boundedTo(available));
}

void MaintenancePage::addStatus(QVBoxLayout *layout)
{
    m_status = MaintenanceUi::note({}, this);
    m_status->setObjectName(objectName() + "StatusLabel");
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_status->hide();
    layout->addWidget(m_status);
}

void MaintenancePage::displayMessage(const QString &message, bool error)
{
    m_status->setText(message);
    m_status->setVisible(!message.isEmpty());
    m_status->setStyleSheet(error ? "QLabel { color:#a82432; }" : "QLabel { color:#333333; }");
}
