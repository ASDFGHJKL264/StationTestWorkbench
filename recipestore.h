#pragma once
#include "databasestore.h"
#include <QJsonArray>

// 只负责已发布配方的读取、版本核对和发布事务。
class RecipeStore final : public DatabaseStore
{
    Q_OBJECT
  public:
    // 复用数据库线程的唯一连接，由 Repository 管理生命周期。
    RecipeStore(QSqlDatabase &database, const bool &ready, QObject *parent);
    // 读取全部已发布配方，供界面选择和预览。
    void listRecipes();
    // 发布 recipe 新版本，相同版本仅允许相同内容。
    void publishRecipe(const QJsonObject &recipe);
  signals:
    // 回报可用的 recipes 已发布配方列表。
    void recipesReady(const QJsonArray &recipes);
    // 回报 recipe 已实际提交或发布失败，error 保留可显示的失败原因。
    void recipePublishFinished(const QJsonObject &recipe, bool ok, const QString &error);
    // 发布 message 数据库操作错误，供控制器记录日志。
    void operationError(const QString &message);
};
