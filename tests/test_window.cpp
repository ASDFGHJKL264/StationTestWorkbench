#include "mainwindow.h"
#include "workbenchcontroller.h"
#include "repository.h"
#include "domain.h"
#include "toolstyle.h"
#include "maintenancedialog.h"
#include "stationconfigurationdialog.h"
#include "recipeeditordialog.h"
#include "runtimeconfiguration.h"
#include <QAction>
#include <QSpinBox>
#include <QFileInfo>
#include <QDialog>
#include <QMessageBox>
#include <QTest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QDir>
#include <QFontDatabase>
#include <QApplication>
#include <QFile>
#include <QFileDialog>
#include <QTimer>
#include <QComboBox>
#include <QCheckBox>
#include <QDateEdit>
#include <QLabel>
#include <QPlainTextEdit>
#include <QListView>
#include <cmath>

namespace
{
class RestoreApplicationPalette
{
  public:
    // 在离开验证作用域时恢复进入前的应用调色板。
    ~RestoreApplicationPalette()
    {
        QApplication::setPalette(m_palette);
    }

  private:
    // 保存验证前的应用调色板，结束时恢复。
    QPalette m_palette = QApplication::palette();
};

// 按 dark 开关构造用于主题切换验证的系统调色板。
QPalette systemPalette(bool dark)
{
    // 保存待设置或检查的应用及控件调色板。
    QPalette palette = QApplication::palette();
    // 提供模拟系统主题使用的背景颜色。
    const QColor background(dark ? "#202020" : "#f3f3f3");
    // 提供模拟系统主题使用的文字颜色。
    const QColor foreground(dark ? "#ffffff" : "#222222");
    for (auto role : {QPalette::Window, QPalette::Base, QPalette::Button})
        palette.setColor(QPalette::All, role, background);
    for (auto role :
         {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::PlaceholderText})
        palette.setColor(QPalette::All, role, foreground);
    return palette;
}

// 计算 foreground 和 background 的文字对比度。
double contrast(const QColor &foreground, const QColor &background)
{
    // 把 color 转为计算文字对比度所需的相对亮度。
    const auto luminance = [](const QColor &color)
    {
        // 将 value 从 sRGB 通道值换算为线性亮度值。
        const auto linear = [](double value)
        { return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
               0.0722 * linear(color.blueF());
    };
    // 保存前景亮度，b 保存背景亮度以计算对比度。
    const double a = luminance(foreground), b = luminance(background);
    return (qMax(a, b) + 0.05) / (qMin(a, b) + 0.05);
}

// 按 widget 控件类型返回需要检查的文字及背景配色角色。
QList<QPair<QPalette::ColorRole, QPalette::ColorRole>> textRoles(QWidget *widget)
{
    if (qobject_cast<QLineEdit *>(widget))
        return {{QPalette::Text, QPalette::Base},
                {QPalette::PlaceholderText, QPalette::Base},
                {QPalette::HighlightedText, QPalette::Highlight}};
    if (qobject_cast<QPlainTextEdit *>(widget))
        return {{QPalette::Text, QPalette::Base}, {QPalette::HighlightedText, QPalette::Highlight}};
    if (qobject_cast<QAbstractItemView *>(widget))
        return {{QPalette::Text, QPalette::Base},
                {QPalette::Text, QPalette::AlternateBase},
                {QPalette::HighlightedText, QPalette::Highlight}};
    if (qobject_cast<QPushButton *>(widget) || qobject_cast<QComboBox *>(widget))
        return {{QPalette::ButtonText, QPalette::Button}};
    return {{QPalette::WindowText, QPalette::Window}};
}

// 从主窗入口打开并定位指定的独立工具窗口。
QDialog *openWindow(MainWindow &window, const char *actionName, const char *dialogName)
{
    // 使用实际入口触发子窗口显示。
    auto *action = window.findChild<QAction *>(actionName);
    if (!action)
        return nullptr;
    action->trigger();
    return window.findChild<QDialog *>(dialogName);
}

// 按需保存指定窗口的截图，未配置证据目录时直接通过。
bool saveWindowEvidence(QWidget *window, const QString &name)
{
    // 保存本次截图使用的证据目录。
    const auto directory = qEnvironmentVariable("STATION_UI_EVIDENCE_DIR");
    return directory.isEmpty() || (window && QDir().mkpath(directory) &&
                                   window->grab().save(QDir(directory).filePath(name)));
}
} // namespace

class WindowTests final : public QObject
{
    Q_OBJECT
  private slots:
    // 准备界面验证所需的样式、对话框或离屏字体环境。
    void initTestCase()
    {
        ToolStyle::configureApplication(*qApp);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        // The Windows offscreen plugin does not discover system fonts automatically.
        if (QGuiApplication::platformName() == "offscreen")
        {
            // 保存加载微软雅黑字体后返回的字体编号。
            const auto id = QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
            if (id >= 0)
                QApplication::setFont(
                    QFont(QFontDatabase::applicationFontFamilies(id).first(), 10));
        }
    }
    // 验证维护入口的认证门禁、密码隐藏和时限保存。
    void maintenanceRequiresLoginAndKeepsCredentialsOutOfViews()
    {
        // 隔离本次维护界面验证的数据与凭据。
        QTemporaryDir directory;
        // 创建隔离数据的维护界面验证窗口。
        MainWindow window(directory.path(), {{1, "127.0.0.1", 48592}});
        window.show();
        // 从实际菜单打开维护面板。
        auto *action = window.findChild<QAction *>("openMaintenanceAction");
        // 等待后台可用，历史窗口初始保持隐藏。
        auto *query = window.findChild<QPushButton *>("queryHistoryButton");
        QVERIFY(action && query);
        QTRY_VERIFY(query->isEnabled());
        action->trigger();
        // 获取认证与维护操作控件。
        auto *dialog = window.findChild<MaintenanceDialog *>();
        QVERIFY(dialog);
        // 输入本次设置的管理员账号。
        auto *user = dialog->findChild<QLineEdit *>("adminUserInput");
        // 输入管理员密码并验证隐藏显示。
        auto *password = dialog->findChild<QLineEdit *>("adminPasswordInput");
        // 确认首次设置时的管理员密码。
        auto *confirm = dialog->findChild<QLineEdit *>("adminConfirmInput");
        // 触发首次管理员设置。
        auto *setup = dialog->findChild<QPushButton *>("adminSetupButton");
        // 检查备份操作的认证门禁。
        auto *backup = dialog->findChild<QPushButton *>("maintenanceBackupButton");
        // 保存测试期限设置。
        auto *save = dialog->findChild<QPushButton *>("saveTimeoutsButton");
        // 设置整轮测试的秒数上限。
        auto *run = dialog->findChild<QSpinBox *>("runTimeoutSeconds");
        // 设置每个步骤的秒数上限。
        auto *step = dialog->findChild<QSpinBox *>("stepTimeoutSeconds");
        // 退出会话并检查敏感操作重新禁用。
        auto *logout = dialog->findChild<QPushButton *>("adminLogoutButton");
        QVERIFY(user && password && confirm && setup && backup && save && run && step && logout);
        QCOMPARE(password->echoMode(), QLineEdit::Password);
        QCOMPARE(confirm->echoMode(), QLineEdit::Password);
        QVERIFY(!backup->isEnabled());
        QVERIFY(!save->isEnabled());
        user->setText("engineer");
        password->setText("WindowAdmin#2026");
        confirm->setText("WindowAdmin#2026");
        QTest::mouseClick(setup, Qt::LeftButton);
        QTRY_VERIFY(window.controller()->adminAuthorized());
        QTRY_VERIFY(save->isEnabled());
        QVERIFY(password->text().isEmpty());
        QVERIFY(confirm->text().isEmpty());
        QTRY_VERIFY(dialog->findChild<QLabel *>("backupDirectoryLabel")
                        ->text()
                        .contains(directory.filePath("backups")));
        QVERIFY(!dialog->findChild<QWidget *>("maintenanceTabs"));
        QVERIFY(saveWindowEvidence(dialog, "maintenance-center.png"));
        for (const auto &entry : QList<QPair<const char *, const char *>>{
                 {"openDataMaintenanceButton", "maintenanceDataDialog"},
                 {"openTimeoutSettingsButton", "maintenanceTimeoutDialog"},
                 {"openExceptionMaintenanceButton", "maintenanceExceptionDialog"},
                 {"openMaintenanceAuditButton", "maintenanceAuditDialog"}})
        {
            // 使用维护中心实际入口打开独立功能窗口。
            auto *navigation = dialog->findChild<QPushButton *>(entry.first);
            // 定位该入口应显示的功能子窗口。
            auto *child = dialog->findChild<QDialog *>(entry.second);
            QVERIFY(navigation && child);
            QVERIFY(navigation->isEnabled());
            QVERIFY(!child->isVisible());
            QTest::mouseClick(navigation, Qt::LeftButton);
            QTRY_VERIFY(child->isVisible());
            QVERIFY(child->isWindow());
            QVERIFY(!child->isModal());
            QVERIFY(saveWindowEvidence(child, QString::fromLatin1(entry.second) + ".png"));
            child->close();
            QVERIFY(!child->isVisible());
            QVERIFY(window.controller()->adminAuthorized());
        }
        QTest::mouseClick(dialog->findChild<QPushButton *>("openTimeoutSettingsButton"),
                          Qt::LeftButton);
        run->setValue(180);
        step->setValue(45);
        QTest::mouseClick(save, Qt::LeftButton);
        QTRY_VERIFY(QFileInfo::exists(directory.filePath("maintenance/runtime.json")));
        QTest::mouseClick(logout, Qt::LeftButton);
        QTRY_VERIFY(!window.controller()->adminAuthorized());
        QTRY_VERIFY(!save->isEnabled());
        QVERIFY(!backup->isEnabled());
        password->setText("DiscardedOnClose#2026");
        confirm->setText("DiscardedOnClose#2026");
        dialog->close();
        QVERIFY(password->text().isEmpty());
        QVERIFY(confirm->text().isEmpty());
        for (auto *child : dialog->findChildren<QDialog *>())
            QVERIFY(!child->isVisible());
        QCOMPARE(openWindow(window, "openMaintenanceAction", "maintenanceDialog"), dialog);
        QVERIFY(password->text().isEmpty());
        QVERIFY(confirm->text().isEmpty());
    }

