#include "recipestore.h"
#include "domain.h"
#include <QSqlError>
#include <QSqlQuery>

using namespace StoreSql;

RecipeStore::RecipeStore(QSqlDatabase &database, const bool &ready, QObject *parent)
    : DatabaseStore(database, ready, parent)
{
}

void RecipeStore::listRecipes()
{
    if (!checkThread())
        return;
    // 保存读取已发布配方失败的具体原因。
    QString error;
    if (!ready(&error))
    {
        emit operationError(error);
        return;
    }
    // 查询全部已发布配方，按发布时间和版本排序。
    QSqlQuery q(m_db);
    q.prepare("SELECT recipe_json FROM recipes ORDER BY published_at,version");
    if (!exec(q, &error))
    {
        emit operationError(error);
        return;
    }
    // 收集提供给界面和引擎的完整配方对象。
    QJsonArray rows;
    while (q.next())
        rows.append(parse(q.value(0)));
    if (q.lastError().isValid())
    {
        emit operationError(q.lastError().text());
        return;
    }
    emit recipesReady(rows);
}

void RecipeStore::publishRecipe(const QJsonObject &recipe)
{
    // 保存配方校验、版本冲突或事务失败的原因。
    QString error;
    if (!checkThread())
    {
        error = QStringLiteral("配方发布必须在数据库所属线程执行");
        emit operationError(error);
        emit recipePublishFinished(recipe, false, error);
        return;
    }
    if (!ready(&error) || !Domain::validateRecipe(recipe, &error) || !begin(&error))
    {
        emit operationError(error);
        emit recipePublishFinished(recipe, false, error);
        return;
    }
    // 记录配方内容核对或新版本插入是否成功。
    bool ok = false;
    {
        // 读取同版本的已有摘要，确保发布版本不可原地更改。
        QSqlQuery existing(m_db);
        existing.prepare("SELECT sha256 FROM recipes WHERE version=?");
        existing.addBindValue(recipe["version"].toString());
        if (exec(existing, &error))
        {
            if (existing.next())
            {
                ok = existing.value(0).toString() == Domain::recipeHash(recipe);
                if (!ok)
                    error = QStringLiteral("已发布配方版本不可修改；请使用新的版本号");
            }
            else
            {
                existing.finish();
                // 插入尚未发布过的新配方版本及内容摘要。
                QSqlQuery q(m_db);
                q.prepare("INSERT INTO recipes(version,name,recipe_json,sha256,published_at) "
                          "VALUES(?,?,?,?,?)");
                q.addBindValue(recipe["version"].toString());
                q.addBindValue(recipe["name"].toString());
                q.addBindValue(json(recipe));
                q.addBindValue(Domain::recipeHash(recipe));
                q.addBindValue(now());
                ok = exec(q, &error);
            }
        }
    }
    if (ok)
        ok = commit(&error);
    else
        m_db.rollback();
    if (!ok)
        emit operationError(error);
    emit recipePublishFinished(recipe, ok, error);
}
