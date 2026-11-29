#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "historydialog.h"
#include "logdialog.h"
#include "maintenancedialog.h"
#include "stationconfigurationdialog.h"
#include "recipeeditordialog.h"
#include "runtimeconfiguration.h"
#include "workbenchcontroller.h"
#include "models.h"
#include "toolstyle.h"
#include <QAbstractItemView>
#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QStatusBar>
#include <QTableView>
#include <QTimer>

namespace
{
// 打开隐藏复用的业务窗口，不改变共享后台的运行状态。
void openWindow(QDialog *window)
{
    window->show();
    window->raise();
    window->activateWindow();
}
} // namespace

MainWindow::MainWindow(const QString &dataDirectory, const QList<StationEndpoint> &endpoints,
                       QWidget *parent)
    : QMainWindow(parent), m_controller(new WorkbenchController(this)),
      m_stations(new StationModel(this)), m_steps(new StepModel(this)),
      m_historyDialog(new HistoryDialog(m_controller, this)),
      m_logDialog(new LogDialog(m_controller, this)),
      m_recipeEditorDialog(new RecipeEditorDialog(m_controller, this))
{
    // 保存连接配置读取失败的原因，损坏时暂停接入并打开修复窗口。
    QString connectionError;
    // 已保存的连接优先于启动脚本提供的初始地址。
    const auto configuredEndpoints =
        RuntimeConfiguration::loadStationEndpoints(dataDirectory, endpoints, &connectionError);
    m_stationConfigurationDialog = new StationConfigurationDialog(
        dataDirectory, connectionError.isEmpty() ? configuredEndpoints : endpoints, this);
    buildUi();
    // 按当前屏幕限制初始尺寸，子窗口不再挤占测试区。
    if (auto *screen = QGuiApplication::primaryScreen())
    {
        setMinimumSize(qMin(minimumWidth(), screen->availableGeometry().width() - 40),
                       qMin(minimumHeight(), screen->availableGeometry().height() - 60));
        resize(qMin(width(), screen->availableGeometry().width() - 40),
               qMin(height(), screen->availableGeometry().height() - 60));
    }
    buildNavigation();
    for (const auto &ep : configuredEndpoints)
        m_stations->updateStation({{"stationId", ep.stationId},
                                   {"online", false},
                                   {"execution", QStringLiteral("初始化中")},
                                   {"verdict", "PENDING"},
                                   {"stored", false}});
    m_stationView->setFixedHeight(m_stationView->horizontalHeader()->sizeHint().height() +
                                  qBound(1, m_stations->rowCount(), 4) *
                                      m_stationView->verticalHeader()->defaultSectionSize() +
                                  4);
    if (m_stations->rowCount())
        m_stationView->selectRow(0);
    connect(m_controller, &WorkbenchController::stationUpdated, this,
            // 收到工位状态后刷新界面；snapshot 为该工位的最新状态快照。
            [this](const QJsonObject &snapshot)
            {
                m_stations->updateStation(snapshot);
                if (!m_stationView->currentIndex().isValid() && m_stations->rowCount())
                    m_stationView->selectRow(0);
                if (selectedStationId() == snapshot["stationId"].toInt())
                    showSelectedStation();
                // online 累计当前在线的工位数量。
                int online = 0;
                for (int i = 0; i < m_stations->rowCount(); ++i)
                    if (m_stations->stationAt(i)["online"].toBool())
                        ++online;
                m_connectionSummary->setText(
                    QStringLiteral("%1 / %2 工位在线").arg(online).arg(m_stations->rowCount()));
            });
    connect(m_controller, &WorkbenchController::recipesReady, this,
            // 刷新配方下拉框；recipes 为后台返回的已发布配方列表。
            [this](const QJsonArray &recipes)
            {
                // selected 保存刷新列表前选中的配方版本。
                const QString selected = m_requestedRecipeVersion.isEmpty()
                                             ? m_recipe->currentData().toString()
                                             : m_requestedRecipeVersion;
                m_recipes = recipes;
                m_recipe->blockSignals(true);
                m_recipe->clear();
                for (const auto &value : recipes)
                {
                    // r 保存当前配方的名称、版本及步骤内容。
                    const auto r = value.toObject();
                    m_recipe->addItem(r["name"].toString() + " · " + r["version"].toString(),
                                      r["version"].toString());
                }
                // old 为原先选中版本在新列表中的位置。
                const int old = m_recipe->findData(selected);
                if (old >= 0)
                {
                    m_recipe->setCurrentIndex(old);
                    m_requestedRecipeVersion.clear();
                }
                m_recipe->blockSignals(false);
                showSelectedStation();
                syncRecipePreview();
            });
    connect(m_controller, &WorkbenchController::logMessage, this,
            [this](const QString &text, bool warning)
            {
                if (warning)
                    statusBar()->showMessage(text.section('\n', 0, 0).left(120), 12000);
            });
    connect(m_controller, &WorkbenchController::ready, this,
            [this](bool ok)
            {
                m_backendReady = ok;
                updateCommandAvailability();
                syncRecipePreview();
                statusBar()->showMessage(ok ? QStringLiteral("就绪")
                                            : QStringLiteral("后台不可用"));
                if (!ok)
                    m_detail->setText(QStringLiteral("后台不可用"));
            });
    connect(m_recipeEditorDialog, &RecipeEditorDialog::recipeCommitted, this,
            [this](const QString &version) { m_requestedRecipeVersion = version; });
    m_controller->initialize(dataDirectory, configuredEndpoints);
    if (!connectionError.isEmpty())
    {
        m_stationConfigurationDialog->showError(connectionError);
        QTimer::singleShot(0, this, [this] { openWindow(m_stationConfigurationDialog); });
    }
}

