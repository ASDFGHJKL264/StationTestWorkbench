#include "maintenancedialog.h"
#include "backuprestoredialog.h"
#include "timeoutdialog.h"
#include "exceptiondialog.h"
#include "auditdialog.h"
#include "workbenchcontroller.h"
#include "toolstyle.h"
#include <QGridLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

using MaintenanceUi::note;

MaintenanceDialog::MaintenanceDialog(WorkbenchController *controller, QWidget *parent)
    : QDialog(parent), m_controller(controller)
{
    setObjectName("maintenanceDialog");
    setWindowTitle(QStringLiteral("管理员维护"));
    setStyleSheet(ToolStyle::stylesheet());
    setPalette(ToolStyle::lightPalette());
    resize(620, 350);
    // 限制窗口尺寸，适配当前屏幕可用区域。
    if (auto *screen = QGuiApplication::primaryScreen())
        resize(qMin(620, screen->availableGeometry().width() - 40),
               qMin(350, screen->availableGeometry().height() - 60));
    // 保存维护窗口的整体布局。
    auto *layout = new QVBoxLayout(this);
    buildAuthentication(layout);
    m_dataWindow = new BackupRestoreDialog(m_controller, this);
    m_timeoutWindow = new TimeoutDialog(m_controller, this);
    m_exceptionWindow = new ExceptionDialog(m_controller, this);
    m_auditWindow = new AuditDialog(this);
    m_pages = {m_dataWindow, m_timeoutWindow, m_exceptionWindow, m_auditWindow};
    for (auto *page : m_pages)
        connect(page, &MaintenancePage::messageRequested, this, &MaintenanceDialog::showMessage);
    connect(m_dataWindow, &BackupRestoreDialog::busyChanged, this,
            [this](bool busy)
            {
                m_busy = busy;
                updateAuthorization();
            });
    connect(m_dataWindow, &BackupRestoreDialog::restartPendingChanged, this,
            [this](bool pending)
            {
                m_restartRequested = pending;
                updateAuthorization();
            });
    // 保存各维护子窗口的独立入口。
    auto *navigation = new QGridLayout;
    m_openData = new QPushButton(QStringLiteral("备份与恢复"), this);
    m_openData->setObjectName("openDataMaintenanceButton");
    m_openTimeouts = new QPushButton(QStringLiteral("测试超时"), this);
    m_openTimeouts->setObjectName("openTimeoutSettingsButton");
    m_openExceptions = new QPushButton(QStringLiteral("异常处置"), this);
    m_openExceptions->setObjectName("openExceptionMaintenanceButton");
    m_openAudit = new QPushButton(QStringLiteral("操作记录"), this);
    m_openAudit->setObjectName("openMaintenanceAuditButton");
    for (auto *button : {m_openData, m_openTimeouts, m_openExceptions, m_openAudit})
        button->setMinimumHeight(40);
    navigation->addWidget(m_openData, 0, 0);
    navigation->addWidget(m_openTimeouts, 0, 1);
    navigation->addWidget(m_openExceptions, 1, 0);
    navigation->addWidget(m_openAudit, 1, 1);
    layout->addLayout(navigation);
    connect(m_openData, &QPushButton::clicked, this, [this] { openWindow(m_dataWindow); });
    connect(m_openTimeouts, &QPushButton::clicked, this, [this] { openWindow(m_timeoutWindow); });
    connect(m_openExceptions, &QPushButton::clicked, this,
            [this] { openWindow(m_exceptionWindow); });
    connect(m_openAudit, &QPushButton::clicked, this, [this] { openWindow(m_auditWindow); });
    m_status = note({}, this);
    m_status->setObjectName("maintenanceStatusLabel");
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_status->hide();
    layout->addWidget(m_status);
    // 保存维护记录的刷新入口。
    auto *footer = new QHBoxLayout;
    m_refresh = new QPushButton(QStringLiteral("刷新维护记录"), this);
    m_refresh->setObjectName("maintenanceRefreshButton");
    footer->addWidget(m_refresh);
    footer->addStretch();
    layout->addLayout(footer);
    connect(m_refresh, &QPushButton::clicked, m_controller,
            &WorkbenchController::refreshMaintenance);
    connect(m_controller, &WorkbenchController::maintenanceReady, this,
            &MaintenanceDialog::showOverview);
    // 后台在窗口打开后才就绪时，补读当前维护快照。
    connect(m_controller, &WorkbenchController::ready, this,
            [this](bool ok)
            {
                if (ok && m_controller->adminAuthorized())
                    m_controller->refreshMaintenance();
            });
    // 后台提示不解除仍在执行的备份任务。
    connect(m_controller, &WorkbenchController::maintenanceMessage, this,
            [this](const QString &message, bool error)
            {
                if (error)
                    m_dataWindow->clearRestartRequest();
                showMessage(message, error);
                updateAuthorization();
            });
    // 定时反映会话到期，后台接口仍会逐次核验权限。
    auto *authorizationTimer = new QTimer(this);
    authorizationTimer->setInterval(1000);
    connect(authorizationTimer, &QTimer::timeout, this, &MaintenanceDialog::updateAuthorization);
    authorizationTimer->start();
    updateAuthorization();
    if (m_authorized)
        m_controller->refreshMaintenance();
}

