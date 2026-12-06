#include "UnitTests.h"

void UnitTests::fileShelfPreviewsBatchFilenameCollisions()
{
    QTemporaryDir workspace(g_testData->filePath(QStringLiteral("shelf-batch-conflicts-XXXXXX")));
    QVERIFY(workspace.isValid());
    const QString firstFolder = QDir(workspace.path()).filePath(QStringLiteral("a"));
    const QString secondFolder = QDir(workspace.path()).filePath(QStringLiteral("b"));
    const QString destination = QDir(workspace.path()).filePath(QStringLiteral("destination"));
    QVERIFY(QDir().mkpath(firstFolder));
    QVERIFY(QDir().mkpath(secondFolder));
    QVERIFY(QDir().mkpath(destination));
    for (const QString &path : {QDir(firstFolder).filePath(QStringLiteral("same.txt")),
                                QDir(secondFolder).filePath(QStringLiteral("same.txt"))}) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(QByteArrayLiteral("item")), qint64(4));
    }
    SettingsManager settings;
    ProfileManager profiles(&settings);
    ScreenshotManager screenshots(&profiles, &settings);
    FileShelfManager shelf(screenshots.database(), screenshots.clipboardService());
    QVERIFY(shelf.addPaths({QDir(firstFolder).filePath(QStringLiteral("same.txt")),
                            QDir(secondFolder).filePath(QStringLiteral("same.txt"))}));
    shelf.selectAll();
    const QVariantList plan = shelf.previewTransfer(destination, false);
    QCOMPARE(plan.size(), 2);
    int conflicts = 0;
    for (const QVariant &value : plan)
        conflicts += value.toMap().value(QStringLiteral("conflict")).toBool() ? 1 : 0;
    QCOMPARE(conflicts, 1);
}

void UnitTests::fileShelfCopiesAndMovesFoldersInBackground()
{
    QTemporaryDir workspace(g_testData->filePath(QStringLiteral("shelf-folder-operations-XXXXXX")));
    QVERIFY(workspace.isValid());
    const QString source = QDir(workspace.path()).filePath(QStringLiteral("素材"));
    const QString nested = QDir(source).filePath(QStringLiteral("subfolder"));
    const QString firstDestination = QDir(workspace.path()).filePath(QStringLiteral("copy-here"));
    const QString secondDestination = QDir(workspace.path()).filePath(QStringLiteral("move-here"));
    QVERIFY(QDir().mkpath(nested));
    QVERIFY(QDir().mkpath(firstDestination));
    QVERIFY(QDir().mkpath(secondDestination));
    const QString content = QDir(nested).filePath(QStringLiteral("notes.txt"));
    QFile file(content);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(QByteArrayLiteral("folder contents")), qint64(15));
    file.close();

    SettingsManager settings;
    ProfileManager profiles(&settings);
    ScreenshotManager screenshots(&profiles, &settings);
    FileShelfManager shelf(screenshots.database(), screenshots.clipboardService());
    QVERIFY(shelf.addPaths({source}));
    QCOMPARE(shelf.data(shelf.index(0, 0), FileShelfManager::ItemTypeRole).toString(), QStringLiteral("folder"));
    const QString id = shelf.data(shelf.index(0, 0), FileShelfManager::IdRole).toString();
    shelf.selectAll();
    QSignalSpy finished(&shelf, &FileShelfManager::operationFinished);
    const QVariantList copyPlan = shelf.previewTransfer(firstDestination, false);
    QVERIFY(shelf.startTransfer(copyPlan, firstDestination, false));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY2(finished.first().at(0).toInt() == 1, qPrintable(finished.first().at(3).toStringList().join(QLatin1Char('\n'))));
    const QString copiedContent = QDir(firstDestination).filePath(QStringLiteral("素材/subfolder/notes.txt"));
    QFile copied(copiedContent);
    QVERIFY(copied.open(QIODevice::ReadOnly));
    QCOMPARE(copied.readAll(), QByteArrayLiteral("folder contents"));
    QVERIFY(QFileInfo::exists(source));
    finished.clear();

    const QVariantList movePlan = shelf.previewTransfer(secondDestination, true);
    QVERIFY(shelf.startTransfer(movePlan, secondDestination, true));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QCOMPARE(finished.first().at(0).toInt(), 1);
    QVERIFY(!QFileInfo::exists(source));
    const QString moved = QDir(secondDestination).filePath(QStringLiteral("素材"));
    QVERIFY(QFileInfo::exists(QDir(moved).filePath(QStringLiteral("subfolder/notes.txt"))));
    shelf.refresh();
    QCOMPARE(shelf.data(shelf.index(0, 0), FileShelfManager::IdRole).toString(), id);
    QCOMPARE(shelf.data(shelf.index(0, 0), FileShelfManager::PathRole).toString(), moved);
}

