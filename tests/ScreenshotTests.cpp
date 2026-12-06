#include "UnitTests.h"
#include "../src/screenshots/ScreenshotSaveService.h"

void UnitTests::screenshotSaveCapacityReservationsStayBounded()
{
    ScreenshotSaveService saves;
    constexpr qint64 mib = 1024 * 1024;
    const quint64 first = saves.reserveCapacity(200 * mib);
    const quint64 second = saves.reserveCapacity(312 * mib);
    QVERIFY(first != 0);
    QVERIFY(second != 0);
    QVERIFY(!saves.canAccept(0));

    saves.releaseCapacity(first);
    QVERIFY(saves.canAccept(200 * mib));
    const quint64 replacement = saves.reserveCapacity(200 * mib);
    QVERIFY(replacement != 0);
    QVERIFY(!saves.canAccept(1));

    saves.releaseCapacity(second);
    saves.releaseCapacity(replacement);
    QVERIFY(saves.canAccept(ScreenshotSaveService::MaximumQueuedBytes));
    QVERIFY(!saves.canAccept(ScreenshotSaveService::MaximumQueuedBytes + 1));
}

void UnitTests::screenshotFilenameCollision()
{
    QTemporaryDir directory(g_testData->filePath(QStringLiteral("screenshots-XXXXXX")));
    QVERIFY(directory.isValid());
    const QDateTime timestamp(QDate(2026, 10, 14), QTime(13, 45, 2), QTimeZone::UTC);
    const QString first = QDir(directory.path()).filePath(QStringLiteral("Screenshot_2026-10-14_13-45-02.png"));
    QFile existing(first);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.write("existing");
    existing.close();
    QCOMPARE(QFileInfo(ScreenshotNaming::uniqueFilePath(directory.path(), timestamp)).fileName(),
             QStringLiteral("Screenshot_2026-10-14_13-45-02_2.png"));
    const QString second = QDir(directory.path()).filePath(QStringLiteral("Screenshot_2026-10-14_13-45-02_2.png"));
    QCOMPARE(QFileInfo(ScreenshotNaming::uniqueFilePath(directory.path(), timestamp, {second})).fileName(),
             QStringLiteral("Screenshot_2026-10-14_13-45-02_3.png"));
}

void UnitTests::screenshotIndexMigrationIsPreservedAndRestartSafe()
{
    const QString imagePath = QDir(AppDataPaths::root()).filePath(QStringLiteral("legacy-image.png"));
    const QString missingPath = QDir(AppDataPaths::root()).filePath(QStringLiteral("legacy-missing.png"));
    QImage image(31, 17, QImage::Format_ARGB32);
    image.fill(Qt::cyan);
    QVERIFY(image.save(imagePath));
    QFile imageBeforeFile(imagePath);
    QVERIFY(imageBeforeFile.open(QIODevice::ReadOnly));
    const QByteArray imageBytes = imageBeforeFile.readAll();
    const QJsonObject indexObject{{QStringLiteral("schemaVersion"), 1},
                                  {QStringLiteral("paths"), QJsonArray{imagePath, missingPath}}};
    QCOMPARE(indexObject.value(QStringLiteral("paths")).toArray().size(), 2);
    const QByteArray indexBytes = QJsonDocument(indexObject).toJson(QJsonDocument::Indented);
    const QString indexPath = QDir(AppDataPaths::root()).filePath(QStringLiteral("screenshot-index.json"));
    QFile indexFile(indexPath);
    QVERIFY(indexFile.open(QIODevice::WriteOnly));
    QCOMPARE(indexFile.write(indexBytes), indexBytes.size());
    indexFile.close();
    const QString databasePath = QDir(AppDataPaths::root()).filePath(QStringLiteral("screenshots.db"));
    QStringList ids;
    {
        ApplicationDatabase database(databasePath);
        QVERIFY2(database.initialize(indexPath), qPrintable(database.lastError()));
        const auto records = database.screenshots();
        QStringList importedPaths;
        for (const auto &record : records)
            importedPaths.append(record.path);
        QVERIFY2(records.size() == 2, qPrintable(QStringLiteral("Imported %1; expected %2 and %3")
                                                      .arg(importedPaths.join(QStringLiteral(" | ")), imagePath, missingPath)));
        for (const auto &record : records) {
            ids.append(record.id);
            QCOMPARE(record.source, QStringLiteral("legacy-index"));
            if (record.path == imagePath) {
                QCOMPARE(record.width, 31);
                QCOMPARE(record.height, 17);
                QCOMPARE(record.sizeBytes, QFileInfo(imagePath).size());
            } else {
                QCOMPARE(record.path, missingPath);
                QVERIFY(!QFileInfo::exists(record.path));
            }
        }
    }
    QFile preserved(indexPath);
    QVERIFY(preserved.open(QIODevice::ReadOnly));
    QCOMPARE(preserved.readAll(), indexBytes);
    {
        ApplicationDatabase database(databasePath);
        QVERIFY2(database.initialize(indexPath), qPrintable(database.lastError()));
        const auto records = database.screenshots();
        QCOMPARE(records.size(), 2);
        QStringList restartedIds;
        for (const auto &record : records)
            restartedIds.append(record.id);
        std::sort(ids.begin(), ids.end());
        std::sort(restartedIds.begin(), restartedIds.end());
        QCOMPARE(restartedIds, ids);
    }
    QVERIFY(QFileInfo::exists(imagePath));
    QFile imageAfterFile(imagePath);
    QVERIFY(imageAfterFile.open(QIODevice::ReadOnly));
    QCOMPARE(imageAfterFile.readAll(), imageBytes);
}

