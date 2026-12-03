#include "repository.h"
#include "databasestore.h"
#include "recipestore.h"
#include "runstore.h"
#include "historystore.h"
#include "maintenancestore.h"
#include "domain.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>
#include <QUuid>

using namespace StoreSql;

// 创建追溯存储对象，由 parent 管理生命周期。
Repository::Repository(QObject *parent) : QObject(parent)
{
    m_recipes = new RecipeStore(m_db, m_ready, this);
    m_runs = new RunStore(m_db, m_ready, this);
    m_history = new HistoryStore(m_db, m_ready, this);
    m_maintenance = new MaintenanceStore(m_db, m_ready, this);
    connect(m_recipes, &RecipeStore::recipesReady, this, &Repository::recipesReady);
    connect(m_recipes, &RecipeStore::recipePublishFinished, this,
            &Repository::recipePublishFinished);
    connect(m_recipes, &RecipeStore::operationError, this, &Repository::operationError);
    connect(m_runs, &RunStore::runReserved, this, &Repository::runReserved);
    connect(m_runs, &RunStore::resultSaved, this, &Repository::resultSaved);
    connect(m_runs, &RunStore::runInterrupted, this, &Repository::runInterrupted);
    connect(m_runs, &RunStore::operationError, this, &Repository::operationError);
    connect(m_history, &HistoryStore::historyReady, this, &Repository::historyReady);
    connect(m_history, &HistoryStore::historyQueryReady, this, &Repository::historyQueryReady);
    connect(m_history, &HistoryStore::historyQueryFailed, this, &Repository::historyQueryFailed);
    connect(m_history, &HistoryStore::historyCsvExported, this, &Repository::historyCsvExported);
    connect(m_history, &HistoryStore::operationError, this, &Repository::operationError);
    connect(m_maintenance, &MaintenanceStore::maintenanceReady, this,
            &Repository::maintenanceReady);
    connect(m_maintenance, &MaintenanceStore::manualDispositionSaved, this,
            &Repository::manualDispositionSaved);
    connect(m_maintenance, &MaintenanceStore::stationResumed, this, &Repository::stationResumed);
    connect(m_maintenance, &MaintenanceStore::operationError, this, &Repository::operationError);
}

Repository::~Repository()
{
    shutdown();
}

bool Repository::checkThread() const
{
    Q_ASSERT(QThread::currentThread() == thread());
    return QThread::currentThread() == thread();
}

