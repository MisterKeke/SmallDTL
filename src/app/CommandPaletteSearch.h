#pragma once

#include <QStringList>
#include <QVariantMap>
#include <QVector>

class CommandPaletteSearch final
{
public:
    static QVector<QVariantMap> collectLocalItems(const QString &databasePath, QString *error);
    static QVector<QVariantMap> rank(const QString &query, QVector<QVariantMap> candidates,
                                     const QStringList &recentKeys);
    static int score(const QString &query, const QString &name,
                     const QString &searchableText, int recentRank);
};
