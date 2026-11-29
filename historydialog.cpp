#include "historydialog.h"
#include "ui_historydialog.h"
#include "workbenchcontroller.h"
#include "models.h"
#include "toolstyle.h"
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>

HistoryDialog::HistoryDialog(WorkbenchController *controller, QWidget *parent)
    : QDialog(parent), m_controller(controller), m_history(new HistoryModel(this)),
      m_historySteps(new StepModel(this)), m_historyProxy(new QSortFilterProxyModel(this))
{
    buildUi();
    setWindowModality(Qt::NonModal);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setPalette(ToolStyle::lightPalette());
    setStyleSheet(ToolStyle::stylesheet() +
                  QStringLiteral("QDateEdit { min-height:23px; color:#222222; background:white; }"
                                 "QDateEdit:disabled { color:#666666; background:#eeeeee; }"));
    // 适配当前屏幕，不强制放大主窗口。
    if (auto *screen = QGuiApplication::primaryScreen())
        resize(qMin(width(), screen->availableGeometry().width() - 40),
               qMin(height(), screen->availableGeometry().height() - 60));
    connect(m_controller, &WorkbenchController::historyReady, this,
            // 显示查询结果；rows 为当前页记录，more 表示是否还有更早记录。
            [this](const QJsonArray &rows, bool more)
            {
                m_historyBusy = false;
                m_hasOlder = more;
                m_history->setRows(rows);
                m_query->setEnabled(m_backendReady);
                // currentFilter 表示界面条件是否仍与本次结果对应。
                const bool currentFilter = historyFilter() == m_queryFilter;
                m_older->setEnabled(m_backendReady && currentFilter && more &&
                                    m_history->lastId() > 0);
                m_historySummary->setText(
                    QStringLiteral("本页 %1 条 · %2")
                        .arg(rows.size())
                        .arg(more ? QStringLiteral("可查看更早记录") : QStringLiteral("已到末页")));
                if (!currentFilter)
                    historyFilterChanged();
                m_historySteps->setSteps({});
                m_historyDetail->setText(QStringLiteral("未选择记录"));
                if (!rows.isEmpty())
                    m_historyView->selectRow(0);
                else
                    showHistorySelection();
            });
    connect(m_controller, &WorkbenchController::reportReady, this,
            // 反馈报告导出；path 为文件位置，ok 为成功标记，error 为失败原因。
            [this](const QString &path, bool ok, const QString &error)
            {
                m_reportBusy = false;
                showHistorySelection();
                // text 为本次报告导出结果的提示文字。
                const auto text = ok ? QStringLiteral("测试报告已导出：") + path
                                     : QStringLiteral("测试报告导出失败：") + error;
                m_status->setText(text);
            });
    connect(m_controller, &WorkbenchController::historyFailed, this,
            // 恢复查询操作并提示失败；error 为查询失败原因。
            [this](const QString &error)
            {
                m_historyBusy = false;
                m_query->setEnabled(m_backendReady);
                m_older->setEnabled(m_backendReady && historyFilter() == m_queryFilter &&
                                    m_hasOlder && m_history->lastId() > 0);
                m_historySummary->setText(QStringLiteral("历史查询失败：") + error);
            });
    connect(m_controller, &WorkbenchController::failedSnsExported, this,
            // 恢复导出按钮，并显示文件位置、数量或失败原因。
            [this](const QString &path, bool ok, qint64 count, const QString &error)
            {
                m_failedSnsBusy = false;
                m_exportFailedSns->setText(QStringLiteral("导出异常 SN"));
                m_exportFailedSns->setEnabled(m_backendReady);
                m_status->setText(
                    ok ? QStringLiteral("已导出 %1 个异常 SN：%2").arg(count).arg(path)
                       : QStringLiteral("导出失败：") + error);
            });
    connect(m_controller, &WorkbenchController::ready, this,
            [this](bool ok)
            {
                m_backendReady = ok;
                m_query->setEnabled(ok && !m_historyBusy);
                m_older->setEnabled(ok && !m_historyBusy && m_hasOlder &&
                                    historyFilter() == m_queryFilter);
                m_exportFailedSns->setEnabled(ok && !m_failedSnsBusy);
                showHistorySelection();
            });
}

