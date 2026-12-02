#include "historymodel.h"
#include "modelpresentation.h"
#include <QDateTime>

using namespace ModelPresentation;

// 创建历史记录表模型
HistoryModel::HistoryModel(QObject *parent) : QAbstractTableModel(parent) {}
int HistoryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}
int HistoryModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : 7;
}
void HistoryModel::setRows(const QJsonArray &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}
QJsonObject HistoryModel::recordAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows[row].toObject() : QJsonObject{};
}
int HistoryModel::lastId() const
{
    // lowest 保存当前页找到的最小记录编号。
    int lowest = 0;
    for (const auto &value : m_rows)
    {
        // id 为当前检查记录的数据库编号。
        const int id = value.toObject()["id"].toInt();
        if (id > 0 && (!lowest || id < lowest))
            lowest = id;
    }
    return lowest;
}
QVariant HistoryModel::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() < 0 || i.row() >= rowCount() || i.column() < 0 ||
        i.column() >= columnCount())
        return {};
    // row 为当前单元格所属的历史记录。
    const auto row = recordAt(i.row());
    if (role == Qt::UserRole)
        return QVariant::fromValue(row);
    if (role == SortRole)
    {
        if (i.column() == 0)
        {
            // dt 保存历史开始时间，供按真实时间先后排序。
            auto dt = QDateTime::fromString(row["startedAt"].toString(), Qt::ISODateWithMs);
            if (!dt.isValid())
                dt = QDateTime::fromString(row["startedAt"].toString(), Qt::ISODate);
            return dt.toMSecsSinceEpoch();
        }
        if (i.column() == 1)
            return row["stationId"].toInt();
        // keys 将历史表列号对应到记录字段。
        const QStringList keys{"startedAt", "stationId", "sn",   "recipeVersion",
                               "execution", "verdict",   "runId"};
        return row[keys[i.column()]].toString();
    }
    if (role == Qt::ToolTipRole)
        return QStringLiteral("Run ID: %1\n开始：%2\n结束：%3\n%4")
            .arg(row["runId"].toString(), row["startedAt"].toString(), row["finishedAt"].toString(),
                 row["reason"].toString());
    if (role == Qt::ForegroundRole && i.column() == 5)
        return verdictBrush(row["verdict"].toString());
    if (role == Qt::TextAlignmentRole && (i.column() == 1 || i.column() == 4 || i.column() == 5))
        return int(Qt::AlignCenter);
    if (role != Qt::DisplayRole)
        return {};
    switch (i.column())
    {
    case 0:
        return localTime(row["startedAt"].toString());
    case 1:
        return row["stationId"].toInt();
    case 2:
        return row["sn"].toString();
    case 3:
        return row["recipeVersion"].toString();
    case 4:
        return executionText(row["execution"].toString());
    case 5:
        return row["verdict"].toString();
    case 6:
        return row["runId"].toString();
    }
    return {};
}
QVariant HistoryModel::headerData(int s, Qt::Orientation o, int role) const
{
    // names 保存历史记录表各列的标题。
    static const QStringList names{QStringLiteral("开始时间（本地）"), QStringLiteral("工位"),
                                   QStringLiteral("产品 SN"),          QStringLiteral("配方版本"),
                                   QStringLiteral("执行结果"),         QStringLiteral("判定"),
                                   QStringLiteral("测试编号")};
    if (role == Qt::DisplayRole && o == Qt::Horizontal && s >= 0 && s < names.size())
        return names[s];
    return QAbstractTableModel::headerData(s, o, role);
}
