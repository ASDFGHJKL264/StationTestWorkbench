#include "stationmodel.h"
#include "modelpresentation.h"
#include <QBrush>
#include <QColor>

using namespace ModelPresentation;

// 创建工位表模型
StationModel::StationModel(QObject *parent) : QAbstractTableModel(parent) {}
int StationModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}
int StationModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : 8;
}
QJsonObject StationModel::stationAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows[row] : QJsonObject{};
}
int StationModel::rowForStation(int id) const
{
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows[i]["stationId"].toInt() == id)
            return i;
    return -1;
}
void StationModel::updateStation(const QJsonObject &station)
{
    // id 为本次更新对应的工位编号。
    const int id = station["stationId"].toInt();
    if (id < 1 || id > 4)
        return;
    // old 为该工位已有的行号，负数表示尚未显示。
    const int old = rowForStation(id);
    if (old >= 0)
    {
        m_rows[old] = station;
        emit dataChanged(index(old, 0), index(old, columnCount() - 1));
        return;
    }
    int row = 0;
    while (row < m_rows.size() && m_rows[row]["stationId"].toInt() < id)
        ++row;
    beginInsertRows({}, row, row);
    m_rows.insert(row, station);
    endInsertRows();
}
QVariant StationModel::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() < 0 || i.row() >= rowCount() || i.column() < 0 ||
        i.column() >= columnCount())
        return {};
    // row 为当前单元格所属工位的状态快照。
    const auto row = m_rows[i.row()];
    if (role == StationIdRole)
        return row["stationId"].toInt();
    if (role == ObjectRole)
        return QVariant::fromValue(row);
    if (role == Qt::ToolTipRole)
        return row["detail"].toString() + "\nRun ID: " + row["runId"].toString();
    if (role == Qt::TextAlignmentRole)
        return int(Qt::AlignVCenter |
                   (i.column() < 3 || i.column() == 5 || i.column() == 6 ? Qt::AlignHCenter
                                                                         : Qt::AlignLeft));
    if (role == Qt::ForegroundRole && i.column() == 5)
        return verdictBrush(row["verdict"].toString());
    if (role == Qt::ForegroundRole && i.column() == 1)
        return QBrush(QColor(row["online"].toBool() ? "#087f65" : "#64748b"));
    if (role != Qt::DisplayRole)
        return {};
    switch (i.column())
    {
    case 0:
        return QStringLiteral("工位 %1").arg(row["stationId"].toInt(), 2, 10, QChar('0'));
    case 1:
        return row["online"].toBool() ? QStringLiteral("在线") : QStringLiteral("离线");
    case 2:
        return row["execution"].toString();
    case 3:
        return row["sn"].toString(QStringLiteral("—"));
    case 4:
        return row["recipeVersion"].toString(QStringLiteral("—"));
    case 5:
        return row["verdict"].toString("PENDING");
    case 6:
        return row["stored"].toBool() ? QStringLiteral("已提交") : QStringLiteral("未归档");
    case 7:
        return row["runId"].toString(QStringLiteral("—"));
    }
    return {};
}
QVariant StationModel::headerData(int s, Qt::Orientation o, int role) const
{
    // names 保存工位表各列的标题。
    static const QStringList names{QStringLiteral("工位"),     QStringLiteral("连接"),
                                   QStringLiteral("执行阶段"), QStringLiteral("产品 SN"),
                                   QStringLiteral("配方版本"), QStringLiteral("测试判定"),
                                   QStringLiteral("本地归档"), QStringLiteral("测试编号 Run ID")};
    if (role == Qt::DisplayRole && o == Qt::Horizontal && s >= 0 && s < names.size())
        return names[s];
    return QAbstractTableModel::headerData(s, o, role);
}