void UnitTests::screenshotDatabaseTagsAndBulkTransactions()
{
    const QString firstPath = QDir(AppDataPaths::root()).filePath(QStringLiteral("first.png"));
    const QString secondPath = QDir(AppDataPaths::root()).filePath(QStringLiteral("second.png"));
    QImage image(20, 12, QImage::Format_ARGB32);
    image.fill(Qt::yellow);
    QVERIFY(image.save(firstPath));
    QVERIFY(image.save(secondPath));
    ApplicationDatabase database(QDir(AppDataPaths::root()).filePath(QStringLiteral("screenshots.db")));
    QVERIFY2(database.initialize(), qPrintable(database.lastError()));
    QString firstId, secondId;
    QVERIFY2(database.addScreenshot(firstPath, image.size(), QFileInfo(firstPath).size(), QStringLiteral("clipboard"), &firstId), qPrintable(database.lastError()));
    QVERIFY2(database.addScreenshot(secondPath, image.size(), QFileInfo(secondPath).size(), QStringLiteral("clipboard"), &secondId), qPrintable(database.lastError()));
    QVERIFY(!firstId.isEmpty());
    QVERIFY(!secondId.isEmpty());
    const QString topicId = database.createTag(QStringLiteral("Research"));
    QVERIFY2(!topicId.isEmpty(), qPrintable(database.lastError()));
    QVERIFY(database.createTag(QStringLiteral("research")).isEmpty());
    QVERIFY(database.setTagForScreenshots({firstId}, topicId, true));
    QCOMPARE(database.tagAssignmentState(topicId, {firstId, secondId}), 2);
    QVERIFY2(database.setTagForScreenshots({firstId, secondId, firstId}, topicId, true), qPrintable(database.lastError()));
    QCOMPARE(database.tagAssignmentState(topicId, {firstId, secondId}), 1);

    const QString rollbackTag = database.createTag(QStringLiteral("Rollback"));
    QVERIFY(!rollbackTag.isEmpty());
    QVERIFY(!database.setTagForScreenshots({firstId, QStringLiteral("missing-screenshot-id")}, rollbackTag, true));
    QCOMPARE(database.tagAssignmentState(rollbackTag, {firstId}), 0);
    QVERIFY(database.renameTag(topicId, QStringLiteral("Project")));
    auto records = database.screenshots();
    QCOMPARE(records.size(), 2);
    for (const auto &record : records)
        QCOMPARE(record.tags, QStringList{QStringLiteral("Project")});
    QVERIFY(database.setTagForScreenshots({firstId, secondId}, topicId, false));
    QCOMPARE(database.tagAssignmentState(topicId, {firstId, secondId}), 0);
    QVERIFY(database.setTagForScreenshots({firstId, secondId}, topicId, true));
    QCOMPARE(database.tagAssignmentState(topicId, {firstId, secondId}), 1);

    QString originalTimestamp;
    for (const auto &record : database.screenshots())
        if (record.id == firstId)
            originalTimestamp = record.timestamp;
    const QString renamedPath = QDir(AppDataPaths::root()).filePath(QStringLiteral("renamed.png"));
    QVERIFY(QFile::rename(firstPath, renamedPath));
    QVERIFY2(database.updateScreenshotPath(firstId, renamedPath), qPrintable(database.lastError()));
    QCOMPARE(database.screenshotIdForPath(renamedPath), firstId);
    bool preservedRename = false;
    for (const auto &record : database.screenshots()) {
        if (record.id == firstId) {
            preservedRename = true;
            QCOMPARE(record.timestamp, originalTimestamp);
            QCOMPARE(record.tags, QStringList{QStringLiteral("Project")});
        }
    }
    QVERIFY(preservedRename);
    QVERIFY(database.deleteTag(topicId));
    QVERIFY(QFileInfo::exists(renamedPath));
    QVERIFY(QFileInfo::exists(secondPath));
    records = database.screenshots();
    QCOMPARE(records.size(), 2);
    for (const auto &record : records)
        QVERIFY(record.tags.isEmpty());
    QVERIFY2(database.removeScreenshot(secondId), qPrintable(database.lastError()));
    QVERIFY(QFileInfo::exists(secondPath));
}















