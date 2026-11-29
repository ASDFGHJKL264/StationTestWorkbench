#include "stationconfigurationdialog.h"
#include "runtimeconfiguration.h"
#include "toolstyle.h"
#include "ui_stationconfigurationdialog.h"
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QTableWidget>

StationConfigurationDialog::StationConfigurationDialog(const QString &dataDirectory,
                                                       const QList<StationEndpoint> &endpoints,
                                                       QWidget *parent)
    : QDialog(parent), m_dataDirectory(dataDirectory)
{
    // 加载Designer中的固定表格和保存入口。
    Ui::StationConfigurationDialog ui;
    ui.setupUi(this);
    m_table = ui.stationConnectionTable;
    m_status = ui.stationConfigurationStatus;
    setAttribute(Qt::WA_DeleteOnClose, false);
    setPalette(ToolStyle::lightPalette());
    setStyleSheet(ToolStyle::stylesheet());
    if (auto *screen = QGuiApplication::primaryScreen())
        resize(qMin(width(), screen->availableGeometry().width() - 40),
               qMin(height(), screen->availableGeometry().height() - 60));
    // 供无工位连接的修复界面填入初始本机配置。
    auto settings = endpoints;
    if (settings.isEmpty())
        for (int index = 0; index < 4; ++index)
            settings.append({index + 1, "127.0.0.1", quint16(46501 + index)});
    m_table->setRowCount(settings.size());
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    for (int row = 0; row < settings.size(); ++row)
    {
        // 保存当前行对应的固定业务工位编号。
        auto *station = new QTableWidgetItem(
            QStringLiteral("工位 %1").arg(settings[row].stationId, 2, 10, QChar('0')));
        station->setData(Qt::UserRole, settings[row].stationId);
        m_table->setItem(row, 0, station);
        // 编辑该工位的独立连接地址。
        auto *host = new QLineEdit(settings[row].host, m_table);
        host->setObjectName(QString("stationHost%1").arg(settings[row].stationId));
        host->setMaxLength(253);
        host->setClearButtonEnabled(true);
        m_table->setCellWidget(row, 1, host);
        // 限制TCP端口为1至65535，不接收截断或溢出数值。
        auto *port = new QSpinBox(m_table);
        port->setObjectName(QString("stationPort%1").arg(settings[row].stationId));
        port->setRange(1, 65535);
        port->setValue(settings[row].port);
        m_table->setCellWidget(row, 2, port);
    }
    // 动态输入框在保存按钮之后创建，打开时仍从第一个地址开始输入。
    if (m_table->rowCount())
        m_table->cellWidget(0, 1)->setFocus(Qt::OtherFocusReason);
    connect(ui.saveStationConfigurationButton, &QPushButton::clicked, this,
            &StationConfigurationDialog::save);
}

void StationConfigurationDialog::showError(const QString &message)
{
    m_status->setText(message);
    m_status->setStyleSheet("QLabel { color:#a82432; }");
    m_status->setVisible(!message.isEmpty());
}

void StationConfigurationDialog::save()
{
    // 收集所有输入，整体校验成功后才替换原文件。
    QList<StationEndpoint> endpoints;
    for (int row = 0; row < m_table->rowCount(); ++row)
        endpoints.append({m_table->item(row, 0)->data(Qt::UserRole).toInt(),
                          qobject_cast<QLineEdit *>(m_table->cellWidget(row, 1))->text(),
                          quint16(qobject_cast<QSpinBox *>(m_table->cellWidget(row, 2))->value())});
    // 接收校验或磁盘保存失败的具体原因。
    QString error;
    if (!RuntimeConfiguration::saveStationEndpoints(m_dataDirectory, endpoints, &error))
    {
        showError(error);
        return;
    }
    m_status->setStyleSheet("QLabel { color:#333333; }");
    m_status->setText(QStringLiteral("配置已保存，重新启动工作台后生效。"));
    m_status->show();
}
