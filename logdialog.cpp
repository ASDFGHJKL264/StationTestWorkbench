#include "logdialog.h"
#include "models.h"
#include "toolstyle.h"
#include "ui_logdialog.h"
#include "workbenchcontroller.h"
#include <QGuiApplication>
#include <QLabel>
#include <QListView>
#include <QScreen>
#include <QScrollBar>

LogDialog::LogDialog(WorkbenchController *controller, QWidget *parent)
    : QDialog(parent), m_logs(new BoundedLogModel(1000, this))
{
    // 从Designer布局取得日志视图和缓存条数标签。
    Ui::LogDialog ui;
    ui.setupUi(this);
    m_logView = ui.logView;
    m_count = ui.logCountLabel;
    setAttribute(Qt::WA_DeleteOnClose, false);
    setPalette(ToolStyle::lightPalette());
    setStyleSheet(ToolStyle::stylesheet());
    // 限制窗口尺寸，适配当前屏幕可用区域。
    if (auto *screen = QGuiApplication::primaryScreen())
        resize(qMin(width(), screen->availableGeometry().width() - 40),
               qMin(height(), screen->availableGeometry().height() - 60));
    m_logView->setModel(m_logs);
    connect(controller, &WorkbenchController::logMessage, this,
            [this](const QString &text, bool warning)
            {
                // 用户停在末尾时才跟随新日志。
                const bool atBottom = m_logView->verticalScrollBar()->value() >=
                                      m_logView->verticalScrollBar()->maximum() - 2;
                m_logs->append(text, warning);
                m_count->setText(QStringLiteral("%1 条").arg(m_logs->rowCount()));
                if (atBottom)
                    m_logView->scrollToBottom();
            });
}
