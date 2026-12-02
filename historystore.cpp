#include "historystore.h"
#include "domain.h"
#include "repository.h"
#include <QDateTime>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QSqlError>
#include <QSqlQuery>

using namespace StoreSql;

namespace
{
struct FilterQuery
{
    QString where = QStringLiteral(" WHERE 1=1");
    QList<QVariant> values;
};

// 查询和全量导出复用校验、日期边界及参数绑定，组合条件取交集。
bool buildFilter(const HistoryFilter &filter, int beforeId, FilterQuery *query, QString *error)
{
    const auto startUtc =
        filter.startDate.isValid() ? filter.startDate.startOfDay().toUTC() : QDateTime{};
    const auto endUtc =
        filter.endDate.isValid() ? filter.endDate.addDays(1).startOfDay().toUTC() : QDateTime{};
    const QSet<QString> verdicts{"PASS", "FAIL", "UNKNOWN", "CANCELLED", "PENDING"};
    if (filter.sn.size() > 64 || filter.recipeVersion.size() > 64 || beforeId < 0 ||
        filter.stationId < 0 || filter.stationId > 4 ||
        (!filter.verdict.isEmpty() && !verdicts.contains(filter.verdict)) ||
        (filter.startDate.isValid() && !startUtc.isValid()) ||
        (filter.endDate.isValid() && !endUtc.isValid()) ||
        (filter.startDate.isValid() && filter.endDate.isValid() &&
         filter.startDate > filter.endDate))
    {
        *error = QStringLiteral("历史筛选参数无效");
        return false;
    }
    const auto add = [query](const QString &condition, const QVariant &value)
    {
        query->where += condition;
        query->values.append(value);
    };
    if (!filter.sn.isEmpty())
        add(" AND sn=?", filter.sn);
    if (!filter.recipeVersion.isEmpty())
        add(" AND recipe_version=?", filter.recipeVersion);
    if (filter.stationId > 0)
        add(" AND station_id=?", filter.stationId);
    if (!filter.verdict.isEmpty())
        add(" AND verdict=?", filter.verdict);
    if (startUtc.isValid())
        add(" AND started_at>=?", startUtc.toString(Qt::ISODateWithMs));
    if (endUtc.isValid())
        add(" AND started_at<?", endUtc.toString(Qt::ISODateWithMs));
    if (beforeId > 0)
        add(" AND id<?", beforeId);
    return true;
}

void bind(QSqlQuery &query, const FilterQuery &filter)
{
    for (const auto &value : filter.values)
        query.addBindValue(value);
}

// 明细和统计读取同一快照；失败时自动结束事务。
class ReadSnapshot
{
  public:
    explicit ReadSnapshot(QSqlDatabase &database) : m_database(database) {}
    ~ReadSnapshot()
    {
        if (m_active)
            m_database.rollback();
    }
    bool begin(QString *error)
    {
        QSqlQuery query(m_database);
        m_active = query.exec("BEGIN");
        if (!m_active)
            *error = query.lastError().text();
        return m_active;
    }
    bool finish(QString *error)
    {
        if (!m_database.commit())
        {
            *error = m_database.lastError().text();
            return false;
        }
        m_active = false;
        return true;
    }

  private:
    QSqlDatabase &m_database;
    bool m_active = false;
};

class CsvWriter
{
  public:
    CsvWriter(QSaveFile &file, QString *error) : m_file(file), m_error(error) {}
    bool row(QStringList cells, const QSet<int> &numericColumns = {})
    {
        // 全部分区保持20列；文本字段防止被表格软件解释为公式。
        while (cells.size() < 20)
            cells.append(QString{});
        for (qsizetype index = 0; index < cells.size(); ++index)
        {
            auto &cell = cells[index];
            const auto trimmed = cell.trimmed();
            if (!numericColumns.contains(int(index)) && !trimmed.isEmpty() &&
                QStringLiteral("=+-@").contains(trimmed.front()))
                cell.prepend('\'');
            cell.replace('"', "\"\"");
            cell = '"' + cell + '"';
        }
        const auto bytes = (cells.join(',') + "\r\n").toUtf8();
        if (m_file.write(bytes) == bytes.size())
            return true;
        *m_error = QStringLiteral("CSV写入失败：") + m_file.errorString();
        return false;
    }

