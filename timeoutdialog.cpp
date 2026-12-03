#include "timeoutdialog.h"
#include "workbenchcontroller.h"
#include <QFormLayout>
#include <QGroupBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

TimeoutDialog::TimeoutDialog(WorkbenchController *controller, QWidget *parent)
    : MaintenancePage(parent, "maintenanceTimeoutDialog", QStringLiteral("测试超时"),
                      QSize(460, 250), QSize(380, 220)),
      m_controller(controller)
{
    // 排列时限设置和保存入口。
    auto *layout = new QVBoxLayout(this);
    // 保存之后新测试所使用的超时设置。
    auto *timeoutGroup = new QGroupBox(QStringLiteral("新测试时限"), this);
    // 排列整轮及单步时限。
    auto *form = new QFormLayout(timeoutGroup);
    m_runSeconds = new QSpinBox(timeoutGroup);
    m_runSeconds->setObjectName("runTimeoutSeconds");
    m_runSeconds->setRange(1, 86400);
    m_runSeconds->setValue(120);
    m_runSeconds->setSuffix(QStringLiteral(" 秒"));
    m_stepSeconds = new QSpinBox(timeoutGroup);
    m_stepSeconds->setObjectName("stepTimeoutSeconds");
    m_stepSeconds->setRange(1, 86400);
    m_stepSeconds->setValue(30);
    m_stepSeconds->setSuffix(QStringLiteral(" 秒"));
    form->addRow(QStringLiteral("整轮测试上限"), m_runSeconds);
    form->addRow(QStringLiteral("每个步骤上限"), m_stepSeconds);
    m_saveTimeouts = new QPushButton(QStringLiteral("保存超时规则"), timeoutGroup);
    m_saveTimeouts->setObjectName("saveTimeoutsButton");
    form->addRow(m_saveTimeouts);
    layout->addWidget(timeoutGroup);
    layout->addStretch();
    addStatus(layout);
    connect(m_runSeconds, &QSpinBox::valueChanged, this, [this] { m_timeoutDirty = true; });
    connect(m_stepSeconds, &QSpinBox::valueChanged, this, [this] { m_timeoutDirty = true; });
    connect(m_saveTimeouts, &QPushButton::clicked, this,
            [this]
            {
                if (m_stepSeconds->value() > m_runSeconds->value())
                {
                    emit messageRequested(QStringLiteral("每步骤上限不能超过整轮测试上限。"), true);
                    return;
                }
                // 仅在配置实际保存成功后解除草稿保护。
                if (m_controller->setExecutionTimeouts(m_runSeconds->value(), m_stepSeconds->value()))
                    m_timeoutDirty = false;
            });
}

void TimeoutDialog::showOverview(const QJsonObject &overview)
{
    if (!m_settingsLoaded || !m_timeoutDirty)
    {
        // 设置后台快照时不把控件变动误记为未保存编辑。
        const QSignalBlocker runBlocker(m_runSeconds), stepBlocker(m_stepSeconds);
        m_runSeconds->setValue(overview.value("runTimeoutSeconds").toInt(120));
        m_stepSeconds->setValue(overview.value("stepTimeoutSeconds").toInt(30));
        m_settingsLoaded = true;
    }
}

void TimeoutDialog::setAccess(bool authorized, bool busy)
{
    m_runSeconds->setEnabled(authorized && !busy);
    m_stepSeconds->setEnabled(authorized && !busy);
    m_saveTimeouts->setEnabled(authorized && !busy);
}
