#include "UnitTests.h"
#include <atomic>



void UnitTests::unicodeScreenshotMigrationMergesTagsAndSourceLinks()
{
    const QString databasePath = QDir(AppDataPaths::root()).filePath(QStringLiteral("screenshots.db"));
    const QString upper = QDir(AppDataPaths::root()).filePath(QStringLiteral("Ä.png"));
    const QString lower = QDir(AppDataPaths::root()).filePath(QStringLiteral("ä.png"));
    const QString child = QDir(AppDataPaths::root()).filePath(QStringLiteral("edited.png"));
    QImage image(8, 8, QImage::Format_ARGB32); image.fill(Qt::cyan);
    QVERIFY(image.save(upper));
    { ApplicationDatabase database(databasePath); QVERIFY(database.initialize()); }
    const QString connection = QStringLiteral("unicode-schema-six-fixture");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        database.setDatabaseName(databasePath); QVERIFY(database.open());
        QSqlQuery query(database);
        QVERIFY(query.exec(QStringLiteral("DROP TABLE file_shelf_collection_items")));
        QVERIFY(query.exec(QStringLiteral("DROP TABLE file_shelf_collections")));
        QVERIFY(query.exec(QStringLiteral("ALTER TABLE file_shelf DROP COLUMN favorite")));
        QVERIFY(query.exec(QStringLiteral("DROP INDEX screenshots_path_key_idx")));
        QVERIFY(query.exec(QStringLiteral("ALTER TABLE screenshots DROP COLUMN path_key")));
        QVERIFY(query.exec(QStringLiteral("PRAGMA user_version=6")));
        for (const auto &entry : QVector<QPair<QString, QString>>{{QStringLiteral("first"), upper}, {QStringLiteral("duplicate"), lower}, {QStringLiteral("child"), child}}) {
            query.prepare(QStringLiteral("INSERT INTO screenshots(id,path) VALUES(?,?)"));
            query.addBindValue(entry.first); query.addBindValue(entry.second); QVERIFY(query.exec());
        }
        QVERIFY(query.exec(QStringLiteral("UPDATE screenshots SET source_screenshot_id='duplicate' WHERE id='child'")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO tags(id,name) VALUES('a','First tag'),('b','Second tag')")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO screenshot_tags(screenshot_id,tag_id) VALUES('first','a'),('duplicate','b')")));
        database.close();
    }
    QSqlDatabase::removeDatabase(connection);
    {
        ApplicationDatabase database(databasePath);
        QVERIFY2(database.initialize(), qPrintable(database.lastError()));
        QCOMPARE(database.screenshots().size(), 2);
        QCOMPARE(database.screenshotIdForPath(upper), QStringLiteral("first"));
        QCOMPARE(database.screenshotIdForPath(lower), QStringLiteral("first"));
        QCOMPARE(database.screenshotById(QStringLiteral("first")).tags, QStringList({QStringLiteral("First tag"), QStringLiteral("Second tag")}));
        QCOMPARE(database.screenshotById(QStringLiteral("child")).sourceScreenshotId, QStringLiteral("first"));
        QString duplicateId;
        QVERIFY(database.addScreenshot(lower, image.size(), QFileInfo(upper).size(), QStringLiteral("test"), &duplicateId));
        QCOMPARE(duplicateId, QStringLiteral("first"));
        ScreenshotRecord removed;
        QVERIFY(database.removeScreenshot(duplicateId, &removed));
        QVERIFY(database.restoreScreenshot(removed));
        QCOMPARE(database.screenshotIdForPath(lower), QStringLiteral("first"));
    }
    ApplicationDatabase restarted(databasePath); QVERIFY(restarted.initialize());
    QCOMPARE(restarted.screenshots().size(), 2);
    QCOMPARE(QImage(upper).pixelColor(0, 0), QColor(Qt::cyan));
}
