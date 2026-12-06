#include "ApplicationDatabase.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString timestampForPath(const QFileInfo &file)
{
    const QDateTime modified = file.exists() ? file.lastModified() : QDateTime();
    return modified.isValid() ? modified.toUTC().toString(Qt::ISODateWithMs) : QStringLiteral("");
}
}

bool ApplicationDatabase::migrateSchema()
{
    QSqlQuery versionQuery(*m_database);
    if (!versionQuery.exec(QStringLiteral("PRAGMA user_version")) || !versionQuery.next())
        return transactionError(QStringLiteral("Could not read screenshot database schema version"), versionQuery.lastError().text());
    int version = versionQuery.value(0).toInt();
    if (version > 8)
        return transactionError(QStringLiteral("Screenshot database was created by a newer SmallDTL version"));

    while (version < 8) {
        if (!m_database->transaction())
            return transactionError(QStringLiteral("Could not start screenshot database migration"), m_database->lastError().text());
        QSqlQuery query(*m_database);
        bool ok = true;
        if (version == 0) {
            ok = query.exec(QStringLiteral("CREATE TABLE screenshots ("
                                           "id TEXT PRIMARY KEY NOT NULL,"
                                           "path TEXT NOT NULL COLLATE NOCASE UNIQUE,"
                                           "captured_at TEXT NOT NULL DEFAULT '',"
                                           "width INTEGER NOT NULL DEFAULT 0 CHECK(width >= 0),"
                                           "height INTEGER NOT NULL DEFAULT 0 CHECK(height >= 0),"
                                           "size_bytes INTEGER NOT NULL DEFAULT 0 CHECK(size_bytes >= 0),"
                                           "source TEXT NOT NULL DEFAULT ''"
                                           ")")) &&
                 query.exec(QStringLiteral("CREATE TABLE tags ("
                                           "id TEXT PRIMARY KEY NOT NULL,"
                                           "name TEXT NOT NULL COLLATE NOCASE UNIQUE"
                                           ")")) &&
                 query.exec(QStringLiteral("CREATE TABLE screenshot_tags ("
                                           "screenshot_id TEXT NOT NULL REFERENCES screenshots(id) ON DELETE CASCADE,"
                                           "tag_id TEXT NOT NULL REFERENCES tags(id) ON DELETE CASCADE,"
                                           "PRIMARY KEY(screenshot_id, tag_id)"
                                           ")")) &&
                 query.exec(QStringLiteral("CREATE TABLE migration_state (key TEXT PRIMARY KEY NOT NULL, value TEXT NOT NULL)")) &&
                 query.exec(QStringLiteral("PRAGMA user_version = 1"));
            if (ok)
                version = 1;
        } else if (version == 1) {
            ok = query.exec(QStringLiteral("CREATE INDEX screenshots_captured_at_idx ON screenshots(captured_at DESC)")) &&
                 query.exec(QStringLiteral("CREATE INDEX screenshot_tags_tag_idx ON screenshot_tags(tag_id, screenshot_id)")) &&
                 query.exec(QStringLiteral("PRAGMA user_version = 2"));
            if (ok)
                version = 2;
        } else if (version == 2) {
            ok = query.exec(QStringLiteral("ALTER TABLE screenshots ADD COLUMN source_screenshot_id TEXT "
                                           "REFERENCES screenshots(id) ON DELETE SET NULL")) &&
                 query.exec(QStringLiteral("PRAGMA user_version = 3"));
            if (ok)
                version = 3;
        } else if (version == 3) {
            ok = query.exec(QStringLiteral("ALTER TABLE screenshots ADD COLUMN capture_profile_id TEXT NOT NULL DEFAULT ''")) &&
                 query.exec(QStringLiteral("PRAGMA user_version = 4"));
            if (ok)
                version = 4;
        } else if (version == 4) {
            ok = query.exec(QStringLiteral("CREATE TABLE clipboard_history ("
                                           "id TEXT PRIMARY KEY NOT NULL,"
                                           "content_type TEXT NOT NULL CHECK(content_type IN ('text','image','files')),"
                                           "captured_at TEXT NOT NULL,"
                                           "fingerprint TEXT NOT NULL UNIQUE,"
                                           "text_content TEXT NOT NULL DEFAULT '',"
                                           "file_urls TEXT NOT NULL DEFAULT '[]',"
                                           "payload_path TEXT NOT NULL DEFAULT '',"
                                           "size_bytes INTEGER NOT NULL DEFAULT 0 CHECK(size_bytes >= 0),"
                                           "width INTEGER NOT NULL DEFAULT 0 CHECK(width >= 0),"
                                           "height INTEGER NOT NULL DEFAULT 0 CHECK(height >= 0),"
                                           "pinned INTEGER NOT NULL DEFAULT 0 CHECK(pinned IN (0,1))"
                                           ")")) &&
                 query.exec(QStringLiteral("CREATE INDEX clipboard_history_captured_at_idx ON clipboard_history(captured_at DESC)")) &&
                 query.exec(QStringLiteral("PRAGMA user_version = 5"));
            if (ok)
                version = 5;
        } else if (version == 5) {
            ok = query.exec(QStringLiteral("CREATE TABLE file_shelf ("
                                           "id TEXT PRIMARY KEY NOT NULL,"
                                           "path TEXT NOT NULL,"
                                           "path_key TEXT NOT NULL UNIQUE,"
                                           "added_at TEXT NOT NULL,"
                                           "display_name TEXT NOT NULL,"
                                           "source_folder TEXT NOT NULL,"
                                           "item_type TEXT NOT NULL CHECK(item_type IN ('file','folder')),"
                                           "size_bytes INTEGER NOT NULL DEFAULT 0 CHECK(size_bytes >= 0)"
                                           ")")) &&
                 query.exec(QStringLiteral("CREATE INDEX file_shelf_added_at_idx ON file_shelf(added_at DESC)")) &&
                 query.exec(QStringLiteral("PRAGMA user_version = 6"));
            if (ok)
                version = 6;
        } else if (version == 6) {
            ok = query.exec(QStringLiteral("ALTER TABLE screenshots ADD COLUMN path_key TEXT NOT NULL DEFAULT ''"));
            QVector<QPair<QString, QString>> paths;
            if (ok) ok = query.exec(QStringLiteral("SELECT id,path FROM screenshots ORDER BY rowid"));
            while (ok && query.next()) paths.append({query.value(0).toString(), query.value(1).toString()});
            query.finish();
            QHash<QString, QString> canonicalIds;
            for (const auto &entry : paths) {
                if (!ok) break;
                const QString key = normalizedPathKey(entry.second);
                const QString canonical = canonicalIds.value(key);
                if (!canonical.isEmpty()) {
                    // Keep the earliest ID, union tags, and redirect edited-copy links.
                    query.prepare(QStringLiteral("INSERT OR IGNORE INTO screenshot_tags(screenshot_id,tag_id) SELECT ?,tag_id FROM screenshot_tags WHERE screenshot_id=?"));
                    query.addBindValue(canonical); query.addBindValue(entry.first);
                    ok = query.exec();
                    if (ok) {
                        query.prepare(QStringLiteral("UPDATE screenshots SET source_screenshot_id=CASE WHEN id=? THEN NULL ELSE ? END WHERE source_screenshot_id=?"));
                        query.addBindValue(canonical); query.addBindValue(canonical); query.addBindValue(entry.first);
                        ok = query.exec();
                    }
                    if (ok) {
                        query.prepare(QStringLiteral("DELETE FROM screenshots WHERE id=?"));
                        query.addBindValue(entry.first); ok = query.exec();
                    }
                } else {
                    canonicalIds.insert(key, entry.first);
                    query.prepare(QStringLiteral("UPDATE screenshots SET path_key=? WHERE id=?"));
                    query.addBindValue(key); query.addBindValue(entry.first); ok = query.exec();
                }
            }
            if (ok) ok = query.exec(QStringLiteral("CREATE UNIQUE INDEX screenshots_path_key_idx ON screenshots(path_key)")) &&
                         query.exec(QStringLiteral("PRAGMA user_version = 7"));
            if (ok) version = 7;
        } else if (version == 7) {
            ok = query.exec(QStringLiteral("ALTER TABLE file_shelf ADD COLUMN favorite INTEGER NOT NULL DEFAULT 0 CHECK(favorite IN (0,1))")) &&
                 query.exec(QStringLiteral("CREATE TABLE file_shelf_collections ("
                                           "id TEXT PRIMARY KEY NOT NULL,"
                                           "name TEXT NOT NULL COLLATE NOCASE UNIQUE,"
                                           "favorite INTEGER NOT NULL DEFAULT 0 CHECK(favorite IN (0,1)),"
                                           "last_used_at TEXT NOT NULL DEFAULT ''"
                                           ")")) &&
                 query.exec(QStringLiteral("CREATE TABLE file_shelf_collection_items ("
                                           "entry_id TEXT NOT NULL REFERENCES file_shelf(id) ON DELETE CASCADE,"
                                           "collection_id TEXT NOT NULL REFERENCES file_shelf_collections(id) ON DELETE CASCADE,"
                                           "PRIMARY KEY(entry_id, collection_id)"
                                           ")")) &&
                 query.exec(QStringLiteral("CREATE INDEX file_shelf_collection_items_collection_idx ON file_shelf_collection_items(collection_id, entry_id)")) &&
                 query.exec(QStringLiteral("PRAGMA user_version = 8"));
            if (ok)
                version = 8;
        }
        if (!ok) {
            const QString detail = query.lastError().text();
            m_database->rollback();
            return transactionError(QStringLiteral("Screenshot database migration failed"), detail);
        }
        if (!m_database->commit()) {
            const QString detail = m_database->lastError().text();
            m_database->rollback();
            return transactionError(QStringLiteral("Could not commit screenshot database migration"), detail);
        }
    }
    return true;
}