void UnitTests::invalidScreenshotIndexIsPreservedAndReported()
{
    const QString indexPath = QDir(AppDataPaths::root()).filePath(QStringLiteral("screenshot-index.json"));
    const QByteArray invalid = QByteArrayLiteral("{\"schemaVersion\":1,\"paths\":[");
    QFile index(indexPath);
    QVERIFY(index.open(QIODevice::WriteOnly));
    QCOMPARE(index.write(invalid), invalid.size());
    index.close();
    ApplicationDatabase database(QDir(AppDataPaths::root()).filePath(QStringLiteral("screenshots.db")));
    QVERIFY(!database.initialize(indexPath));
    QVERIFY(!database.lastError().isEmpty());
    QFile preserved(indexPath);
    QVERIFY(preserved.open(QIODevice::ReadOnly));
    QCOMPARE(preserved.readAll(), invalid);
}

void UnitTests::screenshotDestinationResolution()
{
    SettingsManager settings;
    ProfileManager profiles(&settings);
    QTemporaryDir profileDirectory(g_testData->filePath(QStringLiteral("profile-destination-XXXXXX")));
    QTemporaryDir sessionDirectory(g_testData->filePath(QStringLiteral("session-destination-XXXXXX")));
    QVERIFY(profileDirectory.isValid());
    QVERIFY(sessionDirectory.isValid());
    const QString activeId = profiles.activeProfileId();
    QVERIFY(profiles.setScreenshotDirectory(activeId, profileDirectory.path()));
    ScreenshotManager screenshots(&profiles, &settings);
    QCOMPARE(QDir::cleanPath(screenshots.destination()), QDir::cleanPath(profileDirectory.path()));
    screenshots.setDestinationOverride(sessionDirectory.path());
    QCOMPARE(QDir::cleanPath(screenshots.destination()), QDir::cleanPath(sessionDirectory.path()));
    screenshots.clearDestinationOverride();
    QCOMPARE(QDir::cleanPath(screenshots.destination()), QDir::cleanPath(profileDirectory.path()));
}

void UnitTests::screenshotShutdownCompletesPendingSaves()
{
    SettingsManager settings;ProfileManager profiles(&settings);ScreenshotManager screenshots(&profiles,&settings);
    QClipboard *clipboard=QGuiApplication::clipboard();auto previous=std::make_unique<QMimeData>();if(const auto *mime=clipboard->mimeData())for(const auto &format:mime->formats())previous->setData(format,mime->data(format));const auto restore=qScopeGuard([&]{clipboard->setMimeData(previous.release());});
    QImage image(32,32,QImage::Format_ARGB32);image.fill(Qt::yellow);clipboard->setImage(image);
    const QString first=screenshots.saveClipboardImage();const QString second=screenshots.saveClipboardImage();QVERIFY(!first.isEmpty());QVERIFY(!second.isEmpty());QVERIFY(first!=second);
    QVERIFY(screenshots.saveClipboardImage().isEmpty());
    screenshots.finishPendingSaves();QVERIFY(QFileInfo::exists(first));QVERIFY(QFileInfo::exists(second));
    QTRY_COMPARE(screenshots.gallery()->rowCount(),2);
    const QImage saved(first);QCOMPARE(saved,image);
}

void UnitTests::screenshotCommitDoesNotReplaceExistingFile()
{
    const QString path=QDir(AppDataPaths::root()).filePath(QStringLiteral("competing.png"));QFile existing(path);QVERIFY(existing.open(QIODevice::WriteOnly));existing.write("competitor");existing.close();
    QImage image(16,16,QImage::Format_ARGB32);image.fill(Qt::cyan);
    QVERIFY(!ScreenshotManager::writeImage(image,path).success);
    QVERIFY(existing.open(QIODevice::ReadOnly));QCOMPARE(existing.readAll(),QByteArrayLiteral("competitor"));
    QCOMPARE(QDir(AppDataPaths::root()).entryList({QStringLiteral(".capture-*.tmp")},QDir::Files|QDir::Hidden).size(),0);
}

