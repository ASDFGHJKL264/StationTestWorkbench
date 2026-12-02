#pragma once
#include <QObject>
#include <QSqlDatabase>
#include <QJsonObject>
#include <QVariant>
class QSqlQuery;

// 存储组件共用同一数据库连接和就绪状态，不单独创建或关闭连接。
class DatabaseStore : public QObject
{
  public:
    // 绑定 Repository 持有的连接和状态，随父对象迁移数据库线程。
    DatabaseStore(QSqlDatabase &database, const bool &ready, QObject *parent);

  protected:
    // 确认当前调用发生在数据库对象所属线程。
    bool checkThread() const;
    // 检查连接是否已就绪，未就绪时填写 error。
    bool ready(QString *error) const;
    // 开启立即写事务，失败时填写 error。
    bool begin(QString *error);
    // 提交当前事务，失败时回滚并填写 error。
    bool commit(QString *error);
    // 引用 Repository 唯一持有的数据库连接。
    QSqlDatabase &m_db;
    // 引用 Repository 的初始化状态，关闭后所有业务停止操作。
    const bool &m_ready;
};

namespace StoreSql
{
// 生成带毫秒的 UTC 时间文本，统一记录数据库操作时间。
QString now();
// 将对象转为紧凑 JSON 文本，供数据库保存。
QString json(const QJsonObject &object);
// 把数据库字段中的 JSON 文本解析为对象。
QJsonObject parse(const QVariant &value);
// 执行查询，失败时通过 error 返回数据库原因。
bool exec(QSqlQuery &query, QString *error);
} // namespace StoreSql
