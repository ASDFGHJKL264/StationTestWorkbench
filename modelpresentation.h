#pragma once
#include <QJsonValue>
#include <QString>
#include <QVariant>

namespace ModelPresentation
{
// 将测量值转换成文字，未测量时显示占位符。
QString number(const QJsonValue &value);
// 返回质量判定对应的文字画刷。
QVariant verdictBrush(const QString &verdict);
// 将执行状态转换成界面文字。
QString executionText(const QString &value);
// 将数据库时间转换成本地显示时间。
QString localTime(const QString &text);
} // namespace ModelPresentation
