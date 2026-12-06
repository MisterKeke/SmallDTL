#include "CommandPaletteSearch.h"

#include "../storage/ApplicationDatabase.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <limits>
#include <utility>

namespace {
constexpr int MaximumResults = 50;

QString resultKey(const QString &type, const QString &id)
{
    return type + QLatin1Char(':') + id;
}

QVariantMap makeCandidate(const QString &type, const QString &id, const QString &name,
                          const QString &detail, const QString &action, const QString &scope,
                          const QString &path, bool available, const QString &reason,
                          bool missing, const QString &searchable)
{
    return {{QStringLiteral("type"), type}, {QStringLiteral("id"), id},
            {QStringLiteral("name"), name}, {QStringLiteral("detail"), detail},
            {QStringLiteral("action"), action}, {QStringLiteral("scope"), scope},
            {QStringLiteral("path"), path}, {QStringLiteral("available"), available},
            {QStringLiteral("reason"), reason}, {QStringLiteral("missing"), missing},
            {QStringLiteral("_searchable"), searchable}};
}
}

QVector<QVariantMap> CommandPaletteSearch::collectLocalItems(const QString &databasePath,
                                                              QString *error)
{
    QVector<QVariantMap> candidates;
    if (error)
        error->clear();
    if (databasePath.isEmpty())
        return candidates;

    ApplicationDatabase database(databasePath);
    if (!database.initialize()) {
        if (error)
            *error = QStringLiteral("Search could not read local items: %1").arg(database.lastError());
        return candidates;
    }

    const QVector<FileShelfCollection> collections = database.fileShelfCollections();
    QHash<QString, QString> collectionNames;
    for (const FileShelfCollection &collection : collections)
        collectionNames.insert(collection.id, collection.name);

    for (const ScreenshotRecord &record : database.screenshots()) {
        const QFileInfo file(record.path);
        const bool available = file.exists() && file.isFile();
        const QString name = file.fileName();
        const QString tags = record.tags.join(QStringLiteral(" "));
        const QString reason = available ? QString() : QStringLiteral("Screenshot file is missing");
        const QString detail = record.path + (tags.isEmpty() ? QString() : QStringLiteral(" · ") + tags);
        candidates.append(makeCandidate(QStringLiteral("screenshot"), record.id, name, detail,
                                        available ? QStringLiteral("Preview or edit") : QStringLiteral("Missing"),
                                        QStringLiteral("Screenshot"), record.path, available, reason,
                                        !available, name + QLatin1Char(' ') + record.path + QLatin1Char(' ') + tags));
    }

    for (const FileShelfRecord &record : database.fileShelfEntries()) {
        const QFileInfo file(record.path);
        const bool folder = record.itemType == QStringLiteral("folder");
        const bool available = file.exists() && (folder ? file.isDir() : file.isFile());
        QStringList names;
        for (const QString &collectionId : record.collectionIds)
            if (collectionNames.contains(collectionId))
                names.append(collectionNames.value(collectionId));
        const QString collectionText = names.join(QStringLiteral(", "));
        const QString name = record.displayName.isEmpty() ? file.fileName() : record.displayName;
        const QString reason = available ? QString() : QStringLiteral("Shelf reference is missing");
        const QString scope = collectionText.isEmpty() ? QStringLiteral("Uncollected") : collectionText;
        const QString detail = record.path + QStringLiteral(" · ") + scope +
                               (record.favorite ? QStringLiteral(" · Favorite") : QString());
        candidates.append(makeCandidate(QStringLiteral("shelf"), record.id, name, detail,
                                        available ? QStringLiteral("Open reference") : QStringLiteral("Missing"),
                                        scope, record.path, available, reason, !available,
                                        name + QLatin1Char(' ') + record.path + QLatin1Char(' ') + scope));
    }
    return candidates;
}

int CommandPaletteSearch::score(const QString &query, const QString &name,
                                const QString &searchableText, int recentRank)
{
    const QString foldedQuery = query.trimmed().toCaseFolded();
    if (foldedQuery.isEmpty())
        return recentRank < 0 ? 0 : 100000 - recentRank;
    const QString foldedName = name.toCaseFolded();
    const QString foldedSearchable = searchableText.toCaseFolded();
    const QStringList tokens = foldedQuery.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    for (const QString &token : tokens)
        if (!foldedSearchable.contains(token))
            return -1;

    int value = 800;
    if (foldedName == foldedQuery)
        value = 10000;
    else if (foldedName.startsWith(foldedQuery))
        value = 8000;
    else {
        bool wordPrefix = false;
        for (const QString &token : foldedName.split(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N}]+")), Qt::SkipEmptyParts))
            if (token.startsWith(foldedQuery)) { wordPrefix = true; break; }
        if (wordPrefix)
            value = 6000;
        else if (foldedName.contains(foldedQuery))
            value = 4000;
        else if (foldedSearchable.contains(foldedQuery))
            value = 1200;
    }
    if (recentRank >= 0)
        value += qMax(0, 200 - recentRank * 5);
    return value;
}

QVector<QVariantMap> CommandPaletteSearch::rank(const QString &query,
                                                QVector<QVariantMap> candidates,
                                                const QStringList &recentKeys)
{
    const QString foldedQuery = query.trimmed().toCaseFolded();
    struct Ranked { int score; int recent; QString name; QVariantMap item; };
    QVector<Ranked> ranked;
    ranked.reserve(candidates.size());
    for (QVariantMap item : candidates) {
        const QString type = item.value(QStringLiteral("type")).toString();
        const QString id = item.value(QStringLiteral("id")).toString();
        const QString name = item.value(QStringLiteral("name")).toString();
        const QString searchable = item.value(QStringLiteral("_searchable")).toString();
        const int recent = recentKeys.indexOf(resultKey(type, id));
        const int candidateScore = score(foldedQuery, name, searchable, recent);
        if (candidateScore < 0)
            continue;
        ranked.append({candidateScore, recent < 0 ? std::numeric_limits<int>::max() : recent,
                       name.toCaseFolded(), std::move(item)});
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked &a, const Ranked &b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.recent != b.recent) return a.recent < b.recent;
        if (a.name != b.name) return a.name < b.name;
        return a.item.value(QStringLiteral("id")).toString() < b.item.value(QStringLiteral("id")).toString();
    });
    const int count = qMin(MaximumResults, ranked.size());
    QVector<QVariantMap> results;
    results.reserve(count);
    for (int i = 0; i < count; ++i) {
        QVariantMap item = std::move(ranked[i].item);
        item.remove(QStringLiteral("_searchable"));
        results.append(std::move(item));
    }
    return results;
}