void UnitTests::fileShelfMoveRejectsDirectoryAliasReplace()
{
    QTemporaryDir temporary(g_testData->filePath(QStringLiteral("junction-alias-XXXXXX")));
    QVERIFY(temporary.isValid());
    const QString source = QDir(temporary.path()).filePath(QStringLiteral("source"));
    const QString alias = QDir(temporary.path()).filePath(QStringLiteral("parent-alias"));
    QVERIFY(QDir().mkpath(source));
    QFile sentinel(QDir(source).filePath(QStringLiteral("keep.txt")));
    QVERIFY(sentinel.open(QIODevice::WriteOnly));
    QCOMPARE(sentinel.write(QByteArrayLiteral("source survives")), qint64(15));
    sentinel.close();
    DWORD junctionError = ERROR_SUCCESS;
    bool linked = CreateDirectoryW(reinterpret_cast<LPCWSTR>(alias.utf16()), nullptr) != FALSE;
    if (!linked)
        junctionError = GetLastError();
    HANDLE junction = linked
        ? CreateFileW(reinterpret_cast<LPCWSTR>(alias.utf16()), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                      FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr)
        : INVALID_HANDLE_VALUE;
    if (linked && junction == INVALID_HANDLE_VALUE) {
        linked = false;
        junctionError = GetLastError();
    }
    if (linked) {
        const QString substitute = QStringLiteral("\\??\\") + QDir::toNativeSeparators(temporary.path());
        const QString printName = QDir::toNativeSeparators(temporary.path());
        const qsizetype substituteBytes = substitute.size() * qsizetype(sizeof(wchar_t));
        const qsizetype printBytes = printName.size() * qsizetype(sizeof(wchar_t));
        const qsizetype dataBytes = 8 + substituteBytes + qsizetype(sizeof(wchar_t)) +
                                    printBytes + qsizetype(sizeof(wchar_t));
        QByteArray storage(8 + dataBytes, Qt::Uninitialized);
        struct MountPointReparseData {
            ULONG tag;
            USHORT dataLength;
            USHORT reserved;
            USHORT substituteOffset;
            USHORT substituteLength;
            USHORT printOffset;
            USHORT printLength;
            WCHAR pathBuffer[1];
        };
        auto *reparse = reinterpret_cast<MountPointReparseData *>(storage.data());
        reparse->tag = 0xA0000003UL;
        reparse->dataLength = static_cast<USHORT>(dataBytes);
        reparse->reserved = 0;
        reparse->substituteOffset = 0;
        reparse->substituteLength = static_cast<USHORT>(substituteBytes);
        reparse->printOffset = static_cast<USHORT>(substituteBytes + sizeof(wchar_t));
        reparse->printLength = static_cast<USHORT>(printBytes);
        std::memcpy(reparse->pathBuffer, substitute.utf16(), size_t(substituteBytes));
        reparse->pathBuffer[substitute.size()] = L'\0';
        std::memcpy(reinterpret_cast<char *>(reparse->pathBuffer) + substituteBytes + sizeof(wchar_t),
                    printName.utf16(), size_t(printBytes));
        reparse->pathBuffer[substitute.size() + 1 + printName.size()] = L'\0';
        DWORD bytesReturned = 0;
        linked = DeviceIoControl(junction, FSCTL_SET_REPARSE_POINT, reparse,
                                 static_cast<DWORD>(8 + dataBytes), nullptr, 0, &bytesReturned, nullptr) != FALSE;
        if (!linked)
            junctionError = GetLastError();
        CloseHandle(junction);
    }
    if (!linked) {
        RemoveDirectoryW(reinterpret_cast<LPCWSTR>(alias.utf16()));
        const QString reason = QStringLiteral("Could not create an isolated temporary directory junction (Win32 error %1).")
                                   .arg(junctionError);
        QSKIP(qPrintable(reason));
    }
    const auto removeAlias = qScopeGuard([&] { RemoveDirectoryW(reinterpret_cast<LPCWSTR>(alias.utf16())); });
    QVERIFY(QFileInfo(QDir(alias).filePath(QStringLiteral("source"))).isDir());

    SettingsManager settings;
    ProfileManager profiles(&settings);
    ScreenshotManager screenshots(&profiles, &settings);
    FileShelfManager shelf(screenshots.database(), screenshots.clipboardService());
    QVERIFY(shelf.addPaths({source}));
    QCOMPARE(shelf.rowCount(), 1);
    shelf.toggleSelection(shelf.data(shelf.index(0), FileShelfManager::IdRole).toString());
    QVariantList plan = shelf.previewTransfer(alias, true);
    QCOMPARE(plan.size(), 1);
    QVERIFY(plan.first().toMap().value(QStringLiteral("conflict")).toBool());
    QVariantMap item = plan.first().toMap();
    item.insert(QStringLiteral("resolution"), QStringLiteral("replace"));
    plan[0] = item;
    QSignalSpy finished(&shelf, &FileShelfManager::operationFinished);
    QVERIFY(shelf.startTransfer(plan, alias, true));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    const QList<QVariant> outcome = finished.takeFirst();
    QCOMPARE(outcome.at(0).toInt(), 0);
    QCOMPARE(outcome.at(2).toInt(), 1);
    QFile stillThere(QDir(source).filePath(QStringLiteral("keep.txt")));
    QVERIFY(stillThere.open(QIODevice::ReadOnly));
    QCOMPARE(stillThere.readAll(), QByteArrayLiteral("source survives"));
    QVERIFY(QFileInfo(QDir(alias).filePath(QStringLiteral("source/keep.txt"))).exists());
}