void UnitTests::thumbnailCacheAndRecentLimit()
{
    const QString path=QDir(AppDataPaths::root()).filePath(QStringLiteral("image.png"));QImage image(800,600,QImage::Format_ARGB32);image.fill(Qt::green);QVERIFY(image.save(path));
    ThumbnailProvider provider;QSize size;
    const QString id=QString::fromLatin1(path.toUtf8().toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
    const QImage thumbnail=provider.requestImage(id,&size,QSize(200,150));QCOMPARE(size,QSize(200,150));QVERIFY(!thumbnail.isNull());
    const QDir cache(QDir(AppDataPaths::root()).filePath(QStringLiteral("cache/thumbnails")));const auto files=cache.entryInfoList(QDir::Files);QCOMPARE(files.size(),1);
    const auto modified=files.first().lastModified();QVERIFY(!provider.requestImage(id,&size,QSize(200,150)).isNull());QCOMPARE(cache.entryInfoList(QDir::Files).first().lastModified(),modified);
    ScreenshotGalleryModel gallery;QStringList paths;for(int i=0;i<100;++i)paths.append(QDir(AppDataPaths::root()).filePath(QStringLiteral("missing-%1.png").arg(i)));
    gallery.setDirectory(AppDataPaths::root());gallery.setManagedPaths(paths);QTRY_COMPARE(gallery.rowCount(),100);QCOMPARE(gallery.recent()->rowCount(),4);
    QVERIFY(gallery.data(gallery.index(0),ScreenshotGalleryModel::MissingRole).toBool());
}



void UnitTests::galleryAndIdleMeasurements()
{
    ScreenshotGalleryModel gallery;QStringList paths;
    QImage image(8,8,QImage::Format_RGB32);image.fill(Qt::white);
    for(int i=0;i<2000;++i){const QString path=QDir(AppDataPaths::root()).filePath(QStringLiteral("capture-%1.png").arg(i));QVERIFY(image.save(path));paths.append(path);}
    QElapsedTimer elapsed;elapsed.start();gallery.setDirectory(AppDataPaths::root());gallery.setManagedPaths(paths);
    int ticks=0;QTimer heartbeat;connect(&heartbeat,&QTimer::timeout,this,[&]{++ticks;});heartbeat.start(1);
    QTRY_COMPARE_WITH_TIMEOUT(gallery.rowCount(),2000,10000);const qint64 metadataMs=elapsed.elapsed();heartbeat.stop();QVERIFY(ticks>0);QCOMPARE(gallery.recent()->rowCount(),4);
    QJsonObject metrics{{QStringLiteral("galleryFiles"),2000},{QStringLiteral("metadataMilliseconds"),metadataMs},{QStringLiteral("eventLoopTicks"),ticks}};
#ifdef Q_OS_WIN
    QThreadPool::globalInstance()->waitForDone();
    FILETIME created,exitTime,kernelBefore,userBefore,kernelAfter,userAfter;
    QVERIFY(GetProcessTimes(GetCurrentProcess(),&created,&exitTime,&kernelBefore,&userBefore));QElapsedTimer idle;idle.start();QTest::qWait(2000);const qint64 idleMs=idle.elapsed();
    QVERIFY(GetProcessTimes(GetCurrentProcess(),&created,&exitTime,&kernelAfter,&userAfter));
    auto time=[](FILETIME value){return (quint64(value.dwHighDateTime)<<32)|value.dwLowDateTime;};
    const double cpuMs=double(time(kernelAfter)+time(userAfter)-time(kernelBefore)-time(userBefore))/10000.0;
    PROCESS_MEMORY_COUNTERS memory{};memory.cb=sizeof(memory);QVERIFY(GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory)));
    metrics.insert(QStringLiteral("idleWallMilliseconds"),idleMs);metrics.insert(QStringLiteral("idleCpuMilliseconds"),cpuMs);metrics.insert(QStringLiteral("idleOneCoreCpuPercent"),100.0*cpuMs/idleMs);metrics.insert(QStringLiteral("workingSetMiB"),double(memory.WorkingSetSize)/1048576);metrics.insert(QStringLiteral("peakWorkingSetMiB"),double(memory.PeakWorkingSetSize)/1048576);
#endif
    QFile output(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("performance-results.json")));QVERIFY(output.open(QIODevice::WriteOnly));output.write(QJsonDocument(metrics).toJson());
}