  private:
    QSaveFile &m_file;
    QString *m_error;
};

QString numeric(double value)
{
    return QString::number(value, 'g', 17);
}

QString percentage(qint64 failed, qint64 measured)
{
    return measured ? QString::number(double(failed) * 100.0 / double(measured), 'f', 2) + "%"
                    : QStringLiteral("N/A");
}

struct ItemStatistics
{
    QString version, recipeName, id, label, unit, minimum, maximum;
    qint64 measured = 0, unmeasured = 0, failed = 0;
};
}

HistoryStore::HistoryStore(QSqlDatabase &database, const bool &ready, QObject *parent)
    : DatabaseStore(database, ready, parent)
{
}

QJsonArray HistoryStore::loadSteps(const QString &runId, QString *error)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT step_id,label,unit,min_value,max_value,value,passed FROM steps WHERE "
                  "run_id=? ORDER BY step_index");
    query.addBindValue(runId);
    QJsonArray rows;
    if (!exec(query, error))
        return rows;
    while (query.next())
        rows.append(QJsonObject{{"stepId", query.value(0).toString()},
                                {"label", query.value(1).toString()},
                                {"unit", query.value(2).toString()},
                                {"min", query.value(3).toDouble()},
                                {"max", query.value(4).toDouble()},
                                {"value", query.value(5).toDouble()},
                                {"passed", query.value(6).toBool()}});
    if (query.lastError().isValid() && error)
        *error = query.lastError().text();
    return rows;
}

void HistoryStore::queryHistory(const QString &snFilter, int beforeId)
{
    HistoryFilter filter;
    filter.sn = snFilter;
    queryFilteredHistory(filter, beforeId);
}

void HistoryStore::queryFilteredHistory(const HistoryFilter &filter, int beforeId,
                                        quint64 requestId)
{
    if (!checkThread())
        return;
    const auto fail = [this, requestId](const QString &error)
    {
        emit operationError(error);
        emit historyQueryFailed(requestId, error);
    };
    QString error;
    FilterQuery filterQuery;
    if (!ready(&error) || !buildFilter(filter, beforeId, &filterQuery, &error))
    {
        fail(error);
        return;
    }
    QSqlQuery query(m_db);
    query.prepare("SELECT id,run_id,station_id,sn,recipe_version,execution,verdict,started_at,"
                  "finished_at,reason,recovery_pending FROM runs" +
                  filterQuery.where + " ORDER BY id DESC LIMIT 101");
    bind(query, filterQuery);
    if (!exec(query, &error))
    {
        fail(error);
        return;
    }
    QJsonArray rows;
    bool more = false;
    while (query.next())
    {
        if (rows.size() == 100)
        {
            more = true;
            break;
        }
        rows.append(QJsonObject{{"id", query.value(0).toInt()},
                                {"runId", query.value(1).toString()},
                                {"stationId", query.value(2).toInt()},
                                {"sn", query.value(3).toString()},
                                {"recipeVersion", query.value(4).toString()},
                                {"execution", query.value(5).toString()},
                                {"verdict", query.value(6).toString()},
                                {"startedAt", query.value(7).toString()},
                                {"finishedAt", query.value(8).toString()},
                                {"reason", query.value(9).toString()},
                                {"recoveryPending", query.value(10).toBool()}});
    }
    if (query.lastError().isValid())
    {
        fail(query.lastError().text());
        return;
    }
    query.finish();
    for (qsizetype index = 0; index < rows.size(); ++index)
    {
        auto row = rows[index].toObject();
        row["steps"] = loadSteps(row["runId"].toString(), &error);
        rows[index] = row;
    }
    if (!error.isEmpty())
    {
        fail(error);
        return;
    }
    emit historyReady(rows, more);
    emit historyQueryReady(requestId, rows, more);
}