void Repository::initialize(const QString &path)
{
    if (!checkThread())
        return;
    if (m_ready)
    {
        emit initialized(true, {});
        return;
    }
    shutdown();
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    {
        emit initialized(false, QStringLiteral("无法创建数据库目录"));
        return;
    }
    m_connectionName = "station-db-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_db = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
    m_db.setDatabaseName(path);
    m_db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=250");
    // 保存连接、建表和恢复操作中的失败原因。
    QString error;
    if (!m_db.open())
    {
        error = m_db.lastError().text();
        shutdown();
        emit initialized(false, error);
        return;
    }
    // 收集启动后仍需与工位核对的测试请求。
    QJsonArray recovery;
    // 封装建表、升级和恢复读取，使用 error 与 recovery 接收输出。
    const auto initializeSchema = [this, &error, &recovery]() -> bool
    {
        // 执行初始化所需的设置、建表及恢复查询。
        QSqlQuery q(m_db);
        for (const auto &sql : {"PRAGMA foreign_keys=ON", "PRAGMA busy_timeout=250"})
        {
            if (!q.exec(sql))
            {
                error = q.lastError().text();
                return false;
            }
            q.finish();
        }
        if (!q.exec("PRAGMA user_version") || !q.next())
        {
            error = q.lastError().text();
            return false;
        }
        // 保存数据库当前模式版本，防止旧程序修改未来版本。
        const int version = q.value(0).toInt();
        q.finish();
        if (version > 3)
        {
            error = QStringLiteral("数据库版本高于程序支持版本，拒绝修改");
            return false;
        }
        if (version >= 3)
        {
            // 当前模式缺失安全记录表时停止启动，不能静默重建后丢失隔离。
            for (const auto *table :
                 {"manual_resolutions", "station_suspensions", "operational_events"})
            {
                q.prepare("SELECT 1 FROM sqlite_master WHERE type='table' AND name=?");
                q.addBindValue(QString::fromLatin1(table));
                if (!q.exec() || !q.next())
                {
                    error = QStringLiteral("版本3数据库缺少维护安全记录表");
                    return false;
                }
                q.finish();
            }
        }
        // 确认支持该库后才切换日志模式，拒绝未来库时保持文件不变。
        if (!q.exec("PRAGMA journal_mode=WAL"))
        {
            error = q.lastError().text();
            return false;
        }
        q.finish();
        if (!q.exec("BEGIN IMMEDIATE"))
        {
            error = q.lastError().text();
            return false;
        }
        // 保存配方、运行、结果和步骤表的建表语句。
        const QStringList schema{
            "CREATE TABLE IF NOT EXISTS recipes(version TEXT PRIMARY KEY, name TEXT NOT NULL, "
            "recipe_json TEXT NOT NULL, sha256 TEXT NOT NULL, published_at TEXT NOT NULL)",
            "CREATE TABLE IF NOT EXISTS runs(id INTEGER PRIMARY KEY AUTOINCREMENT,run_id TEXT NOT "
            "NULL UNIQUE,station_id INTEGER NOT NULL CHECK(station_id BETWEEN 1 AND 4),sn TEXT NOT "
            "NULL,recipe_version TEXT NOT NULL REFERENCES recipes(version),request_json TEXT NOT "
            "NULL,execution TEXT NOT NULL CHECK(execution IN "
            "('RESERVED','COMPLETED','CANCELLED','INTERRUPTED')),verdict TEXT NOT NULL "
            "CHECK(verdict IN ('PENDING','PASS','FAIL','CANCELLED','UNKNOWN')),started_at TEXT NOT "
            "NULL,finished_at TEXT NOT NULL DEFAULT '',reason TEXT NOT NULL DEFAULT "
            "'',recovery_pending INTEGER NOT NULL DEFAULT 0 CHECK(recovery_pending IN(0,1)))",
            "CREATE INDEX IF NOT EXISTS history_sn_cursor ON runs(sn,id DESC)",
            "CREATE TABLE IF NOT EXISTS results(run_id TEXT PRIMARY KEY REFERENCES "
            "runs(run_id),envelope_json TEXT NOT NULL,verdict TEXT NOT NULL)",
            "CREATE TABLE IF NOT EXISTS steps(run_id TEXT NOT NULL REFERENCES "
            "results(run_id),step_index INTEGER NOT NULL,step_id TEXT NOT NULL,label TEXT NOT "
            "NULL,unit TEXT NOT NULL,min_value REAL NOT NULL,max_value REAL NOT NULL,value REAL "
            "NOT NULL,passed INTEGER NOT NULL CHECK(passed IN(0,1)),PRIMARY "
            "KEY(run_id,step_index))",
            "CREATE TABLE IF NOT EXISTS manual_resolutions("
            "run_id TEXT PRIMARY KEY REFERENCES runs(run_id),actor TEXT NOT NULL,"
            "reason TEXT NOT NULL,resolved_at TEXT NOT NULL)",
            "CREATE TABLE IF NOT EXISTS station_suspensions("
            "station_id INTEGER PRIMARY KEY CHECK(station_id BETWEEN 1 AND 4),"
            "run_id TEXT NOT NULL,actor TEXT NOT NULL,reason TEXT NOT NULL,created_at TEXT NOT "
            "NULL)",
            "CREATE TABLE IF NOT EXISTS operational_events("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,occurred_at TEXT NOT NULL,actor TEXT NOT NULL,"
            "action TEXT NOT NULL,run_id TEXT NOT NULL,station_id INTEGER NOT NULL,reason TEXT NOT "
            "NULL)",
            "CREATE INDEX IF NOT EXISTS operational_run_events ON operational_events(run_id,id)"};
        for (const auto &sql : schema)
            if (!q.exec(sql))
            {
                error = q.lastError().text();
                return false;
            }
        if (!q.exec("PRAGMA table_info(runs)"))
        {
            error = q.lastError().text();
            return false;
        }
        // 记录 runs 表是否已包含恢复占用字段。
        bool hasRecovery = false;
        while (q.next())
            if (q.value(1).toString() == "recovery_pending")
                hasRecovery = true;
        q.finish();
        if (!hasRecovery)
        {
            if (version >= 2)
            {
                error = QStringLiteral("版本2数据库缺少对账占用字段");
                return false;
            }
            if (!q.exec("ALTER TABLE runs ADD COLUMN recovery_pending INTEGER NOT NULL DEFAULT 0 "
                        "CHECK(recovery_pending IN(0,1))"))
            {
                error = q.lastError().text();
                return false;
            }
        }
        // 保存占用唯一索引的重建语句及模式版本更新命令。
        const QStringList indexes{"DROP INDEX IF EXISTS one_active_station",
                                  "DROP INDEX IF EXISTS one_active_sn",
                                  "CREATE UNIQUE INDEX one_active_station ON runs(station_id) "
                                  "WHERE execution='RESERVED' OR recovery_pending=1",
                                  "CREATE UNIQUE INDEX one_active_sn ON runs(sn) WHERE "
                                  "execution='RESERVED' OR recovery_pending=1",
                                  "PRAGMA user_version=3"};
        for (const auto &sql : indexes)
            if (!q.exec(sql))
            {
                error = q.lastError().text();
                return false;
            }
        // 取得内置配方，首次启动时发布并核对已有版本内容。
        const auto recipe = Domain::defaultRecipe();
        q.prepare("INSERT OR IGNORE INTO recipes(version,name,recipe_json,sha256,published_at) "
                  "VALUES(?,?,?,?,?)");
        q.addBindValue(recipe["version"].toString());
        q.addBindValue(recipe["name"].toString());
        q.addBindValue(json(recipe));
        q.addBindValue(Domain::recipeHash(recipe));
        q.addBindValue(now());
        if (!exec(q, &error))
            return false;
        q.prepare("SELECT sha256 FROM recipes WHERE version=?");
        q.addBindValue(recipe["version"].toString());
        if (!exec(q, &error) || !q.next() || q.value(0).toString() != Domain::recipeHash(recipe))
        {
            if (error.isEmpty())
                error = QStringLiteral("内置配方版本存在不同内容，拒绝覆盖");
            return false;
        }
        q.finish();
        q.prepare("UPDATE runs SET "
                  "execution='INTERRUPTED',verdict='UNKNOWN',finished_at=?,reason=?,recovery_"
                  "pending=1 WHERE execution='RESERVED'");
        q.addBindValue(now());
        q.addBindValue(QStringLiteral("程序重新启动；原测试需要与工位对账，未自动重发动作"));
        if (!exec(q, &error))
            return false;
        q.finish();
        if (!q.exec("SELECT request_json FROM runs WHERE recovery_pending=1 ORDER BY id"))
        {
            error = q.lastError().text();
            return false;
        }
        while (q.next())
        {
            // 解析当前待恢复记录的完整测试请求。
            const auto request = parse(q.value(0));
            if (!Domain::validateRun(request, &error))
                return false;
            recovery.append(request);
        }
        q.finish();
        if (!m_db.commit())
        {
            error = m_db.lastError().text();
            return false;
        }
        return true;
    };
    if (!initializeSchema())
    {
        m_db.rollback();
        shutdown();
        emit initialized(false, error);
        return;
    }
    m_ready = true;
    // 将人工结算编号和停用状态交给引擎，先恢复隔离再连接设备。
    QJsonArray closedRuns, suspendedStations;
    // 将查询限制在独立作用域内，失败清理连接时不再有查询句柄。
    const bool safetyLoaded = [&]() -> bool
    {
        // 查询重启后必须继续拒绝的人工结算运行。
        QSqlQuery closed(m_db);
        if (!closed.exec("SELECT run_id FROM manual_resolutions ORDER BY resolved_at"))
        {
            error = closed.lastError().text();
            return false;
        }
        while (closed.next())
            closedRuns.append(QJsonObject{{"runId", closed.value(0).toString()}});
        if (closed.lastError().isValid())
        {
            error = closed.lastError().text();
            return false;
        }
        closed.finish();
        // 查询重启后仍须停用的工位。
        QSqlQuery suspended(m_db);
        if (!suspended.exec("SELECT station_id,run_id,reason FROM station_suspensions"))
        {
            error = suspended.lastError().text();
            return false;
        }
        while (suspended.next())
            suspendedStations.append(QJsonObject{{"stationId", suspended.value(0).toInt()},
                                                 {"runId", suspended.value(1).toString()},
                                                 {"reason", suspended.value(2).toString()}});
        if (suspended.lastError().isValid())
        {
            error = suspended.lastError().text();
            return false;
        }
        return true;
    }();
    if (!safetyLoaded)
    {
        shutdown();
        emit initialized(false, error);
        return;
    }
    emit safetyStateReady(closedRuns, suspendedStations);
    emit recoverableRuns(recovery);
    emit initialized(true, {});
}