void UnitTests::fileShelfSelectionConflictsAndPartialOperations()
{
    QTemporaryDir workspace(g_testData->filePath(QStringLiteral("shelf-operations-XXXXXX")));
    QVERIFY(workspace.isValid());
    const QString sourceDir = QDir(workspace.path()).filePath(QStringLiteral("source"));
    const QString destDir = QDir(workspace.path()).filePath(QStringLiteral("dest"));
    const QString movedDir = QDir(workspace.path()).filePath(QStringLiteral("moved"));
    QVERIFY(QDir().mkpath(sourceDir));
    QVERIFY(QDir().mkpath(destDir));
    QVERIFY(QDir().mkpath(movedDir));
    const QString source = QDir(sourceDir).filePath(QStringLiteral("report.txt"));
    const QString conflict = QDir(destDir).filePath(QStringLiteral("report.txt"));
    auto writeFile = [](const QString &path, const QByteArray &bytes) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) return false;
        return file.write(bytes) == bytes.size();
    };
    QVERIFY(writeFile(source, QByteArrayLiteral("source contents")));
    QVERIFY(writeFile(conflict, QByteArrayLiteral("old destination")));

    SettingsManager settings;
    ProfileManager profiles(&settings);
    ScreenshotManager screenshots(&profiles, &settings);
    FileShelfManager shelf(screenshots.database(), screenshots.clipboardService());
    QVERIFY(shelf.addPaths({source}));
    const QString id = shelf.data(shelf.index(0, 0), FileShelfManager::IdRole).toString();
    shelf.clickItem(id, false, false);
    QCOMPARE(shelf.selectedCount(), 1);
    auto plan = shelf.previewTransfer(destDir, false);
    QCOMPARE(plan.size(), 1);
    QVariantMap entry = plan.first().toMap();
    QVERIFY(entry.value(QStringLiteral("conflict")).toBool());
    QSignalSpy finished(&shelf, &FileShelfManager::operationFinished);

    entry.insert(QStringLiteral("resolution"), QStringLiteral("skip"));
    plan[0] = entry;
    QVERIFY(shelf.startTransfer(plan, destDir, false));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QCOMPARE(finished.first().at(0).toInt(), 0);
    QCOMPARE(finished.first().at(1).toInt(), 1);
    QFile oldDest(conflict);
    QVERIFY(oldDest.open(QIODevice::ReadOnly));
    QCOMPARE(oldDest.readAll(), QByteArrayLiteral("old destination"));
    finished.clear();

    entry.insert(QStringLiteral("resolution"), QStringLiteral("rename"));
    plan[0] = entry;
    QVERIFY(shelf.startTransfer(plan, destDir, false));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY2(finished.first().at(0).toInt() == 1, qPrintable(finished.first().at(3).toStringList().join(QLatin1Char('\n'))));
    QVERIFY(QFileInfo::exists(QDir(destDir).filePath(QStringLiteral("report (2).txt"))));
    QVERIFY(QFileInfo::exists(source));
    finished.clear();

    const QString replacement = QDir(workspace.path()).filePath(QStringLiteral("replace"));
    QVERIFY(QDir().mkpath(replacement));
    const QString replaceTarget = QDir(replacement).filePath(QStringLiteral("report.txt"));
    QVERIFY(writeFile(replaceTarget, QByteArrayLiteral("replace me")));
    auto replacePlan = shelf.previewTransfer(replacement, false);
    QVariantMap replaceItem = replacePlan.first().toMap();
    replaceItem.insert(QStringLiteral("resolution"), QStringLiteral("replace"));
    replacePlan[0] = replaceItem;
    QVERIFY(shelf.startTransfer(replacePlan, replacement, false));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY2(finished.first().at(0).toInt() == 1, qPrintable(finished.first().at(3).toStringList().join(QLatin1Char('\n'))));
    QFile replaced(replaceTarget);
    QVERIFY(replaced.open(QIODevice::ReadOnly));
    QCOMPARE(replaced.readAll(), QByteArrayLiteral("source contents"));
    finished.clear();

    const QString movePlanPath = QDir(movedDir).filePath(QStringLiteral("report.txt"));
    auto movePlan = shelf.previewTransfer(movedDir, true);
    QVERIFY(shelf.startTransfer(movePlan, movedDir, true));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY2(finished.first().at(0).toInt() == 1, qPrintable(finished.first().at(3).toStringList().join(QLatin1Char('\n'))));
    QVERIFY(!QFileInfo::exists(source));
    QVERIFY(QFileInfo::exists(movePlanPath));
    shelf.refresh();
    QCOMPARE(shelf.data(shelf.index(0, 0), FileShelfManager::IdRole).toString(), id);
    QCOMPARE(shelf.data(shelf.index(0, 0), FileShelfManager::PathRole).toString(), movePlanPath);
    finished.clear();

    const QString goodSource = QDir(sourceDir).filePath(QStringLiteral("good.bin"));
    const QString vanishedSource = QDir(sourceDir).filePath(QStringLiteral("vanished.bin"));
    QVERIFY(writeFile(goodSource, QByteArrayLiteral("good")));
    QVERIFY(writeFile(vanishedSource, QByteArrayLiteral("gone")));
    QVERIFY(shelf.addPaths({goodSource, vanishedSource}));
    QString goodId, vanishedId;
    for (int row = 0; row < shelf.rowCount(); ++row) {
        const QString path = shelf.data(shelf.index(row, 0), FileShelfManager::PathRole).toString();
        if (path == goodSource) goodId = shelf.data(shelf.index(row, 0), FileShelfManager::IdRole).toString();
        if (path == vanishedSource) vanishedId = shelf.data(shelf.index(row, 0), FileShelfManager::IdRole).toString();
    }
    QVERIFY(!goodId.isEmpty());
    QVERIFY(!vanishedId.isEmpty());
    shelf.clearSelection();
    shelf.toggleSelection(goodId);
    shelf.toggleSelection(vanishedId);
    QVERIFY(QFile::remove(vanishedSource));
    const QString partialDest = QDir(workspace.path()).filePath(QStringLiteral("partial"));
    QVERIFY(QDir().mkpath(partialDest));
    const auto partialPlan = shelf.previewTransfer(partialDest, false);
    QVERIFY(shelf.startTransfer(partialPlan, partialDest, false));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY2(finished.first().at(0).toInt() == 1, qPrintable(finished.first().at(3).toStringList().join(QLatin1Char('\n'))));
    QCOMPARE(finished.first().at(2).toInt(), 1);
    QVERIFY(QFileInfo::exists(QDir(partialDest).filePath(QStringLiteral("good.bin"))));
    QVERIFY(QFileInfo::exists(goodSource));
}