void HistoryDialog::buildUi()
{
    // 从Designer表单绑定筛选、历史列表与步骤详情控件。
    Ui::HistoryDialog ui;
    ui.setupUi(this);
    m_historyFilter = ui.historyFilter;
    m_query = ui.queryHistoryButton;
    m_older = ui.olderHistoryButton;
    m_historyFromEnabled = ui.historyFromEnabled;
    m_historyToEnabled = ui.historyToEnabled;
    m_historyFromDate = ui.historyFromDate;
    m_historyToDate = ui.historyToDate;
    m_historyStation = ui.historyStationFilter;
    m_historyVerdict = ui.historyVerdictFilter;
    m_export = ui.exportReportButton;
    m_exportFailedSns = ui.exportFailedSnsButton;
    m_historySummary = ui.historySummary;
    m_historyView = ui.historyView;
    m_historyDetail = ui.historyDetail;
    m_historyStepView = ui.historyStepView;
    m_status = ui.historyStatus;
    m_historyFromDate->setDate(QDate::currentDate());
    m_historyToDate->setDate(QDate::currentDate());
    for (int index = 0; index < m_historyStation->count(); ++index)
        m_historyStation->setItemData(index, index);
    // 判定代码独立于显示文案，Designer修改文字不影响查询。
    const QStringList verdicts{QString{}, QStringLiteral("PASS"), QStringLiteral("FAIL"),
                               QStringLiteral("UNKNOWN")};
    for (int index = 0; index < verdicts.size(); ++index)
        m_historyVerdict->setItemData(index, verdicts[index]);
    connect(m_historyFromEnabled, &QCheckBox::toggled, m_historyFromDate, &QWidget::setEnabled);
    connect(m_historyToEnabled, &QCheckBox::toggled, m_historyToDate, &QWidget::setEnabled);
    connect(m_historyFromEnabled, &QCheckBox::toggled, this, &HistoryDialog::historyFilterChanged);
    connect(m_historyToEnabled, &QCheckBox::toggled, this, &HistoryDialog::historyFilterChanged);
    connect(m_historyFromDate, &QDateEdit::dateChanged, this, &HistoryDialog::historyFilterChanged);
    connect(m_historyToDate, &QDateEdit::dateChanged, this, &HistoryDialog::historyFilterChanged);
    connect(m_historyStation, &QComboBox::currentIndexChanged, this,
            &HistoryDialog::historyFilterChanged);
    connect(m_historyVerdict, &QComboBox::currentIndexChanged, this,
            &HistoryDialog::historyFilterChanged);
    connect(m_historyFilter, &QLineEdit::textChanged, this, &HistoryDialog::historyFilterChanged);
    m_historyProxy->setSourceModel(m_history);
    m_historyProxy->setSortRole(HistoryModel::SortRole);
    m_historyProxy->setDynamicSortFilter(false);
    m_historyView->setModel(m_historyProxy);
    m_historyView->setColumnHidden(6, true);
    m_historyView->setItemDelegateForColumn(5, new QualityDelegate(m_historyView));
    m_historyView->setSortingEnabled(true);
    m_historyView->sortByColumn(0, Qt::DescendingOrder);
    m_historyView->setColumnWidth(0, 160);
    m_historyView->setColumnWidth(1, 50);
    m_historyView->setColumnWidth(2, 160);
    m_historyView->setColumnWidth(3, 130);
    m_historyView->setColumnWidth(4, 95);
    m_historyView->setColumnWidth(5, 70);
    m_historyStepView->setModel(m_historySteps);
    m_historyStepView->setItemDelegateForColumn(5, new QualityDelegate(m_historyStepView));
    m_historyStepView->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_historyStepView->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    ui.historySplit->setSizes({250, 180});
    connect(m_historyView->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            // 选择历史行时刷新对应的配方和实测步骤。
            [this] { showHistorySelection(); });
    // 点击查询时从当前条件的最新一页开始读取。
    connect(m_query, &QPushButton::clicked, this, [this] { queryHistory(false); });
    // 点击更早记录时沿当前查询游标翻页。
    connect(m_older, &QPushButton::clicked, this, [this] { queryHistory(true); });
    connect(m_export, &QPushButton::clicked, this, &HistoryDialog::exportSelectedReport);
    connect(m_exportFailedSns, &QPushButton::clicked, this, &HistoryDialog::exportFailedSns);
    connect(m_historyFilter, &QLineEdit::returnPressed, this,
            // 历史 SN 输入框回车时重新查询最新记录。
            [this]
            {
                if (m_query->isEnabled())
                    queryHistory(false);
            });
}

