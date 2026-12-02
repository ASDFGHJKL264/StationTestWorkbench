#include "exceptiondialog.h"
#include "workbenchcontroller.h"
#include <QCheckBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QVariant>
#include <QVBoxLayout>

using MaintenanceUi::makeTable;

ExceptionDialog::ExceptionDialog(WorkbenchController *controller, QWidget *parent)
    : MaintenancePage(parent, "maintenanceExceptionDialog", QStringLiteral("异常处置"),
                      QSize(980, 690), QSize(720, 500)),
      m_controller(controller)
{
    // 排列可调整大小的异常任务和停用工位区域。
    auto *layout = new QVBoxLayout(this);
    // 允许操作员按需要分配两组表格的空间。
    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);
    // 保存待处置任务列表及操作原因。
    auto *exceptions = new QGroupBox(QStringLiteral("待核对任务"), splitter);
    // 排列待处置任务和确认控件。
    auto *exceptionLayout = new QVBoxLayout(exceptions);
    m_exceptions = makeTable({QStringLiteral("工位"), QStringLiteral("产品 SN"),
                              QStringLiteral("测试编号"), QStringLiteral("当前说明")},
                             exceptions);
    m_exceptions->setObjectName("maintenanceExceptionTable");
    exceptionLayout->addWidget(m_exceptions, 1);
    m_manualReason = new QPlainTextEdit(exceptions);
    m_manualReason->setObjectName("manualReasonInput");
    m_manualReason->setPlaceholderText(QStringLiteral("人工处置原因"));
    m_manualReason->setMaximumHeight(60);
    exceptionLayout->addWidget(m_manualReason);
    // 保存停止确认和人工结算按钮行。
    auto *manualActions = new QHBoxLayout;
    m_stopped = new QCheckBox(QStringLiteral("已确认旧设备停止执行"), exceptions);
    m_stopped->setObjectName("stoppedConfirmed");
    m_resolve = new QPushButton(QStringLiteral("人工结算并停用工位"), exceptions);
    m_resolve->setObjectName("resolveExceptionButton");
    manualActions->addWidget(m_stopped);
    manualActions->addStretch();
    manualActions->addWidget(m_resolve);
    exceptionLayout->addLayout(manualActions);
    splitter->addWidget(exceptions);
    // 保存人工处置后或安全检查所停用的工位。
    auto *suspended = new QGroupBox(QStringLiteral("停用工位"), splitter);
    // 排列停用列表和重新启用条件。
    auto *suspendedLayout = new QVBoxLayout(suspended);
    m_suspended = makeTable(
        {QStringLiteral("工位"), QStringLiteral("关联测试编号"), QStringLiteral("停用原因")},
        suspended);
    m_suspended->setObjectName("maintenanceSuspendedTable");
    suspendedLayout->addWidget(m_suspended, 1);
    m_resumeReason = new QPlainTextEdit(suspended);
    m_resumeReason->setObjectName("resumeReasonInput");
    m_resumeReason->setPlaceholderText(QStringLiteral("重新启用原因"));
    m_resumeReason->setMaximumHeight(56);
    suspendedLayout->addWidget(m_resumeReason);
    // 保存复位确认和启用按钮行。
    auto *resumeActions = new QHBoxLayout;
    m_reset = new QCheckBox(QStringLiteral("旧设备已复位或更换，可重新核对"), suspended);
    m_reset->setObjectName("resetConfirmed");
    m_resume = new QPushButton(QStringLiteral("重新启用工位"), suspended);
    m_resume->setObjectName("resumeStationButton");
    resumeActions->addWidget(m_reset);
    resumeActions->addStretch();
    resumeActions->addWidget(m_resume);
    suspendedLayout->addLayout(resumeActions);
    splitter->addWidget(suspended);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);
    addStatus(layout);
    connect(m_exceptions, &QTableWidget::itemSelectionChanged, this,
            &ExceptionDialog::updateSelectionActions);
    connect(m_suspended, &QTableWidget::itemSelectionChanged, this,
            &ExceptionDialog::updateSelectionActions);
    connect(m_manualReason, &QPlainTextEdit::textChanged, this,
            &ExceptionDialog::updateSelectionActions);
    connect(m_resumeReason, &QPlainTextEdit::textChanged, this,
            &ExceptionDialog::updateSelectionActions);
    connect(m_stopped, &QCheckBox::toggled, this, &ExceptionDialog::updateSelectionActions);
    connect(m_reset, &QCheckBox::toggled, this, &ExceptionDialog::updateSelectionActions);
    connect(m_resolve, &QPushButton::clicked, this, &ExceptionDialog::resolveSelected);
    connect(m_resume, &QPushButton::clicked, this, &ExceptionDialog::resumeSelected);
}

