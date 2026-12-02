#pragma once
#include <QAbstractTableModel>
#include <QJsonArray>
#include <QJsonObject>

class HistoryModel final : public QAbstractTableModel
{
    Q_OBJECT
  public:
    enum Role
    {
        // SortRole 用真实时间和数值提供历史表排序依据。
        SortRole = Qt::UserRole + 1
    };
    // 创建历史记录表模型；parent 为所属对象。
    explicit HistoryModel(QObject *parent = nullptr);
    // 返回当前页历史记录数；parent 为父级索引。
    int rowCount(const QModelIndex &parent = {}) const override;
    // 返回历史记录表列数；parent 为父级索引。
    int columnCount(const QModelIndex &parent = {}) const override;
    // 读取历史单元格；index 为单元格位置，role 为显示或排序等数据用途。
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    // 读取历史表头；section 为行列序号，orientation 为方向，role 为数据用途。
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    // 替换当前历史页；rows 为后台查询返回的记录。
    void setRows(const QJsonArray &rows);
    // 读取一条历史记录；row 为当前页内从零开始的行号。
    QJsonObject recordAt(int row) const;
    // 返回当前页最小记录编号，作为查询更早记录的游标。
    int lastId() const;

  private:
    // m_rows 保存当前页历史记录及其步骤详情。
    QJsonArray m_rows;
};
