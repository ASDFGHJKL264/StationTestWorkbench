#include "boundedlogmodel.h"
#include <QBrush>
#include <QColor>
#include <QDateTime>

// 创建限量日志列表
BoundedLogModel::BoundedLogModel(int capacity, QObject *parent)
    : QAbstractListModel(parent), m_capacity(qMax(1, capacity))
{
}
int BoundedLogModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}
QVariant BoundedLogModel::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() < 0 || i.row() >= rowCount())
        return {};
    // row 为当前显示的日志条目。
    const auto &row = m_rows[i.row()];
    if (role == Qt::DisplayRole)
        return row.time +
               (row.warning ? QStringLiteral("  [警告] ") : QStringLiteral("  [信息] ")) + row.text;
    if (role == Qt::ToolTipRole)
        return row.text;
    if (role == Qt::ForegroundRole)
        return QBrush(QColor(row.warning ? "#b45309" : "#475569"));
    return {};
}
void BoundedLogModel::append(const QString &text, bool warning)
{
    if (m_rows.size() == m_capacity)
    {
        beginRemoveRows({}, 0, 0);
        m_rows.removeFirst();
        endRemoveRows();
    }
    // next 为新日志追加到列表中的行号。
    const int next = m_rows.size();
    beginInsertRows({}, next, next);
    m_rows.append(
        {QDateTime::currentDateTime().toString("HH:mm:ss.zzz"), text.left(4096), warning});
    endInsertRows();
}
