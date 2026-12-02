#pragma once
#include <QAbstractTableModel>
#include <QJsonArray>

class StepModel final : public QAbstractTableModel
{
    Q_OBJECT
  public:
    // 创建测试步骤表模型；parent 为所属对象。
    explicit StepModel(QObject *parent = nullptr);
    // 返回顶层测试步骤数；parent 为父级索引。
    int rowCount(const QModelIndex &parent = {}) const override;
    // 返回步骤表列数；parent 为父级索引。
    int columnCount(const QModelIndex &parent = {}) const override;
    // 读取步骤单元格；index 为单元格位置，role 为文字、颜色等数据用途。
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    // 读取步骤表头；section 为行列序号，orientation 为方向，role 为数据用途。
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    // 更新测试步骤；steps 为配方限值及已收到的测量结果。
    void setSteps(const QJsonArray &steps);

  private:
    // m_rows 保存按配方顺序排列的步骤。
    QJsonArray m_rows;
};