void UnitTests::fileShelfMovePreservesNewFolderEntries()
{
    const QString source = QDir(AppDataPaths::root()).filePath(QStringLiteral("changing-folder"));
    const QString destination = QDir(AppDataPaths::root()).filePath(QStringLiteral("destination"));
    QVERIFY(QDir().mkpath(source)); QVERIFY(QDir().mkpath(destination));
    QFile original(QDir(source).filePath(QStringLiteral("large.bin")));
    QVERIFY(original.open(QIODevice::WriteOnly));
    const QByteArray block(1024 * 1024, 'A');
    for (int i = 0; i < 2; ++i) QCOMPARE(original.write(block), qint64(block.size()));
    original.close();
    ApplicationDatabase database; QVERIFY(database.initialize());
    std::atomic_bool added = false;
    QString injectionError;
    FileShelfManager shelf(&database, nullptr); QVERIFY(shelf.addPaths({source})); shelf.selectAll();
    QSignalSpy finished(&shelf, &FileShelfManager::operationFinished);
    // busyChanged runs before the worker starts. Inject after its first chunk,
    // with another chunk still to copy, rather than racing a polling thread.
    connect(&shelf, &FileShelfManager::busyChanged, &shelf, [&] {
        if (shelf.busy()) {
            shelf.m_transfer->afterFirstCopyChunkForTesting = [&] {
                QFile late(QDir(source).filePath(QStringLiteral("new-during-move.txt")));
                if (late.open(QIODevice::WriteOnly)) {
                    added = late.write("new user data") == 13;
                    late.close();
                }
                if (!added.load()) injectionError = late.errorString();
            };
        }
    });
    QVERIFY(shelf.startTransfer(shelf.previewTransfer(destination, true), destination, true));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
    QVERIFY2(added.load(), qPrintable(injectionError));
    QCOMPARE(shelf.bytesCopied(), double(2 * block.size()));
    QFile preserved(QDir(source).filePath(QStringLiteral("new-during-move.txt")));
    QVERIFY(preserved.open(QIODevice::ReadOnly)); QCOMPARE(preserved.readAll(), QByteArrayLiteral("new user data"));
    QVERIFY(original.open(QIODevice::ReadOnly)); QCOMPARE(original.readAll(), block.repeated(2));
    QCOMPARE(finished.first().at(0).toInt(), 0);
    QCOMPARE(finished.first().at(2).toInt(), 1);
    QVERIFY(finished.first().at(3).toStringList().join(QLatin1Char('\n')).contains(QStringLiteral("source folder changed")));
    QCOMPARE(shelf.data(shelf.index(0, 0), FileShelfManager::PathRole).toString(), source);
    QVERIFY(QDir(destination).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty());
}

