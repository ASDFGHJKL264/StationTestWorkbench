#pragma once
#include <QAbstractTableModel>
#include <QJsonObject>

class StationModel final : public QAbstractTableModel
{
    Q_OBJECT
  public:
    enum Role
    {
        // StationIdRole 用于读取当前行的工位编号。
        StationIdRole = Qt::UserRole + 1,
        // ObjectRole 用于读取当前行完整的工位状态。
        ObjectRole
    };
    // 创建工位表模型；parent 为所属对象。
    explicit StationModel(QObject *parent = nullptr);
    // 返回顶层工位行数；parent 为父级索引。
    int rowCount(const QModelIndex &parent = {}) const override;
    // 返回工位表列数；parent 为父级索引。
    int columnCount(const QModelIndex &parent = {}) const override;
    // 读取工位单元格；index 为单元格位置，role 为文字、颜色等数据用途。
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    // 读取工位表头；section 为行列序号，orientation 为方向，role 为数据用途。
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    // 新增或更新工位行；station 为包含工位编号的状态快照。
    void updateStation(const QJsonObject &station);
    // 读取指定工位行；row 为从零开始的行号。
    QJsonObject stationAt(int row) const;
    // 按编号查找行号；stationId 为目标工位编号。
    int rowForStation(int stationId) const;

  private:
    // m_rows 按工位编号保存各工位状态。
    QList<QJsonObject> m_rows;
};