void ExceptionDialog::showOverview(const QJsonObject &overview)
{
    // 填充快照时不发布短暂的空行选择，避免旧确认状态影响按钮。
    const QSignalBlocker exceptionBlocker(m_exceptions), suspendedBlocker(m_suspended);
    // 保留正在查看的测试身份，后台刷新不能改选另一条运行。
    const auto selectedRun = m_exceptions->currentRow() >= 0
                                 ? m_exceptions->item(m_exceptions->currentRow(), 2)->text()
                                 : QString();
    // 保留正在查看的停用工位编号。
    const auto selectedStation = m_suspended->currentRow() >= 0
                                     ? m_suspended->item(m_suspended->currentRow(), 0)->text()
                                     : QString();
    m_exceptions->setRowCount(0);
    for (const auto &value : overview.value("exceptions").toArray())
    {
        // 保存当前待核对运行的完整快照。
        const auto record = value.toObject();
        // 保存当前快照在表格中的显示行。
        const int row = m_exceptions->rowCount();
        m_exceptions->insertRow(row);
        m_exceptions->setItem(
            row, 0, new QTableWidgetItem(QString::number(record.value("stationId").toInt())));
        m_exceptions->setItem(row, 1, new QTableWidgetItem(record.value("sn").toString()));
        m_exceptions->setItem(row, 2, new QTableWidgetItem(record.value("runId").toString()));
        m_exceptions->setItem(row, 3, new QTableWidgetItem(record.value("reason").toString()));
        m_exceptions->item(row, 0)->setData(Qt::UserRole, QVariant::fromValue(record));
        if (record.value("runId").toString() == selectedRun)
            m_exceptions->selectRow(row);
    }
    m_suspended->setRowCount(0);
    for (const auto &value : overview.value("suspendedStations").toArray())
    {
        // 保存当前停用工位及停用原因。
        const auto record = value.toObject();
        // 保存当前停用工位的显示行。
        const int row = m_suspended->rowCount();
        m_suspended->insertRow(row);
        m_suspended->setItem(
            row, 0, new QTableWidgetItem(QString::number(record.value("stationId").toInt())));
        m_suspended->setItem(row, 1, new QTableWidgetItem(record.value("runId").toString()));
        m_suspended->setItem(row, 2, new QTableWidgetItem(record.value("reason").toString()));
        if (m_suspended->item(row, 0)->text() == selectedStation)
            m_suspended->selectRow(row);
    }
    updateSelectionActions();
}

void ExceptionDialog::setAccess(bool authorized, bool busy)
{
    m_busy = busy;
    m_exceptions->setEnabled(authorized);
    m_suspended->setEnabled(authorized);
    m_manualReason->setEnabled(authorized);
    m_resumeReason->setEnabled(authorized);
    m_stopped->setEnabled(authorized);
    m_reset->setEnabled(authorized);
    updateSelectionActions();
}

void ExceptionDialog::clearSensitive()
{
    m_exceptions->setRowCount(0);
    m_suspended->setRowCount(0);
    m_stopped->setChecked(false);
    m_reset->setChecked(false);
    m_manualReason->clear();
    m_resumeReason->clear();
}

void ExceptionDialog::updateSelectionActions()
{
    // 检查当前所选异常是否仍允许进入人工处置准备阶段。
    bool eligible = m_exceptions->currentRow() >= 0;
    if (eligible)
    {
        // 读取与所选运行编号绑定的最新后台快照。
        const auto record = m_exceptions->item(m_exceptions->currentRow(), 0)
                                ->data(Qt::UserRole)
                                .value<QJsonObject>();
        eligible = !record.contains("canManualDisposition") ||
                   record.value("canManualDisposition").toBool();
    }
    m_resolve->setEnabled(m_controller->adminAuthorized() && !m_busy && eligible &&
                          m_stopped->isChecked() &&
                          m_manualReason->toPlainText().trimmed().size() >= 5);
    m_resume->setEnabled(m_controller->adminAuthorized() && !m_busy &&
                         m_suspended->currentRow() >= 0 && m_reset->isChecked() &&
                         m_resumeReason->toPlainText().trimmed().size() >= 5);
}

void ExceptionDialog::resolveSelected()
{
    if (!m_resolve->isEnabled())
        return;
    // 固定当前选中的运行行，刷新后也不改处置目标。
    const int row = m_exceptions->currentRow();
    // 固定所选运行所属的工位编号。
    const int stationId = m_exceptions->item(row, 0)->text().toInt();
    // 固定待结算运行编号，确认期间列表刷新也不更换目标。
    const auto runId = m_exceptions->item(row, 2)->text();
    // 保存二次确认框中需要展示的产品 SN。
    const auto sn = m_exceptions->item(row, 1)->text();
    // 固定本次人工结算的完整原因。
    const auto reason = m_manualReason->toPlainText().trimmed();
    if (QMessageBox::question(
            this, QStringLiteral("确认人工结算"),
            QStringLiteral("确认旧设备已停止，并结算下列测试？\n工位：%1\n产品 SN：%2\n"
                           "测试编号：%3\n原因：%4\n记录将保留 UNKNOWN，工位随后停用。")
                .arg(stationId)
                .arg(sn, runId, reason)) != QMessageBox::Yes)
        return;
    m_stopped->setChecked(false);
    m_controller->resolveException(stationId, runId, reason, true);
}

void ExceptionDialog::resumeSelected()
{
    if (!m_resume->isEnabled())
        return;
    // 固定本次需要重新启用的工位编号。
    const int stationId = m_suspended->item(m_suspended->currentRow(), 0)->text().toInt();
    // 保存管理员填写的设备复位或更换原因。
    const auto reason = m_resumeReason->toPlainText().trimmed();
    if (QMessageBox::question(
            this, QStringLiteral("确认重新启用"),
            QStringLiteral("确认工位 %1 的旧设备已复位或更换，并重新建立连接？\n原因：%2\n"
                           "旧测试的迟到结果仍不能覆盖人工结算记录。")
                .arg(stationId)
                .arg(reason)) != QMessageBox::Yes)
        return;
    m_reset->setChecked(false);
    m_controller->resumeStation(stationId, reason, true);
}
