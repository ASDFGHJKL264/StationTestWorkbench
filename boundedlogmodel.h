#pragma once
#include <QAbstractListModel>

class BoundedLogModel final : public QAbstractListModel
{
    Q_OBJECT
  public:
    // 创建限量日志列表；capacity 为最多保留条数，parent 为所属对象。
    explicit BoundedLogModel(int capacity = 1000, QObject *parent = nullptr);
    // 返回界面缓存的日志条数；parent 为父级索引。
    int rowCount(const QModelIndex &parent = {}) const override;
    // 读取日志行；index 为行位置，role 为显示文字或颜色等数据用途。
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    // 追加日志；message 为日志内容，warning 标记是否为警告。
    void append(const QString &message, bool warning = false);

  private:
    struct Entry
    {
        // time 保存显示时间，text 保存日志正文。
        QString time, text;
        // warning 决定该条日志是否显示为警告。
        bool warning;
    };
    // m_rows 保存最近的日志条目。
    QList<Entry> m_rows;
    // m_capacity 限制界面缓存的最大日志条数。
    int m_capacity;
};
