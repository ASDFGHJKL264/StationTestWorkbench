#include "backuprestoredialog.h"
#include "workbenchcontroller.h"
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

using MaintenanceUi::note;

BackupRestoreDialog::BackupRestoreDialog(WorkbenchController *controller, QWidget *parent)
    : MaintenancePage(parent, "maintenanceDataDialog", QStringLiteral("备份与恢复"),
                      QSize(700, 300), QSize(520, 240)),
      m_controller(controller)
{
    // 排列备份路径和操作入口。
    auto *layout = new QVBoxLayout(this);
    // 保存备份文件位置及维护操作。
    auto *backupGroup = new QGroupBox(QStringLiteral("数据库备份"), this);
    // 排列备份位置和操作按钮。
    auto *backupLayout = new QVBoxLayout(backupGroup);
    m_backupDirectoryLabel = note(QStringLiteral("—"), backupGroup);
    m_backupDirectoryLabel->setObjectName("backupDirectoryLabel");
    m_backupDirectoryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    backupLayout->addWidget(m_backupDirectoryLabel);
    // 分行排列备份与恢复操作。
    auto *actions = new QGridLayout;
    m_backup = new QPushButton(QStringLiteral("立即备份"), backupGroup);
    m_backup->setObjectName("maintenanceBackupButton");
    m_validate = new QPushButton(QStringLiteral("验证备份"), backupGroup);
    m_validate->setObjectName("maintenanceValidateButton");
    m_restore = new QPushButton(QStringLiteral("恢复到新目录"), backupGroup);
    m_restore->setObjectName("maintenanceRestoreButton");
    m_activate = new QPushButton(QStringLiteral("切换并重启"), backupGroup);
    m_activate->setObjectName("maintenanceActivateButton");
    actions->addWidget(m_backup, 0, 0);
    actions->addWidget(m_validate, 0, 1);
    actions->addWidget(m_restore, 1, 0);
    actions->addWidget(m_activate, 1, 1);
    backupLayout->addLayout(actions);
    layout->addWidget(backupGroup);
    layout->addStretch();
    addStatus(layout);
    connect(m_backup, &QPushButton::clicked, this, &BackupRestoreDialog::backup);
    connect(m_validate, &QPushButton::clicked, this, &BackupRestoreDialog::validateBackup);
    connect(m_restore, &QPushButton::clicked, this, &BackupRestoreDialog::restore);
    connect(m_activate, &QPushButton::clicked, this,
            [this]
            {
                // 固定本次成功恢复的新目录，避免后续刷新改变重启目标。
                const auto directory = m_restoredDirectory;
                if (!m_controller->adminAuthorized() || directory.isEmpty())
                    return;
                if (QMessageBox::question(
                        this, QStringLiteral("切换数据库"),
                        QStringLiteral("重启工作台并使用以下目录？\n%1\n原数据库保留。")
                            .arg(directory)) != QMessageBox::Yes)
                    return;
                m_restartRequested = true;
                emit restartPendingChanged(true);
                updateActions();
                m_controller->activateRestoredDatabase(directory);
            });
    // 备份任务无论成功或失败都恢复操作按钮。
    connect(m_controller, &WorkbenchController::backupFinished, this,
            [this](const QString &path, bool ok, const QString &error)
            {
                setBusy(false);
                emit messageRequested(ok ? QStringLiteral("备份已完成并通过验证：") + path
                                         : QStringLiteral("备份失败：") + error,
                                      !ok);
                if (m_controller->adminAuthorized())
                    m_controller->refreshMaintenance();
            });
    // 验证结束后只回报备份内容，不更改当前数据库。
    connect(m_controller, &WorkbenchController::validationFinished, this,
            [this](const QString &path, bool ok, const QString &error)
            {
                setBusy(false);
                emit messageRequested(ok ? QStringLiteral("备份验证通过：") + path
                                         : QStringLiteral("备份验证失败：") + error,
                                      !ok);
            });
    // 捕获成功恢复的目录，只有该目录能用于本窗口的切换入口。
    connect(m_controller, &WorkbenchController::restoreFinished, this,
            [this](const QString &directory, bool ok, const QString &error)
            {
                setBusy(false);
                if (ok)
                {
                    m_restoredDirectory = directory;
                    emit messageRequested(QStringLiteral("恢复完成：%1").arg(directory));
                }
                else
                    emit messageRequested(QStringLiteral("恢复失败：") + error, true);
                updateActions();
            });
}

