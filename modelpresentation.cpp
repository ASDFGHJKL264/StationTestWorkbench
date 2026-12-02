#include "modelpresentation.h"
#include <QBrush>
#include <QColor>
#include <QDateTime>

namespace ModelPresentation
{
// 格式化测量值；v 为数值或尚未测量的空值。
QString number(const QJsonValue &v)
{
    return v.isDouble() ? QString::number(v.toDouble(), 'g', 8) : QStringLiteral("—");
}
// 生成判定文字画刷；verdict 为质量判定。
QVariant verdictBrush(const QString &verdict)
{
    if (verdict == "PASS")
        return QBrush(QColor("#087f65"));
    if (verdict == "FAIL")
        return QBrush(QColor("#c43b47"));
    if (verdict == "CANCELLED" || verdict == "UNKNOWN")
        return QBrush(QColor("#a8650a"));
    return QBrush(QColor("#64748b"));
}
// 将执行阶段转换成界面文字；value 为后台执行状态。
QString executionText(const QString &value)
{
    if (value == "RESERVED")
        return QStringLiteral("等待终态");
    if (value == "COMPLETED")
        return QStringLiteral("已完成");
    if (value == "CANCELLED")
        return QStringLiteral("已取消");
    if (value == "INTERRUPTED")
        return QStringLiteral("中断 / 未知");
    return value;
}
// 转换为本地显示时间；text 为后台记录的时间字符串。
QString localTime(const QString &text)
{
    // dt 保存解析后的时间，供转换到本地时区。
    auto dt = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!dt.isValid())
        dt = QDateTime::fromString(text, Qt::ISODate);
    return dt.isValid() ? dt.toLocalTime().toString("MM-dd HH:mm:ss.zzz") : text;
}
} // namespace ModelPresentation