MainWindow::~MainWindow()
{
    disconnect(m_controller, nullptr, this, nullptr);
    disconnect(m_controller, nullptr, m_historyDialog, nullptr);
    disconnect(m_controller, nullptr, m_logDialog, nullptr);
    disconnect(m_controller, nullptr, m_recipeEditorDialog, nullptr);
    if (m_maintenanceDialog)
        disconnect(m_controller, nullptr, m_maintenanceDialog, nullptr);
    m_controller->shutdown();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_recipeEditorDialog->confirmApplicationClose())
    {
        event->ignore();
        return;
    }
    m_historyDialog->close();
    m_logDialog->close();
    m_stationConfigurationDialog->close();
    m_recipeEditorDialog->close();
    if (m_maintenanceDialog)
        m_maintenanceDialog->close();
    QMainWindow::closeEvent(event);
    if (event->isAccepted())
        m_controller->shutdown();
}

void MainWindow::buildNavigation()
{
    // 绑定Designer中定义的四个业务窗口入口。
    auto *history = findChild<QAction *>("openHistoryAction");
    // 打开独立运行日志窗口。
    auto *logs = findChild<QAction *>("openLogAction");
    // 打开工位连接配置窗口。
    auto *connections = findChild<QAction *>("openStationConfigurationAction");
    // 打开受认证保护的维护中心。
    auto *maintenance = findChild<QAction *>("openMaintenanceAction");
    connect(history, &QAction::triggered, this, [this] { openWindow(m_historyDialog); });
    connect(logs, &QAction::triggered, this, [this] { openWindow(m_logDialog); });
    connect(connections, &QAction::triggered, this,
            [this] { openWindow(m_stationConfigurationDialog); });
    connect(maintenance, &QAction::triggered, this,
            [this]
            {
                if (!m_maintenanceDialog)
                    m_maintenanceDialog = new MaintenanceDialog(m_controller, this);
                openWindow(m_maintenanceDialog);
            });
}