void UnitTests::fileShelfMoveRejectsEditingSources()
{
    for (bool directory : {false, true}) {
        QTemporaryDir workspace(QDir(AppDataPaths::root()).filePath(QStringLiteral("editing-source-XXXXXX")));
        QVERIFY(workspace.isValid());
        const QString sourceFolder = QDir(workspace.path()).filePath(QStringLiteral("source"));
        const QString destination = QDir(workspace.path()).filePath(QStringLiteral("destination"));
        QVERIFY(QDir().mkpath(sourceFolder)); QVERIFY(QDir().mkpath(destination));
        const QString path = QDir(sourceFolder).filePath(QStringLiteral("editing.txt"));
        QFile writer(path); QVERIFY(writer.open(QIODevice::ReadWrite));
        writer.write("current editing data"); QVERIFY(writer.flush());
        ApplicationDatabase database(QDir(workspace.path()).filePath(QStringLiteral("test.db")));
        QVERIFY(database.initialize());
        FileShelfManager shelf(&database, nullptr);
        QVERIFY(shelf.addPaths({directory ? sourceFolder : path})); shelf.selectAll();
        QSignalSpy finished(&shelf, &FileShelfManager::operationFinished);
        QVERIFY(shelf.startTransfer(shelf.previewTransfer(destination, true), destination, true));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
        QCOMPARE(finished.first().at(0).toInt(), 0);
        QCOMPARE(finished.first().at(2).toInt(), 1);
        QVERIFY(QFileInfo::exists(path));
        writer.seek(0); QCOMPARE(writer.readAll(), QByteArrayLiteral("current editing data"));
        QCOMPARE(QDir(destination).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size(), 0);
    }
}

