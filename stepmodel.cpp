#include "stepmodel.h"
#include "modelpresentation.h"
#include <QJsonObject>

using namespace ModelPresentation;

// 创建测试步骤表模型
StepModel::StepModel(QObject *parent) : QAbstractTableModel(parent) {}
int StepModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}
int StepModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : 6;
}
void StepModel::setSteps(const QJsonArray &steps)
{
    // same 表示新旧步骤的数量和顺序是否一致。
    bool same = steps.size() == m_rows.size();
    for (int i = 0; same && i < steps.size(); ++i)
        same = steps[i].toObject()["stepId"] == m_rows[i].toObject()["stepId"];
    if (same)
    {
        m_rows = steps;
        if (!m_rows.isEmpty())
            emit dataChanged(index(0, 0), index(m_rows.size() - 1, columnCount() - 1));
    }
    else
    {
        beginResetModel();
        m_rows = steps;
        endResetModel();
    }
}
QVariant StepModel::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() < 0 || i.row() >= rowCount() || i.column() < 0 ||
        i.column() >= columnCount())
        return {};
    // row 为当前单元格所属步骤的限值和结果。
    const auto row = m_rows[i.row()].toObject();
    // measured 表示该步骤是否已经收到实测值。
    const bool measured = row["value"].isDouble();
    // verdict 为该步骤当前应显示的待测、待判定或质量结果。
    const QString verdict =
        !measured ? QStringLiteral("待测")
                  : (row["passed"].isBool() ? (row["passed"].toBool() ? "PASS" : "FAIL")
                                            : QStringLiteral("待判定"));
    if (role == Qt::ToolTipRole)
        return QStringLiteral("步骤标识：%1\n限值按当前测试绑定的配方版本判定。")
            .arg(row["stepId"].toString());
    if (role == Qt::TextAlignmentRole)
        return int(Qt::AlignVCenter | (i.column() == 1 ? Qt::AlignLeft : Qt::AlignHCenter));
    if (role == Qt::ForegroundRole && i.column() == 5)
        return verdictBrush(verdict);
    if (role != Qt::DisplayRole)
        return {};
    switch (i.column())
    {
    case 0:
        return i.row() + 1;
    case 1:
        return row["label"].toString();
    case 2:
        return number(row["min"]) + " ~ " + number(row["max"]);
    case 3:
        return number(row["value"]);
    case 4:
        return row["unit"].toString();
    case 5:
        return verdict;
    }
    return {};
}
QVariant StepModel::headerData(int s, Qt::Orientation o, int role) const
{
    // names 保存测试步骤表各列的标题。
    static const QStringList names{QStringLiteral("序号"),     QStringLiteral("测试项目"),
                                   QStringLiteral("允许范围"), QStringLiteral("实测值"),
                                   QStringLiteral("单位"),     QStringLiteral("判定")};
    if (role == Qt::DisplayRole && o == Qt::Horizontal && s >= 0 && s < names.size())
        return names[s];
    return QAbstractTableModel::headerData(s, o, role);
}