void MainWindow::buildUi()
{
    // 从Designer表单创建固定控件，控件生命周期由当前窗口管理。
    Ui::MainWindow ui;
    ui.setupUi(this);
    m_connectionSummary = ui.connections;
    m_stationView = ui.stationView;
    m_stationTitle = ui.stationTitle;
    m_snInput = ui.snInput;
    m_recipe = ui.recipeCombo;
    m_editRecipe = ui.openRecipeEditorButton;
    m_start = ui.startButton;
    m_cancel = ui.cancelButton;
    m_reconcile = ui.reconcileButton;
    m_detail = ui.detail;
    m_runIdentity = ui.runIdentity;
    m_stepView = ui.stepView;
    // Resolve all roles locally so a later system palette change cannot recolor text alone.
    setPalette(ToolStyle::lightPalette());
    setStyleSheet(ToolStyle::stylesheet());
    m_stationView->setModel(m_stations);
    m_stationView->setColumnHidden(7, true);
    m_stationView->setItemDelegateForColumn(5, new QualityDelegate(m_stationView));
    // 模型列宽在绑定数据模型后设置，保持历史显示比例。
    const QList<int> widths{64, 60, 150, 170, 140, 80, 80, 250};
    for (int c = 0; c < widths.size(); ++c)
        m_stationView->setColumnWidth(c, widths[c]);
    connect(m_stationView->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            // 切换所选工位时刷新测试详情和配方预览。
            [this]
            {
                showSelectedStation();
                syncRecipePreview();
            });

    connect(m_snInput, &QLineEdit::textChanged, this, &MainWindow::updateCommandAvailability);
    connect(m_snInput, &QLineEdit::returnPressed, this,
            // 扫码回车时，在允许开始的情况下触发测试。
            [this]
            {
                if (m_start->isEnabled())
                    m_start->click();
            });
    connect(m_recipe, &QComboBox::currentIndexChanged, this,
            // 切换配方时刷新步骤预览并通知所选工位。
            [this]
            {
                showSelectedStation();
                syncRecipePreview();
            });
    connect(m_start, &QPushButton::clicked, this,
            // 点击开始后提交当前工位、SN 和配方，并等待后台准入。
            [this]
            {
                if (!m_start->isEnabled())
                    return;
                m_controller->startTest(selectedStationId(), m_snInput->text(),
                                        m_recipe->currentData().toString());
                // Admission is decided by the engine after durable reservation, not by this click.
                m_start->setEnabled(false);
            });
    connect(m_cancel, &QPushButton::clicked, this,
            // 点击取消后向当前工位提交取消请求。
            [this]
            {
                if (m_cancel->isEnabled())
                    m_controller->cancelTest(selectedStationId());
            });
    connect(m_editRecipe, &QPushButton::clicked, this, &MainWindow::openRecipeEditor);
    connect(m_reconcile, &QPushButton::clicked, this,
            // 点击重新核对后按原测试编号查询当前工位状态。
            [this]
            {
                if (m_reconcile->isEnabled())
                {
                    m_reconcile->setEnabled(false);
                    m_controller->retryReconciliation(selectedStationId());
                }
            });

    m_stepView->setModel(m_steps);
    m_stepView->setItemDelegateForColumn(5, new QualityDelegate(m_stepView));
    m_stepView->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_stepView->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
}

int MainWindow::selectedStationId() const
{
    return m_stations->stationAt(m_stationView->currentIndex().row())["stationId"].toInt();
}
void MainWindow::showSelectedStation()
{
    // row 为当前选中工位的状态和测试身份。
    const auto row = m_stations->stationAt(m_stationView->currentIndex().row());
    if (row.isEmpty())
    {
        updateCommandAvailability();
        return;
    }
    m_stationTitle->setText(
        QStringLiteral("工位 %1").arg(row["stationId"].toInt(), 2, 10, QChar('0')));
    m_detail->setText(row["execution"].toString() + "  ·  " + row["verdict"].toString("PENDING") +
                      (row["timedOut"].toBool() ? QStringLiteral("  ·  超时") : QString()));
    m_runIdentity->setText(
        row["runId"].toString().isEmpty()
            ? QStringLiteral("配方预览")
            : QStringLiteral("产品 SN：%1\n配方：%2  ·  记录：%3\n测试编号：%4")
                  .arg(row["sn"].toString(), row["recipeVersion"].toString(),
                       row["stored"].toBool() ? QStringLiteral("已保存") : QStringLiteral("未保存"),
                       row["runId"].toString()));
    // steps 保存当前工位实测步骤，尚未测试时填入配方预览。
    auto steps = row["stepResults"].toArray();
    if (row["runId"].toString().isEmpty())
    {
        for (const auto &v : m_recipes)
            if (v.toObject()["version"].toString() == m_recipe->currentData().toString())
            {
                for (const auto &s : v.toObject()["steps"].toArray())
                {
                    // rule 保存当前预览步骤，供转换步骤标识字段。
                    auto rule = s.toObject();
                    rule["stepId"] = rule.take("id");
                    steps.append(rule);
                }
                break;
            }
    }
    m_steps->setSteps(steps);
    updateCommandAvailability();
}
void MainWindow::syncRecipePreview()
{
    if (m_backendReady && !m_recipe->currentData().toString().isEmpty())
        m_controller->previewRecipe(selectedStationId(), m_recipe->currentData().toString());
}

void MainWindow::updateCommandAvailability()
{
    // row 提供所选工位允许开始、取消和核对的状态。
    const auto row = m_stations->stationAt(m_stationView->currentIndex().row());
    m_start->setEnabled(m_backendReady && row["canStart"].toBool() &&
                        !m_snInput->text().trimmed().isEmpty() &&
                        !m_recipe->currentData().toString().isEmpty());
    m_cancel->setEnabled(m_backendReady && row["canCancel"].toBool());
    m_reconcile->setEnabled(m_backendReady && row["canReconcile"].toBool());
}
void MainWindow::openRecipeEditor()
{
    m_recipeEditorDialog->prepare(m_recipe->currentData().toString());
    openWindow(m_recipeEditorDialog);
}