void UnitTests::fileShelfCancellationPreservesMoveSourceAndDestination()
{
    SettingsManager settings;
    ApplicationDatabase database;
    QVERIFY(database.initialize());
    ClipboardService clipboard(QGuiApplication::clipboard());
    FileShelfManager shelf(&database, &clipboard);
    const QString sourceDir = QDir(AppDataPaths::root()).filePath(QStringLiteral("source"));
    const QString destination = QDir(AppDataPaths::root()).filePath(QStringLiteral("destination"));
    QVERIFY(QDir().mkpath(sourceDir)); QVERIFY(QDir().mkpath(destination));
    const QString source = QDir(sourceDir).filePath(QStringLiteral("large.bin"));
    QFile input(source); QVERIFY(input.open(QIODevice::WriteOnly)); QVERIFY(input.resize(256LL * 1024 * 1024)); input.close();
    const QString target = QDir(destination).filePath(QStringLiteral("large.bin"));
    QFile output(target); QVERIFY(output.open(QIODevice::WriteOnly)); output.write("previous destination"); output.close();
    QVERIFY(shelf.addPaths({source})); shelf.selectAll();
    auto plan = shelf.previewTransfer(destination, true);
    auto item = plan.first().toMap(); item.insert(QStringLiteral("resolution"), QStringLiteral("replace")); plan[0] = item;
    QVERIFY(shelf.startTransfer(plan, destination, true));
    QElapsedTimer elapsed; elapsed.start();
    while (shelf.busy() && shelf.bytesCopied() == 0 && elapsed.elapsed() < 5000) QTest::qWait(1);
    QVERIFY(shelf.bytesCopied() > 0);
    shelf.cancelTransfer();
    QTRY_VERIFY_WITH_TIMEOUT(!shelf.busy(), 10000);
    QVERIFY(shelf.cancellationRequested());
    QVERIFY(QFileInfo::exists(source));
    QVERIFY(output.open(QIODevice::ReadOnly)); QCOMPARE(output.readAll(), QByteArrayLiteral("previous destination"));
    QCOMPARE(QDir(destination).entryList(QDir::Files | QDir::Hidden).size(), 1);
    QCOMPARE(database.fileShelfEntries().first().path, source);
    output.close();
    QVERIFY(shelf.startTransfer(plan, destination, true));
    shelf.finishTransfer();
    QVERIFY(!shelf.busy());
    QVERIFY(QFileInfo::exists(source));
    QVERIFY(output.open(QIODevice::ReadOnly)); QCOMPARE(output.readAll(), QByteArrayLiteral("previous destination"));
}