    // 验证维护刷新保留超时草稿，保存后重新跟随后台配置。
    void maintenanceRefreshPreservesTimeoutDraftUntilSaved()
    {
        // 隔离本次界面操作产生的配置及管理员凭据。
        QTemporaryDir directory;
        // 使用真实主窗口及后台，避免依赖网络工位和固定端口。
        MainWindow window(directory.path(), {});
        window.show();
        // 等待后台初始化后再进入维护业务。
        auto *query = window.findChild<QPushButton *>("queryHistoryButton");
        QVERIFY(query);
        QTRY_VERIFY(query->isEnabled());
        // 从真实入口打开维护中心。
        auto *dialog = openWindow(window, "openMaintenanceAction", "maintenanceDialog");
        QVERIFY(dialog);
        // 读取首次设置管理员所需的界面控件。
        auto *user = dialog->findChild<QLineEdit *>("adminUserInput");
        // 填写本次隔离会话的密码。
        auto *password = dialog->findChild<QLineEdit *>("adminPasswordInput");
        // 确认首次设置的密码。
        auto *confirmation = dialog->findChild<QLineEdit *>("adminConfirmInput");
        // 使用真实按钮完成管理员设置。
        auto *setup = dialog->findChild<QPushButton *>("adminSetupButton");
        QVERIFY(user && password && confirmation && setup);
        user->setText("timeout-editor");
        password->setText("TimeoutDraft#2026");
        confirmation->setText("TimeoutDraft#2026");
        // 用后台回报确认每次刷新确实完成，不依赖固定等待时间。
        QSignalSpy overview(window.controller(), &WorkbenchController::maintenanceReady);
        QTest::mouseClick(setup, Qt::LeftButton);
        QTRY_VERIFY(window.controller()->adminAuthorized());
        QTRY_VERIFY(!overview.isEmpty());
        // 从维护中心打开真实超时设置窗口。
        auto *navigation = dialog->findChild<QPushButton *>("openTimeoutSettingsButton");
        // 定位整轮时限输入控件。
        auto *run = dialog->findChild<QSpinBox *>("runTimeoutSeconds");
        // 定位单步时限输入控件。
        auto *step = dialog->findChild<QSpinBox *>("stepTimeoutSeconds");
        // 定位实际保存入口。
        auto *save = dialog->findChild<QPushButton *>("saveTimeoutsButton");
        QVERIFY(navigation && run && step && save);
        QTest::mouseClick(navigation, Qt::LeftButton);
        QTRY_VERIFY(run->isVisible());
        QCOMPARE(run->value(), 120);
        QCOMPARE(step->value(), 30);
        run->setValue(180);
        step->setValue(45);
        overview.clear();
        window.controller()->refreshMaintenance();
        QTRY_VERIFY(!overview.isEmpty());
        QCOMPARE(overview.last().at(0).toJsonObject().value("runTimeoutSeconds").toInt(), 120);
        QCOMPARE(overview.last().at(0).toJsonObject().value("stepTimeoutSeconds").toInt(), 30);
        QCOMPARE(run->value(), 180);
        QCOMPARE(step->value(), 45);

        // 配置路径被占用时保存失败，后续真实维护刷新仍须保留草稿。
        const auto settingsPath = directory.filePath("maintenance/runtime.json");
        QVERIFY(QDir().mkpath(settingsPath));
        QSignalSpy notices(window.controller(), &WorkbenchController::maintenanceMessage);
        QTest::mouseClick(save, Qt::LeftButton);
        QVERIFY(!notices.isEmpty() && notices.last().at(1).toBool());
        overview.clear();
        window.controller()->refreshMaintenance();
        QTRY_VERIFY(!overview.isEmpty());
        QCOMPARE(run->value(), 180);
        QCOMPARE(step->value(), 45);
        QCOMPARE(overview.last().at(0).toJsonObject().value("runTimeoutSeconds").toInt(), 120);
        QVERIFY(QDir().rmdir(settingsPath));

        overview.clear();
        QTest::mouseClick(save, Qt::LeftButton);
        QTRY_VERIFY(!overview.isEmpty() &&
                    overview.last().at(0).toJsonObject().value("runTimeoutSeconds").toInt() == 180);
        // 独立读取实际配置，确认保存的是操作员草稿而非旧快照。
        QString error;
        // 保存后重新读取磁盘上的超时规则。
        const auto saved = RuntimeConfiguration::loadLimits(directory.path(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(saved.runSeconds, 180);
        QCOMPARE(saved.stepSeconds, 45);

        // 已保存的窗口恢复跟随后台；后续配置变化应正常同步显示。
        window.controller()->setExecutionTimeouts(240, 60);
        QTRY_COMPARE(run->value(), 240);
        QTRY_COMPARE(step->value(), 60);
    }

    // 验证工具窗口独立复用，主窗口关闭时同步关闭各子窗口。
    void toolWindowsStaySeparateAndCloseWithMainWindow()
    {
        // 隔离本次窗口生命周期验证的数据。
        QTemporaryDir directory;
        // 创建只显示工位与当前测试的主窗口。
        MainWindow window(directory.path(), {});
        window.show();
        // 定位构造时已存在但尚未打开的工具窗口。
        auto *history = window.findChild<QDialog *>("historyDialog");
        // 定位持续接收后台日志的独立窗口。
        auto *logs = window.findChild<QDialog *>("logDialog");
        QVERIFY(history && logs);
        QVERIFY(!history->isVisible());
        QVERIFY(!logs->isVisible());
        QVERIFY(history->isWindow() && logs->isWindow());
        QVERIFY(!window.centralWidget()->isAncestorOf(history));
        QVERIFY(!window.centralWidget()->isAncestorOf(logs));
        QVERIFY(!window.findChild<QWidget *>("detailTabs"));
        QVERIFY(!window.findChild<QLabel *>("hint"));
        QCOMPARE(openWindow(window, "openHistoryAction", "historyDialog"), history);
        QCOMPARE(openWindow(window, "openLogAction", "logDialog"), logs);
        // 定位管理员入口打开的维护中心。
        auto *maintenance = openWindow(window, "openMaintenanceAction", "maintenanceDialog");
        // 检查工位配置窗口也随主窗口关闭。
        auto *connections =
            openWindow(window, "openStationConfigurationAction", "stationConfigurationDialog");
        QVERIFY(maintenance);
        QVERIFY(connections);
        // 配方编辑窗口与其他业务窗口独立，并由主窗口统一关闭。
        auto *editor = window.findChild<RecipeEditorDialog *>();
        QVERIFY(editor && !editor->isVisible());
        QTest::mouseClick(window.findChild<QPushButton *>("openRecipeEditorButton"), Qt::LeftButton);
        QVERIFY(editor->isVisible());
        QVERIFY(history->isVisible() && logs->isVisible() && maintenance->isVisible());
        history->close();
        logs->close();
        QVERIFY(window.isVisible());
        QCOMPARE(openWindow(window, "openHistoryAction", "historyDialog"), history);
        QCOMPARE(openWindow(window, "openLogAction", "logDialog"), logs);
        QVERIFY(history->isVisible() && logs->isVisible());
        window.close();
        QTRY_VERIFY(!window.isVisible());
        QVERIFY(!history->isVisible());
        QVERIFY(!logs->isVisible());
        QVERIFY(!maintenance->isVisible());
        QVERIFY(!connections->isVisible());
        QVERIFY(!editor->isVisible());
    }

    // 验证实际编辑入口发布后刷新主窗口，并自动选中新配方供后续测试使用。
    void recipeEditorPublishesAndSelectsNewVersion()
    {
        // 隔离本次编辑和真实数据库发布的记录。
        QTemporaryDir directory;
        // 使用正常主窗口和后台连接验证完整操作路径。
        MainWindow window(directory.path(), {});
        window.show();
        QTRY_VERIFY(window.findChild<QPushButton *>("queryHistoryButton")->isEnabled());
        QTRY_VERIFY(window.findChild<QComboBox *>("recipeCombo")->count() > 0);
        QTest::mouseClick(window.findChild<QPushButton *>("openRecipeEditorButton"), Qt::LeftButton);
        // 定位实际显示的编辑子窗口。
        auto *editor = window.findChild<RecipeEditorDialog *>();
        QVERIFY(editor && editor->isVisible());
        editor->findChild<QLineEdit *>("recipeNameInput")->setText(QStringLiteral("主窗口发布配方"));
        editor->findChild<QLineEdit *>("recipeVersionInput")->setText("window-created-v1");
        QTest::mouseClick(editor->findChild<QPushButton *>("publishRecipeButton"), Qt::LeftButton);
        // 主窗口应在持久化成功并收到新列表后选中目标版本。
        auto *recipes = window.findChild<QComboBox *>("recipeCombo");
        QTRY_COMPARE(recipes->currentData().toString(), QString("window-created-v1"));
        QVERIFY(recipes->currentText().contains(QStringLiteral("主窗口发布配方")));
        QVERIFY(saveWindowEvidence(editor, "recipe-editor-published.png"));
        editor->close();
        QTest::mouseClick(window.findChild<QPushButton *>("openRecipeEditorButton"), Qt::LeftButton);
        QCOMPARE(window.findChild<RecipeEditorDialog *>(), editor);
        QCOMPARE(editor->findChild<QLineEdit *>("recipeVersionInput")->text(), QString("window-created-v1"));
    }

    // 验证关闭主窗口前可以取消放弃未发布草稿。
    void closingMainWindowProtectsUnpublishedRecipeDraft()
    {
        // 隔离尚未发布的编辑内容和后台数据。
        QTemporaryDir directory;
        // 从正式入口打开草稿窗口。
        MainWindow window(directory.path(), {});
        window.show();
        QTest::mouseClick(window.findChild<QPushButton *>("openRecipeEditorButton"), Qt::LeftButton);
        // 填写部分内容也必须受到退出保护。
        auto *editor = window.findChild<RecipeEditorDialog *>();
        editor->findChild<QLineEdit *>("recipeNameInput")->setText(QStringLiteral("未发布配方"));
        QTimer::singleShot(0, [] {
            for (auto *widget : QApplication::topLevelWidgets())
                if (auto *message = qobject_cast<QMessageBox *>(widget))
                    message->button(QMessageBox::No)->click();
        });
        QVERIFY(!window.close());
        QVERIFY(window.isVisible());
        QCOMPARE(editor->findChild<QLineEdit *>("recipeNameInput")->text(), QStringLiteral("未发布配方"));
        QTimer::singleShot(0, [] {
            for (auto *widget : QApplication::topLevelWidgets())
                if (auto *message = qobject_cast<QMessageBox *>(widget))
                    message->button(QMessageBox::Yes)->click();
        });
        QVERIFY(window.close());
        QVERIFY(!editor->isVisible());
    }

    // 恢复切换须先确认草稿；取消后原后台和重试入口继续可用。
    void restoredDatabaseActivationProtectsDraftBeforeChangingData()
    {
        QTemporaryDir directory;
        const auto original = directory.filePath("original");
        MainWindow window(original, {});
        auto *controller = window.controller();
        QSignalSpy backups(controller, &WorkbenchController::backupFinished),
            restores(controller, &WorkbenchController::restoreFinished),
            restarts(controller, &WorkbenchController::restartRequested);
        window.show();
        auto *query = window.findChild<QPushButton *>("queryHistoryButton");
        QTRY_VERIFY(query->isEnabled());
        // 等自动备份完成，避免测试操作与后台任务争用。
        QTRY_VERIFY_WITH_TIMEOUT(!backups.isEmpty(), 15000);
        QVERIFY(backups.last().at(1).toBool());
        QString error;
        QVERIFY2(controller->configureAdministrator("restart-editor", "TemporaryRestart#2026",
                                                    "TemporaryRestart#2026", &error), qPrintable(error));
        const auto backupPath = directory.filePath("restart-source.sqlite");
        backups.clear();
        controller->backupDatabase(backupPath);
        QTRY_VERIFY_WITH_TIMEOUT(!backups.isEmpty(), 15000);
        QVERIFY2(backups.last().at(1).toBool(), qPrintable(backups.last().at(2).toString()));

        // 通过正式维护窗口接收恢复目录，并使用实际“切换并重启”按钮。
        auto *maintenance = openWindow(window, "openMaintenanceAction", "maintenanceDialog");
        QVERIFY(maintenance);
        QTest::mouseClick(maintenance->findChild<QPushButton *>("openDataMaintenanceButton"), Qt::LeftButton);
        auto *activate = maintenance->findChild<QPushButton *>("maintenanceActivateButton");
        const auto restored = directory.filePath("restored");
        controller->restoreDatabase(backupPath, restored);
        QTRY_VERIFY_WITH_TIMEOUT(!restores.isEmpty(), 15000);
        QVERIFY2(restores.last().at(1).toBool(), qPrintable(restores.last().at(2).toString()));
        QTRY_VERIFY(activate->isEnabled());

        QTest::mouseClick(window.findChild<QPushButton *>("openRecipeEditorButton"), Qt::LeftButton);
        auto *editor = window.findChild<RecipeEditorDialog *>();
        auto *name = editor->findChild<QLineEdit *>("recipeNameInput");
        name->setText(QStringLiteral("保留这份未发布草稿"));
        bool discardDraft = false;
        int draftPrompts = 0;
        QTimer answers;
        connect(&answers, &QTimer::timeout, &window, [&]
                {
                    for (auto *widget : QApplication::topLevelWidgets())
                    {
                        auto *message = qobject_cast<QMessageBox *>(widget);
                        if (!message || !message->isVisible())
                            continue;
                        if (message->windowTitle() == QStringLiteral("切换数据库"))
                            message->button(QMessageBox::Yes)->click();
                        else if (message->windowTitle() == QStringLiteral("退出工作台"))
                        {
                            ++draftPrompts;
                            message->button(discardDraft ? QMessageBox::Yes : QMessageBox::No)->click();
                        }
                    }
                });
        answers.start(5);
        QTest::mouseClick(activate, Qt::LeftButton);
        QTRY_COMPARE(draftPrompts, 1);
        QTRY_VERIFY(activate->isEnabled());
        QCOMPARE(restarts.size(), 0);
        QVERIFY(!QFileInfo::exists(QDir(original).filePath("maintenance/active-data-dir.json")));
        QVERIFY(!QFileInfo::exists(QDir(restored).filePath("maintenance/restored-from.json")));
        QCOMPARE(name->text(), QStringLiteral("保留这份未发布草稿"));
        QVERIFY(query->isEnabled());
        // 取消后不仅窗口还在，真实数据库请求也应继续完成。
        QSignalSpy recipes(controller, &WorkbenchController::recipesReady),
            history(controller, &WorkbenchController::historyReady);
        controller->requestRecipes();
        controller->refreshHistory();
        QTRY_VERIFY(!recipes.isEmpty() && !history.isEmpty());

        discardDraft = true;
        QTest::mouseClick(activate, Qt::LeftButton);
        QTRY_COMPARE(restarts.size(), 1);
        QCOMPARE(draftPrompts, 2);
        QCOMPARE(QFileInfo(RuntimeConfiguration::resolveDataDirectory(original, &error)).canonicalFilePath(),
                 QFileInfo(restored).canonicalFilePath());
        QVERIFY(window.close());
        // 成功激活已确认过草稿，最终关闭不能再次询问或取消。
        QCOMPARE(draftPrompts, 2);
        QVERIFY(!editor->isVisible());
        answers.stop();
    }

    // 恢复补入的离线工位应完整显示，且不能作为普通新测试入口。
    void recoveredOfflineStationExpandsBoardWithoutEnablingStart()
    {
        QTemporaryDir directory;
        MainWindow window(directory.path(), {{1, "127.0.0.1", 49531}});
        window.show();
        auto *table = window.findChild<QTableView *>("stationView");
        QVERIFY(table);
        const auto originalHeight = table->height();
        window.controller()->stationUpdated({{"stationId", 3}, {"runId", "unconfigured-recovery"},
                                             {"sn", "RECOVERY-SN"}, {"online", false},
                                             {"execution", QStringLiteral("恢复工位未配置")},
                                             {"verdict", "UNKNOWN"}, {"canStart", false}});
        QCOMPARE(table->model()->rowCount(), 2);
        QVERIFY(table->height() > originalHeight);
        table->selectRow(1);
        QVERIFY(!window.findChild<QPushButton *>("startButton")->isEnabled());
    }

    // 验证配置窗口整体校验、保存、本机重读及关闭复用。
    void stationConfigurationWindowValidatesAndPersists()
    {
        // 隔离配置文件和当前工作台的业务数据。
        QTemporaryDir directory;
        // 创建两个初始本机工位，保存配置不会立即连接新地址。
        MainWindow window(directory.path(), {{1, "127.0.0.1", 49531}, {2, "127.0.0.1", 49532}});
        window.show();
        // 通过顶栏入口打开新窗口。
        auto *dialog =
            openWindow(window, "openStationConfigurationAction", "stationConfigurationDialog");
        QVERIFY(dialog && dialog->isWindow() && !dialog->isModal());
        // 编辑第一个工位的地址。
        auto *firstHost = dialog->findChild<QLineEdit *>("stationHost1");
        // 编辑第二个工位的地址。
        auto *secondHost = dialog->findChild<QLineEdit *>("stationHost2");
        // 编辑第一个工位的端口。
        auto *firstPort = dialog->findChild<QSpinBox *>("stationPort1");
        // 编辑第二个工位的端口。
        auto *secondPort = dialog->findChild<QSpinBox *>("stationPort2");
        // 提交整组连接配置。
        auto *save = dialog->findChild<QPushButton *>("saveStationConfigurationButton");
        // 显示校验失败和保存后的实际提示。
        auto *status = dialog->findChild<QLabel *>("stationConfigurationStatus");
        QVERIFY(firstHost && secondHost && firstPort && secondPort && save && status);
        QCOMPARE(firstHost->text(), QString("127.0.0.1"));
        QCOMPARE(secondPort->value(), 49532);
        firstHost->clear();
        QTest::mouseClick(save, Qt::LeftButton);
        QVERIFY(!QFileInfo::exists(directory.filePath("maintenance/station-connections.json")));
        QVERIFY(status->isVisible() && status->text().contains(QStringLiteral("无效")));
        firstHost->setText("192.0.2.11");
        secondHost->setText("192.0.2.11");
        secondPort->setValue(firstPort->value());
        QTest::mouseClick(save, Qt::LeftButton);
        QVERIFY(status->text().contains(QStringLiteral("重复")));
        QVERIFY(!QFileInfo::exists(directory.filePath("maintenance/station-connections.json")));
        secondHost->setText("2001:db8::2");
        firstPort->setValue(65535);
        QTest::mouseClick(save, Qt::LeftButton);
        // 重新从磁盘读取，证明成功提示对应完整持久化配置。
        QString error;
        // 检查每行不同的IP和端口没有被合并或截断。
        const auto loaded =
            RuntimeConfiguration::loadStationEndpoints(directory.path(), {}, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(loaded.size(), 2);
        QCOMPARE(loaded[0].host, QString("192.0.2.11"));
        QCOMPARE(loaded[0].port, quint16(65535));
        QCOMPARE(loaded[1].host, QString("2001:db8::2"));
        QVERIFY(status->text().contains(QStringLiteral("重新启动")));
        QVERIFY(saveWindowEvidence(dialog, "station-configuration.png"));
        dialog->close();
        QCOMPARE(openWindow(window, "openStationConfigurationAction", "stationConfigurationDialog"),
                 dialog);
        QCOMPARE(firstHost->text(), QString("192.0.2.11"));
    }

    // 验证损坏配置在连接前被隔离，用户可以直接在窗口中修复。
    void damagedStationConfigurationOpensRepairWindow()
    {
        // 隔离损坏设置及修复后的文件。
        QTemporaryDir directory;
        QVERIFY(QDir().mkpath(directory.filePath("maintenance")));
        // 写入无法解析的本地连接配置。
        QFile file(directory.filePath("maintenance/station-connections.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("broken");
        file.close();
        // 正常初始端口也不能在坏配置下被自动接入。
        MainWindow window(directory.path(), {{1, "127.0.0.1", 49531}});
        window.show();
        // 修复窗口应在启动后自动出现。
        auto *dialog = window.findChild<StationConfigurationDialog *>();
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->isVisible());
        QCOMPARE(window.findChild<QTableView *>("stationView")->model()->rowCount(), 0);
        QVERIFY(!dialog->findChild<QLabel *>("stationConfigurationStatus")->text().isEmpty());
        QTest::mouseClick(dialog->findChild<QPushButton *>("saveStationConfigurationButton"),
                          Qt::LeftButton);
        // 保存有效值后允许下次启动重新接入。
        QString error;
        QCOMPARE(RuntimeConfiguration::loadStationEndpoints(directory.path(), {}, &error).size(),
                 1);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }

    // 提供浅转深和深转浅两种系统配色切换场景。
    void interfaceRemainsReadableAcrossSystemThemes_data()
    {
        QTest::addColumn<bool>("initialDark");
        QTest::newRow("light-to-dark") << false;
        QTest::newRow("dark-to-light") << true;
    }
    // 验证主题双向切换后文字、输入框和禁用控件仍清晰。
    void interfaceRemainsReadableAcrossSystemThemes()
    {
        // 指定本组测试开始时是否采用深色系统配色。
        QFETCH(bool, initialDark);
        // 在验证结束时自动恢复原应用调色板。
        RestoreApplicationPalette restore;
        QApplication::setPalette(systemPalette(initialDark));
        // 隔离本次验证的数据库、日志和工位状态。
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        // 提供本次验证操作和观察的图形窗口。
        MainWindow window(directory.path(), {{1, "127.0.0.1", 48591}});
        window.show();
        // 打开历史追溯窗口，验证独立窗口的实际控件配色。
        auto *historyDialog = openWindow(window, "openHistoryAction", "historyDialog");
        // 打开运行日志窗口，验证日志与主窗分别显示。
        auto *logDialog = openWindow(window, "openLogAction", "logDialog");
        // 打开工位配置，检查其地址输入和端口编辑的主题可读性。
        auto *configurationDialog =
            openWindow(window, "openStationConfigurationAction", "stationConfigurationDialog");
        QVERIFY(historyDialog && logDialog && configurationDialog);
        QTest::mouseClick(window.findChild<QPushButton *>("openRecipeEditorButton"), Qt::LeftButton);
        // 检查编辑窗口及其文本、表格和发布操作的实际配色。
        auto *recipeEditor = window.findChild<RecipeEditorDialog *>();
        QVERIFY(recipeEditor && recipeEditor->isVisible());
        // 输入或筛选本次验证使用的产品序列号。
        auto *sn = window.findChild<QLineEdit *>("snInput");
        // 输入历史记录的完整 SN 筛选条件。
        auto *filter = window.findChild<QLineEdit *>("historyFilter");
        // 观察工作台测试配方选择框的主题显示。
        auto *recipe = window.findChild<QComboBox *>("recipeCombo");
        // 操作当前窗口的测试或工位启动按钮。
        auto *start = window.findChild<QPushButton *>("startButton");
        // 操作历史记录查询并观察后台就绪状态。
        auto *query = window.findChild<QPushButton *>("queryHistoryButton");
        // 设置历史查询包含的本地起始日期。
        auto *from = window.findChild<QDateEdit *>("historyFromDate");
        // 设置历史查询包含的本地结束日期。
        auto *through = window.findChild<QDateEdit *>("historyToDate");
        // 选择历史查询需要匹配的工位。
        auto *stationFilter = window.findChild<QComboBox *>("historyStationFilter");
        // 选择历史查询需要匹配的质量判定。
        auto *verdictFilter = window.findChild<QComboBox *>("historyVerdictFilter");
        // 操作所选工位的只读状态核对按钮。
        auto *reconcile = window.findChild<QPushButton *>("reconcileButton");
        // 选择并观察工位状态表。
        auto *stations = window.findChild<QTableView *>("stationView");
        // 观察工作台当前测试步骤表的主题显示。
        auto *steps = window.findChild<QTableView *>("stepView");
        // 观察历史结果表的行数、产品序列号和主题显示。
        auto *history = window.findChild<QTableView *>("historyView");
        // 观察独立日志列表在主题变化后的显示。
        auto *logs = window.findChild<QListView *>("logView");
        QVERIFY(sn && filter && recipe && start && query && from && through && stationFilter &&
                verdictFilter && reconcile && stations && steps && history && logs);
        QTRY_VERIFY(query->isEnabled());
        for (int phase = 0; phase < 2; ++phase)
        {
            if (phase)
                QApplication::setPalette(systemPalette(!initialDark));
            QCoreApplication::processEvents();
            QVERIFY(saveWindowEvidence(
                &window, QString("workbench-%1-%2.png").arg(QTest::currentDataTag()).arg(phase)));
            QVERIFY(saveWindowEvidence(
                historyDialog,
                QString("history-%1-%2.png").arg(QTest::currentDataTag()).arg(phase)));
            QVERIFY(saveWindowEvidence(
                logDialog, QString("logs-%1-%2.png").arg(QTest::currentDataTag()).arg(phase)));
            QVERIFY(saveWindowEvidence(
                configurationDialog,
                QString("connections-%1-%2.png").arg(QTest::currentDataTag()).arg(phase)));
            QVERIFY(saveWindowEvidence(
                recipeEditor, QString("recipe-editor-%1-%2.png").arg(QTest::currentDataTag()).arg(phase)));
            for (auto *widget :
                 QList<QWidget *>{&window,
                                  sn,
                                  filter,
                                  recipe,
                                  start,
                                  query,
                                  from,
                                  through,
                                  stationFilter,
                                  verdictFilter,
                                  reconcile,
                                  stations,
                                  steps,
                                  history,
                                  historyDialog,
                                  logDialog,
                                  logs,
                                  configurationDialog,
                                  configurationDialog->findChild<QLineEdit *>("stationHost1"),
                                  configurationDialog->findChild<QSpinBox *>("stationPort1"),
                                  recipeEditor, recipeEditor->findChild<QLineEdit *>("recipeNameInput"),
                                  recipeEditor->findChild<QLineEdit *>("recipeVersionInput"),
                                  recipeEditor->findChild<QPushButton *>("publishRecipeButton")})
            {
                // 保存待设置或检查的应用及控件调色板。
                const auto palette = widget->palette();
                for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
                {
                    // 指定当前控件状态要求达到的最小文字对比度。
                    const double minimum = group == QPalette::Disabled ? 3.0 : 4.5;
                    for (const auto pair : textRoles(widget))
                    {
                        // 组装控件、配色角色和切换阶段信息，便于定位对比度失败。
                        const auto detail = QString("%1 / group %2 / role %3 / phase %4")
                                                .arg(widget->metaObject()->className())
                                                .arg(group)
                                                .arg(pair.first)
                                                .arg(phase)
                                                .toUtf8();
                        QVERIFY2(contrast(palette.color(group, pair.first),
                                          palette.color(group, pair.second)) >= minimum,
                                 detail.constData());
                    }
                }
            }
        }
        window.close();
    }
    // 验证组合筛选重置分页，且日期限制默认关闭。
    void historyFiltersResetPaginationAndKeepDatesOptional()
    {
        // 隔离本次验证的数据库、日志和工位状态。
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        // 指定工作台验证使用的独立数据目录。
        const auto clientDirectory = directory.filePath("client");
        {
            // 准备本次窗口查询和导出所需的数据库记录。
            Repository repository;
            repository.initialize(clientDirectory + "/data/workbench.db");
            // 记录测试预约结果，saved 记录终态归档结果。
            QSignalSpy reserved(&repository, &Repository::runReserved),
                saved(&repository, &Repository::resultSaved);
            // 准备填充窗口测试数据库的默认配方。
            const auto recipe = Domain::defaultRecipe();
            for (int i = 0; i < 103; ++i)
            {
                // 保存本次验证使用的测试身份和配方请求。
                QJsonObject run{{"runId", QString("run-%1").arg(i)},
                                {"stationId", 2},
                                {"sn", QString("SN-%1").arg(i)},
                                {"recipeVersion", recipe["version"]},
                                {"recipe", recipe}};
                repository.reserveRun(run);
                QVERIFY(reserved.last()[1].toBool());
                // 收集本次构造终态的实测步骤。
                QJsonArray steps;
                for (const auto &value : recipe["steps"].toArray())
                {
                    // 读取当前步骤的限值和标称值以构造测量结果。
                    const auto rule = value.toObject();
                    steps.append(QJsonObject{{"stepId", rule["id"]}, {"value", rule["nominal"]}});
                }
                // 构造用于写入测试数据库的终态结果。
                auto result = run;
                result["outcome"] = "completed";
                result["steps"] = steps;
                repository.saveResult(result);
                QVERIFY(saved.last()[1].toBool());
            }
        }
        // 提供本次验证操作和观察的图形窗口。
        MainWindow window(clientDirectory, {});
        window.show();
        QVERIFY(openWindow(window, "openHistoryAction", "historyDialog"));
        // 操作历史记录查询并观察后台就绪状态。
        auto *query = window.findChild<QPushButton *>("queryHistoryButton");
        // 操作历史记录的更早一页按钮。
        auto *older = window.findChild<QPushButton *>("olderHistoryButton");
        // 观察历史结果表的行数、产品序列号和主题显示。
        auto *history = window.findChild<QTableView *>("historyView");
        // 输入或筛选本次验证使用的产品序列号。
        auto *sn = window.findChild<QLineEdit *>("historyFilter");
        // 选择历史记录筛选使用的工位条件。
        auto *station = window.findChild<QComboBox *>("historyStationFilter");
        // 选择历史记录筛选使用的质量判定。
        auto *verdict = window.findChild<QComboBox *>("historyVerdictFilter");
        // 控制是否启用历史起始日期限制。
        auto *fromEnabled = window.findChild<QCheckBox *>("historyFromEnabled");
        // 控制是否启用历史结束日期限制。
        auto *toEnabled = window.findChild<QCheckBox *>("historyToEnabled");
        // 设置历史查询包含的本地起始日期。
        auto *from = window.findChild<QDateEdit *>("historyFromDate");
        // 设置历史查询包含的本地结束日期。
        auto *through = window.findChild<QDateEdit *>("historyToDate");
        QVERIFY(query && older && history && sn && station && verdict && fromEnabled && toEnabled &&
                from && through);
        QVERIFY(!fromEnabled->isChecked() && !toEnabled->isChecked());
        QVERIFY(!from->isEnabled() && !through->isEnabled());
        QTRY_COMPARE(history->model()->rowCount(), 100);
        QTRY_VERIFY(older->isEnabled());
        QTest::mouseClick(older, Qt::LeftButton);
        QTRY_COMPARE(history->model()->rowCount(), 3);
        QTRY_VERIFY(query->isEnabled());
        station->setCurrentIndex(station->findData(2));
        QVERIFY(!older->isEnabled());
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_COMPARE(history->model()->rowCount(), 100);
        QTRY_VERIFY(older->isEnabled());
        sn->setText("SN-7");
        QVERIFY(!older->isEnabled());
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_COMPARE(history->model()->rowCount(), 1);
        QCOMPARE(history->model()->index(0, 2).data().toString(), "SN-7");
        verdict->setCurrentIndex(verdict->findData("FAIL"));
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_COMPARE(history->model()->rowCount(), 0);
        QTRY_VERIFY(query->isEnabled());
        verdict->setCurrentIndex(verdict->findData("PASS"));
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_COMPARE(history->model()->rowCount(), 1);
        QTRY_VERIFY(query->isEnabled());

        from->setDate(QDate::currentDate().addDays(1));
        fromEnabled->setChecked(true);
        QVERIFY(from->isEnabled());
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_COMPARE(history->model()->rowCount(), 0);
        QTRY_VERIFY(query->isEnabled());
        fromEnabled->setChecked(false);
        through->setDate(QDate::currentDate().addDays(-1));
        toEnabled->setChecked(true);
        QVERIFY(through->isEnabled());
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(history->model()->rowCount(), 0);
        toEnabled->setChecked(false);
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_COMPARE(history->model()->rowCount(), 1);
        QTRY_VERIFY(query->isEnabled());
        // 记录历史查询应答，确认非法日期区间不会发出查询。
        QSignalSpy ready(window.controller(), &WorkbenchController::historyReady);
        fromEnabled->setChecked(true);
        toEnabled->setChecked(true);
        QTest::mouseClick(query, Qt::LeftButton);
        QCOMPARE(ready.size(), 0);
        QVERIFY(query->isEnabled());
        window.close();
    }
    // 验证旧查询应答和无关警告不会干扰当前查询与游标。
    void obsoleteHistoryRepliesAndWarningsDoNotChangeCurrentQuery()
    {
        // 隔离本次验证的数据库、日志和工位状态。
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        // 提供本次验证操作和观察的图形窗口。
        MainWindow window(directory.path(), {});
        // 操作历史记录查询并观察后台就绪状态。
        auto *query = window.findChild<QPushButton *>("queryHistoryButton");
        // 选择历史记录筛选使用的工位条件。
        auto *station = window.findChild<QComboBox *>("historyStationFilter");
        // 操作历史记录的更早一页按钮。
        auto *older = window.findChild<QPushButton *>("olderHistoryButton");
        QVERIFY(query && station && older);
        // history 记录当前查询的成功应答，failed 收集失败通知。
        QSignalSpy history(window.controller(), &WorkbenchController::historyReady),
            failed(window.controller(), &WorkbenchController::historyFailed);
        window.show();
        QVERIFY(openWindow(window, "openHistoryAction", "historyDialog"));
        QTRY_COMPARE(history.size(), 1);
        history.clear();
        // 构造工位编号非法的历史筛选条件。
        HistoryFilter invalid;
        invalid.stationId = 5;
        window.controller()->refreshFilteredHistory({});
        window.controller()->refreshFilteredHistory(invalid);
        // 保存需要最终生效的历史查询条件。
        HistoryFilter current;
        current.stationId = 2;
        window.controller()->refreshFilteredHistory(current);
        QTRY_COMPARE(history.size(), 1);
        QCOMPARE(failed.size(), 0);

        // A late response for unchanged backend conditions must not revive a stale page cursor
        // after the user has edited the controls without submitting another query.
        window.controller()->historyReady({QJsonObject{{"id", 150}}}, true);
        QVERIFY(older->isEnabled());
        station->setCurrentIndex(station->findData(3));
        QVERIFY(!older->isEnabled());
        window.controller()->historyReady({QJsonObject{{"id", 149}}}, true);
        QVERIFY(!older->isEnabled());
        QTest::mouseClick(query, Qt::LeftButton);
        QVERIFY(!query->isEnabled());
        window.controller()->logMessage("unrelated network warning", true);
        QVERIFY(!query->isEnabled());
        QTRY_VERIFY(query->isEnabled());
        window.close();
    }
    // 验证重新核对按钮只服从当前所选工位的核对权限。
    void reconciliationButtonFollowsSelectedStationCapability()
    {
        // 隔离本次验证的数据库、日志和工位状态。
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        // 提供本次验证操作和观察的图形窗口。
        MainWindow window(directory.path(), {{1, "127.0.0.1", 48592}, {2, "127.0.0.1", 48593}});
        window.show();
        // 操作历史记录查询并观察后台就绪状态。
        auto *query = window.findChild<QPushButton *>("queryHistoryButton");
        // 操作所选工位的只读状态核对按钮。
        auto *reconcile = window.findChild<QPushButton *>("reconcileButton");
        // 操作当前窗口的测试或工位启动按钮。
        auto *start = window.findChild<QPushButton *>("startButton");
        // 选择并观察工位状态表。
        auto *stations = window.findChild<QTableView *>("stationView");
        QVERIFY(query && reconcile && start && stations);
        QVERIFY(!reconcile->isEnabled());
        QTRY_VERIFY(query->isEnabled());
        window.controller()->stationUpdated(
            {{"stationId", 1}, {"canReconcile", true}, {"canStart", false}, {"runId", "held-run"}});
        QVERIFY(reconcile->isEnabled());
        QVERIFY(!start->isEnabled());
        stations->selectRow(1);
        QVERIFY(!reconcile->isEnabled());
        stations->selectRow(0);
        QVERIFY(reconcile->isEnabled());
        QTest::mouseClick(reconcile, Qt::LeftButton);
        QVERIFY(!reconcile->isEnabled());
        QVERIFY(!start->isEnabled());
        window.controller()->stationUpdated(
            {{"stationId", 1}, {"canReconcile", false}, {"canStart", false}});
        QVERIFY(!reconcile->isEnabled());
        window.close();
    }
    // 验证组合条件导出全部匹配测试，独立于分页、选择及文件对话框期间的界面变化。
    void filteredCsvExportCombinesConditionsAndCanBeCancelled()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto clientDirectory = directory.filePath("client");
        const auto recipe = Domain::defaultRecipe();
        auto otherRecipe = recipe;
        otherRecipe["version"] = "other-v1";
        otherRecipe["name"] = QStringLiteral("另一配方");
        {
            Repository repository;
            repository.initialize(clientDirectory + "/data/workbench.db");
            QSignalSpy published(&repository, &Repository::recipePublishFinished),
                reserved(&repository, &Repository::runReserved),
                saved(&repository, &Repository::resultSaved);
            repository.publishRecipe(otherRecipe);
            QVERIFY(published.last()[1].toBool());
            for (int index = 0; index < 106; ++index)
            {
                const bool matching = index < 103;
                const auto selectedRecipe = index == 105 ? otherRecipe : recipe;
                const auto sn = matching ? QString("MATCH-%1").arg(index, 3, 10, QChar('0'))
                                         : QString("EXCLUDED-%1").arg(index);
                const QJsonObject run{{"runId", QString("csv-run-%1").arg(index)},
                                      {"stationId", index == 103 ? 1 : 2},
                                      {"sn", sn},
                                      {"recipeVersion", selectedRecipe["version"]},
                                      {"recipe", selectedRecipe}};
                repository.reserveRun(run);
                QVERIFY(reserved.last()[1].toBool());
                QJsonArray steps;
                for (const auto &value : selectedRecipe["steps"].toArray())
                {
                    const auto rule = value.toObject();
                    steps.append(QJsonObject{{"stepId", rule["id"]},
                                              {"value", index == 104 ? rule["nominal"].toDouble()
                                                                      : rule["max"].toDouble() + 1}});
                }
                auto result = run;
                result["outcome"] = "completed";
                result["steps"] = steps;
                repository.saveResult(result);
                QVERIFY(saved.last()[1].toBool());
            }
        }
        MainWindow window(clientDirectory, {});
        auto *button = window.findChild<QPushButton *>("exportReportButton");
        auto *query = window.findChild<QPushButton *>("queryHistoryButton");
        auto *older = window.findChild<QPushButton *>("olderHistoryButton");
        auto *history = window.findChild<QTableView *>("historyView");
        auto *station = window.findChild<QComboBox *>("historyStationFilter");
        auto *verdict = window.findChild<QComboBox *>("historyVerdictFilter");
        auto *recipeFilter = window.findChild<QComboBox *>("historyRecipeFilter");
        QVERIFY(button && query && older && history && station && verdict && recipeFilter);
        QVERIFY(!window.findChild<QPushButton *>("exportFailedSnsButton"));
        QCOMPARE(button->text(), QStringLiteral("按条件筛选并导出"));
        QVERIFY(!button->isEnabled());
        window.show();
        auto *historyDialog = openWindow(window, "openHistoryAction", "historyDialog");
        QVERIFY(historyDialog);
        QTRY_VERIFY(button->isEnabled() && query->isEnabled());
        QTRY_VERIFY(recipeFilter->findData("other-v1") >= 0);
        station->setCurrentIndex(station->findData(2));
        verdict->setCurrentIndex(verdict->findData("FAIL"));
        recipeFilter->setCurrentIndex(recipeFilter->findData(recipe["version"].toString()));
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(history->model()->rowCount(), 100);
        QTRY_VERIFY(older->isEnabled());
        QTest::mouseClick(older, Qt::LeftButton);
        QTRY_COMPARE(history->model()->rowCount(), 3);
        QTRY_VERIFY(query->isEnabled());
        QVERIFY(saveWindowEvidence(historyDialog, "history-csv-filters.png"));
        historyDialog->resize(860, 650);
        QCoreApplication::processEvents();
        QVERIFY(saveWindowEvidence(historyDialog, "history-csv-filters-860.png"));
        historyDialog->resize(1080, 740);

        QSignalSpy exported(window.controller(), &WorkbenchController::historyCsvExported);
        const auto output = directory.filePath("filtered-tests.csv");
        QTimer dialogTimeout;
        dialogTimeout.setSingleShot(true);
        connect(&dialogTimeout, &QTimer::timeout, &window,
                [&window]
                {
                    if (auto *dialog = window.findChild<QFileDialog *>())
                        dialog->reject();
                });
        bool selected = false, csvOnly = false, submissionBlocked = false;
        QTimer::singleShot(0, &window,
                           [&]
                           {
                               if (auto *dialog = window.findChild<QFileDialog *>())
                               {
                                   selected = true;
                                   csvOnly = dialog->defaultSuffix() == "csv" &&
                                             dialog->nameFilters().size() == 1 &&
                                             dialog->nameFilters().first().contains("*.csv") &&
                                             !dialog->nameFilters().first().contains("html");
                                   submissionBlocked = !button->isEnabled();
                                   // 模拟嵌套事件循环中的界面变化，导出仍须使用点击时的条件。
                                   station->setCurrentIndex(station->findData(1));
                                   verdict->setCurrentIndex(verdict->findData("PASS"));
                                   recipeFilter->setCurrentIndex(recipeFilter->findData("other-v1"));
                                   dialog->selectFile(directory.filePath("filtered-tests"));
                                   QMetaObject::invokeMethod(dialog, "accept");
                               }
                           });
        dialogTimeout.start(3000);
        QTest::mouseClick(button, Qt::LeftButton);
        dialogTimeout.stop();
        QVERIFY(selected && csvOnly && submissionBlocked);
        QTRY_COMPARE(exported.size(), 1);
        QVERIFY(exported.last()[1].toBool());
        QCOMPARE(exported.last()[0].toString(), output);
        QCOMPARE(exported.last()[2].toLongLong(), 103);
        QTRY_VERIFY(button->isEnabled());
        QCOMPARE(button->text(), QStringLiteral("按条件筛选并导出"));
        QFile file(output);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(bytes.startsWith(QByteArray("\xEF\xBB\xBF")));
        QVERIFY(bytes.contains("MATCH-000") && bytes.contains("MATCH-102"));
        QVERIFY(!bytes.contains("EXCLUDED-"));
        QVERIFY(bytes.contains("\r\n"));
        QVERIFY(window.findChild<QLabel *>("historyStatus")->text().contains("103"));

        bool cancelled = false;
        QTimer::singleShot(0, &window,
                           [&]
                           {
                               if (auto *dialog = window.findChild<QFileDialog *>())
                               {
                                   cancelled = true;
                                   dialog->reject();
                               }
                           });
        dialogTimeout.start(3000);
        QTest::mouseClick(button, Qt::LeftButton);
        dialogTimeout.stop();
        QVERIFY(cancelled);
        QCOMPARE(exported.size(), 1);
        QVERIFY(button->isEnabled());

        // 即使当前查询无行可选，仍允许导出空明细和零统计。
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(history->model()->rowCount(), 0);
        QVERIFY(button->isEnabled());
        bool emptySelected = false;
        const auto emptyOutput = directory.filePath("empty.csv");
        QTimer::singleShot(0, &window,
                           [&]
                           {
                               if (auto *dialog = window.findChild<QFileDialog *>())
                               {
                                   emptySelected = true;
                                   dialog->selectFile(emptyOutput);
                                   QMetaObject::invokeMethod(dialog, "accept");
                               }
                           });
        dialogTimeout.start(3000);
        QTest::mouseClick(button, Qt::LeftButton);
        dialogTimeout.stop();
        QVERIFY(emptySelected);
        QTRY_COMPARE(exported.size(), 2);
        QVERIFY(exported.last()[1].toBool());
        QCOMPARE(exported.last()[2].toLongLong(), 0);
        QVERIFY(QFileInfo::exists(emptyOutput));
        QVERIFY(button->isEnabled());

        // 手工输入其它扩展名也不能绕过 CSV 限制或覆盖对应文件。
        const auto invalidOutput = directory.filePath("not-a-csv.html");
        bool invalidSelected = false;
        QTimer::singleShot(0, &window,
                           [&]
                           {
                               if (auto *dialog = window.findChild<QFileDialog *>())
                               {
                                   invalidSelected = true;
                                   dialog->selectFile(invalidOutput);
                                   QMetaObject::invokeMethod(dialog, "accept");
                               }
                           });
        dialogTimeout.start(3000);
        QTest::mouseClick(button, Qt::LeftButton);
        dialogTimeout.stop();
        QVERIFY(invalidSelected);
        QCOMPARE(exported.size(), 2);
        QVERIFY(!QFileInfo::exists(invalidOutput));
        QVERIFY(!QFileInfo::exists(invalidOutput + ".csv"));
        QVERIFY(button->isEnabled());
        QVERIFY(window.findChild<QLabel *>("historyStatus")->text().contains("CSV"));
        window.close();
    }
};
QTEST_MAIN(WindowTests)
#include "test_window.moc"