bool ApplicationDatabase::importLegacyIndex(const QString &legacyIndexPath)
{
    if (legacyIndexPath.isEmpty() || !QFileInfo::exists(legacyIndexPath))
        return true;

    QSqlQuery marker(*m_database);
    marker.prepare(QStringLiteral("SELECT value FROM migration_state WHERE key = ?"));
    marker.addBindValue(QStringLiteral("screenshot-index-json-v1"));
    if (!marker.exec())
        return transactionError(QStringLiteral("Could not inspect legacy screenshot migration state"), marker.lastError().text());
    if (marker.next())
        return true;

    QFile file(legacyIndexPath);
    if (!file.open(QIODevice::ReadOnly))
        return transactionError(QStringLiteral("Could not read legacy screenshot index; it was preserved"), file.errorString());
    const QByteArray original = file.readAll();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(original, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject() ||
        document.object().value(QStringLiteral("schemaVersion")).toInt() != 1 ||
        !document.object().value(QStringLiteral("paths")).isArray()) {
        return transactionError(QStringLiteral("Legacy screenshot index is invalid; it was preserved"), parseError.errorString());
    }
    const QJsonArray paths = document.object().value(QStringLiteral("paths")).toArray();
    for (const QJsonValue &value : paths) {
        if (!value.isString())
            return transactionError(QStringLiteral("Legacy screenshot index contains a non-string path; it was preserved"));
    }

    if (!m_database->transaction())
        return transactionError(QStringLiteral("Could not start legacy screenshot import"), m_database->lastError().text());
    for (const QJsonValue &value : paths) {
        const QString rawPath = value.toString();
        if (rawPath.isEmpty())
            continue;
        const QString path = normalizedPath(rawPath);
        QSqlQuery existing(*m_database);
        existing.prepare(QStringLiteral("SELECT 1 FROM screenshots WHERE path_key=?"));
        existing.addBindValue(normalizedPathKey(path));
        if (!existing.exec()) {
            const QString detail = existing.lastError().text();
            m_database->rollback();
            return transactionError(QStringLiteral("Could not check a legacy screenshot entry; the original index was preserved"), detail);
        }
        if (existing.next())
            continue;
        const QFileInfo fileInfo(path);
        QImageReader reader(path);
        const QSize dimensions = fileInfo.exists() && fileInfo.isFile() ? reader.size() : QSize();
        QSqlQuery insert(*m_database);
        insert.prepare(QStringLiteral("INSERT INTO screenshots"
                                      "(id, path, captured_at, width, height, size_bytes, source, path_key)"
                                      " VALUES(?, ?, ?, ?, ?, ?, ?, ?)"));
        insert.bindValue(0, newId());
        insert.bindValue(1, path);
        insert.bindValue(2, timestampForPath(fileInfo));
        insert.bindValue(3, qMax(0, dimensions.width()));
        insert.bindValue(4, qMax(0, dimensions.height()));
        insert.bindValue(5, fileInfo.exists() && fileInfo.isFile() ? fileInfo.size() : 0);
        insert.bindValue(6, QStringLiteral("legacy-index"));
        insert.bindValue(7, normalizedPathKey(path));
        if (!insert.exec()) {
            const QString detail = insert.lastError().text();
            m_database->rollback();
            return transactionError(QStringLiteral("Could not import a legacy screenshot entry; the original index was preserved"), detail);
        }
    }
    QSqlQuery saveMarker(*m_database);
    saveMarker.prepare(QStringLiteral("INSERT INTO migration_state(key, value) VALUES(?, ?)"));
    saveMarker.addBindValue(QStringLiteral("screenshot-index-json-v1"));
    saveMarker.addBindValue(QString::number(paths.size()));
    if (!saveMarker.exec() || !m_database->commit()) {
        const QString detail = saveMarker.lastError().text().isEmpty() ? m_database->lastError().text() : saveMarker.lastError().text();
        m_database->rollback();
        return transactionError(QStringLiteral("Could not commit legacy screenshot import; it will be retried"), detail);
    }
    return true;
}