void MaintenanceDialog::buildAuthentication(QVBoxLayout *layout)
{
    // 保存首次设置和登录控件所在分组。
    auto *group = new QGroupBox(QStringLiteral("管理员身份"), this);
    // 排列管理员名、密码和首次确认输入框。
    auto *grid = new QGridLayout(group);
    m_user = new QLineEdit(group);
    m_user->setObjectName("adminUserInput");
    m_user->setMaxLength(40);
    m_user->setPlaceholderText(QStringLiteral("首次设置管理员名"));
    m_password = new QLineEdit(group);
    m_password->setObjectName("adminPasswordInput");
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setMaxLength(128);
    m_password->setPlaceholderText(QStringLiteral("至少10个字符"));
    m_confirmation = new QLineEdit(group);
    m_confirmation->setObjectName("adminConfirmInput");
    m_confirmation->setEchoMode(QLineEdit::Password);
    m_confirmation->setMaxLength(128);
    m_confirmation->setPlaceholderText(QStringLiteral("再次输入密码"));
    grid->addWidget(new QLabel(QStringLiteral("管理员名"), group), 0, 0);
    grid->addWidget(m_user, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("密码"), group), 1, 0);
    grid->addWidget(m_password, 1, 1);
    m_confirmationLabel = new QLabel(QStringLiteral("确认密码"), group);
    grid->addWidget(m_confirmationLabel, 2, 0);
    grid->addWidget(m_confirmation, 2, 1);
    m_authState = note({}, group);
    m_authState->setObjectName("adminStateLabel");
    grid->addWidget(m_authState, 3, 0, 1, 2);
    // 排列登录相关按钮，首次设置不会提供默认密码。
    auto *actions = new QHBoxLayout;
    m_setup = new QPushButton(QStringLiteral("首次设置管理员"), group);
    m_setup->setObjectName("adminSetupButton");
    m_login = new QPushButton(QStringLiteral("登录"), group);
    m_login->setObjectName("adminLoginButton");
    m_logout = new QPushButton(QStringLiteral("退出登录"), group);
    m_logout->setObjectName("adminLogoutButton");
    actions->addStretch();
    actions->addWidget(m_setup);
    actions->addWidget(m_login);
    actions->addWidget(m_logout);
    grid->addLayout(actions, 4, 0, 1, 2);
    layout->addWidget(group);
    // 首次设置完成或失败后都清空两个密码输入框。
    connect(m_setup, &QPushButton::clicked, this,
            [this]
            {
                // 保存本次首次设置失败的具体原因。
                QString error;
                // 捕获当前输入，交给控制器创建本机管理员。
                const bool ok = m_controller->configureAdministrator(
                    m_user->text(), m_password->text(), m_confirmation->text(), &error);
                m_password->clear();
                m_confirmation->clear();
                showMessage(ok ? QStringLiteral("管理员已设置") : error, !ok);
                updateAuthorization();
                if (ok)
                    m_controller->refreshMaintenance();
            });
    // 登录结果只显示成功状态或原因，不保留输入的密码。
    connect(m_login, &QPushButton::clicked, this,
            [this]
            {
                // 保存本次登录失败的原因。
                QString error;
                // 保存控制器核验管理员后的结果。
                const bool ok =
                    m_controller->loginAdministrator(m_user->text(), m_password->text(), &error);
                m_password->clear();
                m_confirmation->clear();
                showMessage(ok ? QStringLiteral("已登录") : error, !ok);
                updateAuthorization();
                if (ok)
                    m_controller->refreshMaintenance();
            });
    connect(m_password, &QLineEdit::returnPressed, this,
            [this]
            {
                if (m_login->isEnabled())
                    m_login->click();
            });
    connect(m_logout, &QPushButton::clicked, this,
            [this]
            {
                m_controller->logoutAdministrator();
                m_password->clear();
                m_confirmation->clear();
                updateAuthorization();
                showMessage(QStringLiteral("已退出登录"));
            });
}

