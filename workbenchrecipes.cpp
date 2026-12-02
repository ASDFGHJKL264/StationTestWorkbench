#include "workbenchcontroller.h"
#include "repository.h"
#include <QTimer>
#include <QFile>
#include <QJsonDocument>
#include <QDir>
#include <QDateTime>
#include <QUuid>
#include <QCoreApplication>
#include <QEvent>

// 连接配方列表和发布结果的后台回报。
void WorkbenchController::initializeRecipeConnections()
{
    // 将 recipes 配方列表缓存并通知界面更新选择。
    connect(m_repository, &Repository::recipesReady, this,
            [this](const QJsonArray &recipes)
            {
                m_recipes = recipes;
                emit recipesReady(recipes);
            });
    connect(m_repository, &Repository::recipePublishFinished, this,
            &WorkbenchController::recipePublishFinished);
}

void WorkbenchController::requestRecipes()
{
    if (m_ready && !m_stopping)
        QMetaObject::invokeMethod(m_repository, &Repository::listRecipes);
}
void WorkbenchController::publishRecipe(const QJsonObject &recipe)
{
    if (!m_ready || m_stopping)
    {
        emit recipePublishFinished(recipe, false,
                                   m_stopping ? QStringLiteral("后台已停止，无法发布配方")
                                              : QStringLiteral("后台尚未就绪，无法发布配方"));
        return;
    }
    // 捕获 r 存储对象和 recipe 配方副本，发布后重新读取可选列表。
    QMetaObject::invokeMethod(m_repository,
                              [r = m_repository, recipe]
                              {
                                  r->publishRecipe(recipe);
                                  r->listRecipes();
                              });
}
