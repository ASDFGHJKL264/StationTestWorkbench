#pragma once
#include <QStyledItemDelegate>

class QualityDelegate final : public QStyledItemDelegate
{
  public:
    // 创建判定文字绘制器；parent 为所属对象。
    explicit QualityDelegate(QObject *parent = nullptr);
    // 绘制判定单元格；painter 为绘图工具，option 为显示状态，index 为目标单元格。
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    // 返回单元格建议大小；option 为显示状态，index 为目标单元格。
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};