void MaintenanceDialog::openWindow(QDialog *window)
{
    updateAuthorization();
    if (!m_controller->adminAuthorized() || m_restartRequested)
        return;
    window->show();
    window->raise();
    window->activateWindow();
    m_controller->refreshMaintenance();
}

void MaintenanceDialog::done(int result)
{
    for (auto *page : m_pages)
        page->close();
    m_controller->logoutAdministrator();
    m_password->clear();
    m_confirmation->clear();
    m_exceptionWindow->clearSensitive();
    updateAuthorization();
    QDialog::done(result);
}

void MaintenanceDialog::showOverview(const QJsonObject &overview)
{
    if (!m_controller->adminAuthorized())
        return;
    m_dataWindow->showOverview(overview);
    m_timeoutWindow->showOverview(overview);
    m_exceptionWindow->showOverview(overview);
    m_auditWindow->showOverview(overview);
    updateAuthorization();
}

void MaintenanceDialog::updateAuthorization()
{
    // 保存当前控制器核验后的管理员权限。
    const bool authorized = m_controller->adminAuthorized();
    // 保存凭据是否已经设置，损坏配置也按已设置处理。
    const bool configured = m_controller->adminConfigured();
    if (m_authorized && !authorized)
    {
        m_exceptionWindow->clearSensitive();
        m_auditWindow->clearSensitive();
        m_password->clear();
        m_confirmation->clear();
        showMessage(QStringLiteral("会话已结束，请重新登录"));
    }
    m_authorized = authorized;
    m_authState->setText(authorized ? QStringLiteral("%1 · 已登录").arg(m_controller->adminActor())
                         : configured ? QStringLiteral("未登录")
                                      : QStringLiteral("未设置管理员"));
    m_user->setEnabled(!authorized);
    m_user->setPlaceholderText(configured ? QStringLiteral("管理员名")
                                          : QStringLiteral("设置管理员名"));
    m_password->setEnabled(!authorized);
    m_confirmation->setEnabled(!authorized && !configured);
    m_confirmation->setVisible(!configured);
    m_confirmationLabel->setVisible(!configured);
    m_setup->setEnabled(!authorized && !configured);
    m_login->setEnabled(!authorized && configured);
    m_logout->setEnabled(authorized);
    for (auto *button : {m_openData, m_openTimeouts, m_openExceptions, m_openAudit})
        button->setEnabled(authorized && !m_restartRequested);
    for (auto *page : m_pages)
        page->setAccess(authorized, m_busy);
    m_refresh->setEnabled(authorized && !m_busy);
}

void MaintenanceDialog::showMessage(const QString &message, bool error)
{
    m_status->setText(message);
    m_status->setVisible(!message.isEmpty());
    m_status->setStyleSheet(error ? "QLabel { color:#a82432; }" : "QLabel { color:#333333; }");
    for (auto *page : m_pages)
        page->displayMessage(message, error);
}
