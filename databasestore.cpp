#include "databasestore.h"
#include "domain.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>

DatabaseStore::DatabaseStore(QSqlDatabase &database, const bool &ready, QObject *parent)
    : QObject(parent), m_db(database), m_ready(ready)
{
}

bool DatabaseStore::checkThread() const
{
    Q_ASSERT(QThread::currentThread() == thread());
    return QThread::currentThread() == thread();
}

bool DatabaseStore::ready(QString *error) const
{
    if (m_ready && m_db.isOpen())
        return true;
    if (error)
        *error = QStringLiteral("数据库尚未就绪");
    return false;
}

bool DatabaseStore::begin(QString *error)
{
    if (!ready(error))
        return false;
    // 执行立即写事务命令，尽早发现数据库写锁。
    QSqlQuery q(m_db);
    q.prepare("BEGIN IMMEDIATE");
    return StoreSql::exec(q, error);
}

bool DatabaseStore::commit(QString *error)
{
    if (m_db.commit())
        return true;
    if (error)
        *error = m_db.lastError().text();
    m_db.rollback();
    return false;
}

namespace StoreSql
{
// 生成带毫秒的 UTC 时间文本，统一记录数据库操作时间。
QString now()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}
// 将 o 对象转为紧凑 JSON 文本，供数据库保存。
QString json(const QJsonObject &o)
{
    return QString::fromUtf8(Domain::canonical(o));
}
// 把 v 数据库字段中的 JSON 文本解析为对象。
QJsonObject parse(const QVariant &v)
{
    return QJsonDocument::fromJson(v.toString().toUtf8()).object();
}
// 执行 q 查询，失败时通过 error 返回数据库原因。
bool exec(QSqlQuery &q, QString *error)
{
    if (q.exec())
        return true;
    if (error)
        *error = q.lastError().text();
    return false;
}
} // namespace StoreSql