void Repository::listRecipes()
{
    m_recipes->listRecipes();
}

void Repository::publishRecipe(const QJsonObject &recipe)
{
    m_recipes->publishRecipe(recipe);
}

void Repository::reserveRun(const QJsonObject &request)
{
    m_runs->reserveRun(request);
}

void Repository::saveResult(const QJsonObject &result)
{
    m_runs->saveResult(result);
}

void Repository::markInterrupted(const QString &id, const QString &reason)
{
    m_runs->markInterrupted(id, reason);
}

void Repository::queryHistory(const QString &snFilter, int beforeId)
{
    m_history->queryHistory(snFilter, beforeId);
}

void Repository::queryFilteredHistory(const HistoryFilter &filter, int beforeId, quint64 requestId)
{
    m_history->queryFilteredHistory(filter, beforeId, requestId);
}

void Repository::exportFilteredCsv(const HistoryFilter &filter, const QString &path)
{
    m_history->exportFilteredCsv(filter, path);
}

void Repository::queryMaintenance()
{
    m_maintenance->queryMaintenance();
}

void Repository::resolveManually(int stationId, const QString &runId, const QString &actor,
                                 const QString &reason, bool confirmedStopped)
{
    m_maintenance->resolveManually(stationId, runId, actor, reason, confirmedStopped);
}

void Repository::resumeStation(int stationId, const QString &actor, const QString &reason)
{
    m_maintenance->resumeStation(stationId, actor, reason);
}

void Repository::recordTimeout(const QString &runId, int stationId, const QString &reason)
{
    m_maintenance->recordTimeout(runId, stationId, reason);
}

void Repository::recordStationSuspension(int stationId, const QString &runId, const QString &reason)
{
    m_maintenance->recordStationSuspension(stationId, runId, reason);
}

void Repository::recordAudit(const QString &actor, const QString &action, const QString &runId,
                             int stationId, const QString &reason)
{
    m_maintenance->recordAudit(actor, action, runId, stationId, reason);
}

void Repository::shutdown()
{
    if (!checkThread())
        return;
    m_ready = false;
    if (m_db.isValid())
    {
        m_db.close();
        m_db = QSqlDatabase();
    }
    if (!m_connectionName.isEmpty())
    {
        QSqlDatabase::removeDatabase(m_connectionName);
        m_connectionName.clear();
    }
}