void BackupRestoreDialog::showOverview(const QJsonObject &overview)
{
    m_backupDirectory = overview.value("backupDirectory").toString();
    m_backupDirectoryLabel->setText(m_backupDirectory.isEmpty() ? QStringLiteral("—")
                                                                : m_backupDirectory);
    m_restoredDirectory = overview.value("restoredDirectory").toString();
    updateActions();
}

void BackupRestoreDialog::setAccess(bool authorized, bool busy)
{
    m_authorized = authorized;
    m_busy = busy;
    updateActions();
}

void BackupRestoreDialog::clearRestartRequest()
{
    m_restartRequested = false;
    emit restartPendingChanged(false);
    updateActions();
}

void BackupRestoreDialog::updateActions()
{
    m_backup->setEnabled(m_authorized && !m_busy);
    m_validate->setEnabled(m_authorized && !m_busy);
    m_restore->setEnabled(m_authorized && !m_busy);
    m_activate->setEnabled(m_authorized && !m_busy && !m_restoredDirectory.isEmpty() &&
                           !m_restartRequested);
}

void BackupRestoreDialog::setBusy(bool busy)
{
    m_busy = busy;
    emit busyChanged(busy);
    updateActions();
}

void BackupRestoreDialog::backup()
{
    if (!m_controller->adminAuthorized() || m_busy)
        return;
    // 建议使用毫秒时间戳生成尚不存在的备份文件名。
    const auto suggested =
        QDir(m_backupDirectory)
            .filePath("workbench-" +
                      QDateTime::currentDateTimeUtc().toString("yyyyMMddTHHmmsszzz") + ".sqlite");
    // 捕获管理员为本次备份选择的目标路径。
    const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("备份数据库"), suggested,
                                                   QStringLiteral("SQLite 备份 (*.sqlite)"),
                                                   nullptr, QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty())
        return;
    if (QFileInfo::exists(path))
    {
        emit messageRequested(QStringLiteral("备份文件已存在，请选择新的文件名。"), true);
        return;
    }
    setBusy(true);
    emit messageRequested(QStringLiteral("正在生成并验证数据库备份……"));
    m_controller->backupDatabase(path);
}

void BackupRestoreDialog::validateBackup()
{
    if (!m_controller->adminAuthorized() || m_busy)
        return;
    // 捕获管理员需要检查的备份文件。
    const auto path =
        QFileDialog::getOpenFileName(this, QStringLiteral("验证数据库备份"), m_backupDirectory,
                                     QStringLiteral("SQLite 数据库 (*.sqlite *.db)"));
    if (path.isEmpty())
        return;
    setBusy(true);
    emit messageRequested(QStringLiteral("正在检查备份内容和完整性……"));
    m_controller->validateDatabaseBackup(path);
}

void BackupRestoreDialog::restore()
{
    if (!m_controller->adminAuthorized() || m_busy)
        return;
    // 固定本次恢复使用的备份来源。
    const auto backupPath =
        QFileDialog::getOpenFileName(this, QStringLiteral("选择要恢复的备份"), m_backupDirectory,
                                     QStringLiteral("SQLite 数据库 (*.sqlite *.db)"));
    if (backupPath.isEmpty())
        return;
    // 捕获新数据目录，后台还会重新检查其空目录及锁定条件。
    const auto directory =
        QFileDialog::getExistingDirectory(this, QStringLiteral("选择新空数据目录"));
    if (directory.isEmpty())
        return;
    if (!QDir(directory)
             .entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)
             .isEmpty())
    {
        emit messageRequested(QStringLiteral("恢复目录必须为空，请新建一个数据目录。"), true);
        return;
    }
    if (QMessageBox::question(
            this, QStringLiteral("恢复备份到新目录"),
            QStringLiteral("将以下备份恢复到新目录？\n备份：%1\n新目录：%2\n"
                           "原库和备份后的新记录仍保留在原目录，恢复成功后才能切换。")
                .arg(backupPath, directory)) != QMessageBox::Yes)
        return;
    setBusy(true);
    emit messageRequested(QStringLiteral("正在验证并恢复数据库，原库保留……"));
    m_controller->restoreDatabase(backupPath, directory);
}
