#include "qualitydelegate.h"
#include <QPainter>
#include <QStyle>
#include <QColor>

namespace
{
// 识别判定文字并取色；text 为判定，foreground 接收对应的文字颜色。
bool qualityColor(const QString &text, QColor *foreground)
{
    if (text == "PASS")
        *foreground = QColor("#287044");
    else if (text == "FAIL")
        *foreground = QColor("#a83232");
    else if (text == "CANCELLED" || text == "UNKNOWN")
        *foreground = QColor("#805d24");
    else if (text == "PENDING")
        *foreground = QColor("#666666");
    else
        return false;
    return true;
}
} // namespace

// 创建判定文字绘制器
QualityDelegate::QualityDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
void QualityDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                            const QModelIndex &index) const
{
    // item 保存目标单元格的绘制状态和配色。
    QStyleOptionViewItem item(option);
    initStyleOption(&item, index);
    // foreground 接收判定文字对应的颜色。
    QColor foreground;
    if (qualityColor(item.text, &foreground) && (item.state & QStyle::State_Enabled) &&
        !(item.state & QStyle::State_Selected))
        item.palette.setColor(QPalette::Text, foreground);
    QStyledItemDelegate::paint(painter, item, index);
}
QSize QualityDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    return QStyledItemDelegate::sizeHint(option, index);
}