void HistoryStore::exportFilteredCsv(const HistoryFilter &filter, const QString &path)
{
    if (!checkThread())
        return;
    const QString output =
        path.isEmpty() || path.endsWith(".csv", Qt::CaseInsensitive) ? path : path + ".csv";
    QString error;
    const auto fail = [&] { emit historyCsvExported(output, false, 0, error); };
    FilterQuery filterQuery;
    if (!ready(&error) || !buildFilter(filter, 0, &filterQuery, &error))
    {
        fail();
        return;
    }
    if (path.trimmed().isEmpty() || path.contains(QChar::Null))
    {
        error = QStringLiteral("CSV导出路径不能为空");
        fail();
        return;
    }
    ReadSnapshot snapshot(m_db);
    if (!snapshot.begin(&error))
    {
        fail();
        return;
    }
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare("SELECT run_id,station_id,sn,recipe_version,execution,verdict,started_at,"
                  "finished_at,reason,recovery_pending,request_json FROM runs" +
                  filterQuery.where + " ORDER BY id DESC");
    bind(query, filterQuery);
    if (!exec(query, &error))
    {
        fail();
        return;
    }
    QSaveFile file(output);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write("\xEF\xBB\xBF", 3) != 3)
    {
        error = QStringLiteral("无法写入CSV文件：") + file.errorString();
        fail();
        return;
    }
    CsvWriter csv(file, &error);
    if (!csv.row({QStringLiteral("筛选条件")}) ||
        !csv.row({QStringLiteral("产品 SN"), filter.sn.isEmpty() ? QStringLiteral("全部") : filter.sn,
                  QStringLiteral("配方版本"),
                  filter.recipeVersion.isEmpty() ? QStringLiteral("全部") : filter.recipeVersion,
                  QStringLiteral("工位"),
                  filter.stationId ? QString::number(filter.stationId) : QStringLiteral("全部"),
                  QStringLiteral("质量判定"),
                  filter.verdict.isEmpty() ? QStringLiteral("全部") : filter.verdict,
                  QStringLiteral("开始日期（本地）"), filter.startDate.toString(Qt::ISODate),
                  QStringLiteral("结束日期（本地，含当天）"), filter.endDate.toString(Qt::ISODate)}) ||
        !csv.row({QStringLiteral("导出范围"),
                  QStringLiteral("全部符合条件的测试，复测按runId分别计数，不受历史分页限制")}) ||
        !csv.row({QStringLiteral("统计口径"),
                  QStringLiteral("测试不合格率=FAIL/(PASS+FAIL)；项目不合格率=不合格次数/已测次数；取消、未知和待判定不计入测试不合格率分母，未测项目不计入项目分母；分母为0时为N/A")}) ||
        !csv.row({QStringLiteral("导出时间 UTC"), now()}) || !csv.row({}) ||
        !csv.row({QStringLiteral("测试明细")}) ||
        !csv.row({QStringLiteral("测试编号"), QStringLiteral("产品 SN"), QStringLiteral("工位"),
                  QStringLiteral("配方版本"), QStringLiteral("配方名称"), QStringLiteral("执行状态"),
                  QStringLiteral("质量判定"), QStringLiteral("开始时间 UTC"),
                  QStringLiteral("结束时间 UTC"), QStringLiteral("处置说明"),
                  QStringLiteral("步骤序号"), QStringLiteral("项目编号"), QStringLiteral("测试项目"),
                  QStringLiteral("单位"), QStringLiteral("下限"), QStringLiteral("上限"),
                  QStringLiteral("实测值"), QStringLiteral("项目判定"),
                  QStringLiteral("配方 SHA-256"), QStringLiteral("待恢复核对")}))
    {
        fail();
        return;
    }
    qint64 count = 0, passed = 0, failed = 0, cancelled = 0, unknown = 0, pending = 0;
    QMap<QString, ItemStatistics> itemStatistics;
    QMap<QString, QString> recipeHashes;
    while (query.next())
    {
        const auto runId = query.value(0).toString();
        const auto version = query.value(3).toString();
        const auto verdict = query.value(5).toString();
        const auto request = parse(query.value(10));
        if (!Domain::validateRun(request, &error) || request["runId"].toString() != runId ||
            request["stationId"].toInt() != query.value(1).toInt() ||
            request["sn"].toString() != query.value(2).toString() ||
            request["recipeVersion"].toString() != version)
        {
            if (error.isEmpty())
                error = QStringLiteral("运行字段与绑定快照不一致，未导出不完整报告");
            fail();
            return;
        }
        const auto recipe = request["recipe"].toObject();
        const auto hash = Domain::recipeHash(recipe);
        if (recipeHashes.contains(version) && recipeHashes.value(version) != hash)
        {
            error = QStringLiteral("同一配方版本存在不一致快照，未合并项目统计");
            fail();
            return;
        }
        recipeHashes.insert(version, hash);
        const auto measured = loadSteps(runId, &error);
        if (!error.isEmpty())
        {
            fail();
            return;
        }
        QMap<QString, QJsonObject> measurements;
        for (const auto &value : measured)
        {
            const auto sample = value.toObject();
            measurements.insert(sample["stepId"].toString(), sample);
        }
        ++count;
        if (verdict == "PASS")
            ++passed;
        else if (verdict == "FAIL")
            ++failed;
        else if (verdict == "CANCELLED")
            ++cancelled;
        else if (verdict == "UNKNOWN")
            ++unknown;
        else
            ++pending;
        int stepIndex = 0;
        for (const auto &value : recipe["steps"].toArray())
        {
            const auto rule = value.toObject();
            const auto stepId = rule["id"].toString();
            const auto sample = measurements.value(stepId);
            const bool available = sample["value"].isDouble();
            const bool samplePassed = available && sample["passed"].toBool();
            auto &statistics = itemStatistics[version + QChar::Null + stepId];
            statistics.version = version;
            statistics.recipeName = recipe["name"].toString();
            statistics.id = stepId;
            statistics.label = rule["label"].toString();
            statistics.unit = rule["unit"].toString();
            statistics.minimum = numeric(rule["min"].toDouble());
            statistics.maximum = numeric(rule["max"].toDouble());
            available ? ++statistics.measured : ++statistics.unmeasured;
            if (available && !samplePassed)
                ++statistics.failed;
            if (!csv.row({runId, query.value(2).toString(), QString::number(query.value(1).toInt()),
                          version, recipe["name"].toString(), query.value(4).toString(), verdict,
                          query.value(6).toString(), query.value(7).toString(),
                          query.value(8).toString(), QString::number(++stepIndex), stepId,
                          rule["label"].toString(), rule["unit"].toString(),
                          statistics.minimum, statistics.maximum,
                          available ? numeric(sample["value"].toDouble()) : QString{},
                          available ? (samplePassed ? QStringLiteral("PASS") : QStringLiteral("FAIL"))
                                    : QStringLiteral("未执行/未归档"),
                          hash, query.value(9).toBool() ? QStringLiteral("是") : QStringLiteral("否")},
                         {2, 10, 14, 15, 16}))
            {
                fail();
                return;
            }
        }
    }
    if (query.lastError().isValid())
    {
        error = query.lastError().text();
        fail();
        return;
    }
    query.finish();
    if (!csv.row({}) || !csv.row({QStringLiteral("测试汇总")}) ||
        !csv.row({QStringLiteral("导出测试条数"), QStringLiteral("已判定测试条数"),
                  QStringLiteral("合格个数"), QStringLiteral("不合格个数"),
                  QStringLiteral("不合格率"), QStringLiteral("取消条数"),
                  QStringLiteral("未知条数"), QStringLiteral("待判定条数")}) ||
        !csv.row({QString::number(count), QString::number(passed + failed), QString::number(passed),
                  QString::number(failed), percentage(failed, passed + failed),
                  QString::number(cancelled), QString::number(unknown), QString::number(pending)},
                 {0, 1, 2, 3, 4, 5, 6, 7}) ||
        !csv.row({}) || !csv.row({QStringLiteral("测试项目汇总")}) ||
        !csv.row({QStringLiteral("配方版本"), QStringLiteral("配方名称"), QStringLiteral("项目编号"),
                  QStringLiteral("测试项目"), QStringLiteral("单位"), QStringLiteral("下限"),
                  QStringLiteral("上限"), QStringLiteral("已测次数"), QStringLiteral("未测次数"),
                  QStringLiteral("不合格个数"), QStringLiteral("不合格率")}))
    {
        fail();
        return;
    }
    for (const auto &statistics : itemStatistics)
        if (!csv.row({statistics.version, statistics.recipeName, statistics.id, statistics.label,
                      statistics.unit, statistics.minimum, statistics.maximum,
                      QString::number(statistics.measured), QString::number(statistics.unmeasured),
                      QString::number(statistics.failed), percentage(statistics.failed, statistics.measured)},
                     {5, 6, 7, 8, 9, 10}))
        {
            fail();
            return;
        }
    if (!snapshot.finish(&error))
    {
        fail();
        return;
    }
    if (!file.commit())
    {
        error = QStringLiteral("CSV提交失败：") + file.errorString();
        fail();
        return;
    }
    emit historyCsvExported(output, true, count, {});
}