void HistoryDialog::showHistorySelection()
{
    // row 为当前选中的历史记录及其步骤详情。
    const auto row =
        m_history->recordAt(m_historyProxy->mapToSource(m_historyView->currentIndex()).row());
    m_export->setEnabled(m_backendReady && !m_reportBusy && !row["runId"].toString().isEmpty());
    if (row.isEmpty())
    {
        m_historySteps->setSteps({});
        return;
    }
    m_historySteps->setSteps(row["steps"].toArray());
    // historyDetail 保存所选历史记录的身份与判定说明。
    QString historyDetail = QStringLiteral("SN：%1  ·  配方：%2  ·  %3\n测试编号：%4")
                                .arg(row["sn"].toString(), row["recipeVersion"].toString(),
                                     row["verdict"].toString(), row["runId"].toString());
    if (!row["reason"].toString().isEmpty())
        historyDetail += "\n" + row["reason"].toString();
    m_historyDetail->setText(historyDetail);
}
void HistoryDialog::queryHistory(bool older)
{
    if (!m_backendReady || m_historyBusy)
        return;
    // cursor 为读取更早记录时使用的数据库编号界限。
    int cursor = 0;
    if (older)
    {
        if (!m_hasOlder || !(historyFilter() == m_queryFilter))
            return;
        cursor = m_history->lastId();
        if (cursor <= 0)
            return;
    }
    else
    {
        // filter 为本次最新查询准备提交的筛选条件。
        const auto filter = historyFilter();
        if (filter.startDate.isValid() && filter.endDate.isValid() &&
            filter.startDate > filter.endDate)
        {
            m_historySummary->setText(QStringLiteral("开始日期不能晚于结束日期"));
            return;
        }
        m_queryFilter = filter;
    }
    m_historyBusy = true;
    m_query->setEnabled(false);
    m_older->setEnabled(false);
    m_controller->refreshFilteredHistory(m_queryFilter, cursor);
}

HistoryFilter HistoryDialog::historyFilter() const
{
    // filter 汇总历史查询控件当前填写的有效条件。
    HistoryFilter filter;
    filter.sn = m_historyFilter->text().trimmed();
    filter.stationId = m_historyStation->currentData().toInt();
    filter.verdict = m_historyVerdict->currentData().toString();
    if (m_historyFromEnabled->isChecked())
        filter.startDate = m_historyFromDate->date();
    if (m_historyToEnabled->isChecked())
        filter.endDate = m_historyToDate->date();
    return filter;
}

void HistoryDialog::historyFilterChanged()
{
    m_hasOlder = false;
    m_older->setEnabled(false);
    m_historySummary->setText(QStringLiteral("筛选已更改"));
}
void HistoryDialog::exportSelectedReport()
{
    if (!m_export->isEnabled() || m_reportBusy)
        return;
    // row 保存打开文件对话框前选中的历史记录。
    // Capture the selected identity before the path dialog; incoming rows may refresh meanwhile.
    const auto row =
        m_history->recordAt(m_historyProxy->mapToSource(m_historyView->currentIndex()).row());
    // runId 固定本次导出对应的测试编号。
    const auto runId = row["runId"].toString();
    if (runId.isEmpty())
        return;
    // dialog 用于选择本次 HTML 报告的保存位置。
    QFileDialog dialog(this, QStringLiteral("导出所选测试报告"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilter(QStringLiteral("HTML 测试报告 (*.html *.htm)"));
    dialog.setDefaultSuffix("html");
    dialog.selectFile(QStringLiteral("测试报告-%1.html").arg(runId));
    // Let the dialog resolve the suffix before its normal overwrite confirmation.
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return;
    // path 为确认后报告实际保存到的文件路径。
    const auto path = dialog.selectedFiles().first();
    m_reportBusy = true;
    m_export->setEnabled(false);
    m_controller->exportReport(runId, path);
}

void HistoryDialog::exportFailedSns()
{
    if (!m_backendReady || m_failedSnsBusy)
        return;
    // dialog 用于选择全历史异常 SN 清单的 CSV 保存位置。
    QFileDialog dialog(this, QStringLiteral("导出异常 SN"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilter(QStringLiteral("CSV 清单 (*.csv)"));
    dialog.setDefaultSuffix("csv");
    dialog.selectFile(QStringLiteral("异常产品SN.csv"));
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return;
    m_failedSnsBusy = true;
    m_exportFailedSns->setText(QStringLiteral("导出中…"));
    m_exportFailedSns->setEnabled(false);
    m_controller->exportFailedSns(dialog.selectedFiles().first());
}
