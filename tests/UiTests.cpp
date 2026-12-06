#include "UnitTests.h"

void UnitTests::valueComboBoxTracksSavedValuesAndRejectedEdits()
{
    QQmlEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(TEST_QML_DIR "/components/ValueComboBox.qml")));
    QTRY_VERIFY(component.status() != QQmlComponent::Loading);
    std::unique_ptr<QObject> picker(component.create());
    QVERIFY2(picker, qPrintable(component.errorString()));
    picker->setProperty("textRole", QStringLiteral("label"));
    picker->setProperty("valueRole", QStringLiteral("id"));
    const QVariantMap one{{QStringLiteral("id"), QStringLiteral("one")}, {QStringLiteral("label"), QStringLiteral("One")}};
    const QVariantMap two{{QStringLiteral("id"), QStringLiteral("two")}, {QStringLiteral("label"), QStringLiteral("Two")}};
    const QVariantMap three{{QStringLiteral("id"), QStringLiteral("three")}, {QStringLiteral("label"), QStringLiteral("Three")}};
    picker->setProperty("model", QVariantList{one, two});
    picker->setProperty("selectedValue", QStringLiteral("two"));
    QTRY_COMPARE(picker->property("currentIndex").toInt(), 1);
    QCOMPARE(picker->property("currentValue").toString(), QStringLiteral("two"));
    picker->setProperty("model", QVariantList{two, three, one});
    QTRY_COMPARE(picker->property("currentIndex").toInt(), 0);
    picker->setProperty("selectedValue", QStringLiteral("one"));
    QTRY_COMPARE(picker->property("currentIndex").toInt(), 2);
    // No saved-value update represents a rejected edit.
    picker->setProperty("currentIndex", 1);
    QVERIFY(QMetaObject::invokeMethod(picker.get(), "activated", Q_ARG(int, 1)));
    QTRY_COMPARE(picker->property("currentIndex").toInt(), 2);
    QCOMPARE(picker->property("currentValue").toString(), QStringLiteral("one"));
    picker->setProperty("currentIndex", 1);
    QVERIFY(QMetaObject::invokeMethod(picker.get(), "activated", Q_ARG(int, 1)));
    picker->setProperty("selectedValue", QStringLiteral("three"));
    QTRY_COMPARE(picker->property("currentValue").toString(), QStringLiteral("three"));
    picker->setProperty("model", QVariantList{one, two});
    QTRY_COMPARE(picker->property("currentIndex").toInt(), -1);
    QCOMPARE(warnings.count(), 0);
}
#include <QJSValue>

void UnitTests::sidebarHoverClearsAfterNavigationWithCustomCursor()
{
    ApplicationController controller;
    SettingsManager settings;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    QQmlComponent component(&engine);
    component.setData(QByteArrayLiteral(R"(
        import QtQuick
        import QtQuick.Controls
        import "components"
        ApplicationWindow {
            width: 700; height: 850
            Sidebar {
                objectName: "testSidebar"
                width: 242; height: parent.height
                onPageSelected: function(page) { selectedPage = page }
            }
            CustomCursor { parent: Overlay.overlay.parent }
        }
    )"), QUrl::fromLocalFile(QStringLiteral(TEST_QML_DIR "/SidebarTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(object.get());
    QVERIFY(window);
    window->show();
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTRY_VERIFY(window->isActive());
    const QPointF initialPosition(500, 400);
    QEnterEvent enter(initialPosition, initialPosition, window->mapToGlobal(initialPosition.toPoint()));
    QCoreApplication::sendEvent(window, &enter);
    QTest::mouseMove(window, initialPosition.toPoint());
    auto *cursor = findItem(window->contentItem(), QStringLiteral("customCursor"));
    QVERIFY(cursor);
    QTRY_VERIFY(cursor->property("cursorVisible").toBool());
    QTest::qWait(50);
    auto *sidebar = findItem(window->contentItem(), QStringLiteral("testSidebar"));
    QVERIFY(sidebar);
    const QStringList pages{QStringLiteral("Dashboard"), QStringLiteral("Screenshots"),
        QStringLiteral("Clipboard History"), QStringLiteral("File Shelf"), QStringLiteral("QR Codes"),
        QStringLiteral("Hotkeys"), QStringLiteral("Profiles"), QStringLiteral("Actions"),
        QStringLiteral("Window Arrangements"), QStringLiteral("Settings")};
    QList<QQuickItem *> rows;
    for (const QString &page : pages) {
        auto *row = findItem(sidebar, QStringLiteral("sidebarItem:") + page);
        QVERIFY(row);
        rows.append(row);
    }
    const QColor hover = settings.palette().value(QStringLiteral("#22232a")).value<QColor>();
    const QColor selected = settings.palette().value(QStringLiteral("#39222b")).value<QColor>();
    // Visit and click every item with the cursor overlay present, then leave the menu.
    for (int index = 0; index < rows.size(); ++index) {
        const QPoint center = rows[index]->mapToScene(
            QPointF(rows[index]->width() / 2, rows[index]->height() / 2)).toPoint();
        QTest::mouseMove(window, center);
        if (sidebar->property("selectedPage").toString() != pages[index])
            QTRY_COMPARE(rows[index]->property("color").value<QColor>(), hover);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center);
        QCOMPARE(sidebar->property("selectedPage").toString(), pages[index]);
        QTest::mouseMove(window, QPoint(500, 400));
        for (int other = 0; other < rows.size(); ++other) {
            QTRY_COMPARE(rows[other]->property("color").value<QColor>(),
                         other == index ? selected : QColor(Qt::transparent));
        }
    }
    rows[0]->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(window, Qt::Key_Return);
    QCOMPARE(sidebar->property("selectedPage").toString(), pages[0]);
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(window, &leave);
    for (int index = 1; index < rows.size(); ++index)
        QTRY_COMPARE(rows[index]->property("color").value<QColor>(), QColor(Qt::transparent));
    QVERIFY(window->grabWindow().save(QDir(QCoreApplication::applicationDirPath())
                                         .filePath(QStringLiteral("sidebar-hover-reset.png"))));
}

void UnitTests::customCursorTracksEntryExitAndKeepsControlsInteractive()
{
    ApplicationController controller;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
    QQmlComponent component(&engine);
    component.setData(QByteArrayLiteral(R"(
        import QtQuick
        import QtQuick.Controls
        import "components"
        ApplicationWindow {
            id: window
            width: 420; height: 300
            property int clicks: 0
            Button {
                objectName: "cursorTestButton"
                x: 40; y: 40; width: 120; height: 40
                text: "Click"
                onClicked: window.clicks++
            }
            Dialog {
                objectName: "cursorTestDialog"
                x: 160; y: 80; width: 220; height: 160
                modal: true
                popupType: Popup.Item
                Button {
                    objectName: "cursorTestDialogButton"
                    text: "Dialog click"
                    onClicked: window.clicks++
                }
            }
            CustomCursor { parent: Overlay.overlay.parent }
        }
    )"), QUrl::fromLocalFile(QStringLiteral(TEST_QML_DIR "/CursorTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(object.get());
    QVERIFY(window);
    auto *cursor = findItem(window->contentItem(), QStringLiteral("customCursor"));
    auto *image = findItem(cursor, QStringLiteral("cursorImage"));
    QVERIFY(cursor);
    QVERIFY(image);
    QCOMPARE(cursor->parentItem(), window->contentItem());
    window->show();
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTRY_VERIFY(window->isActive());
    QTRY_COMPARE(image->property("status").toInt(), 1); // Image.Ready
    QVERIFY(cursor->isVisible()); // Must track while its artwork is hidden.

    const auto samples = [&]() {
        const QVariant value = cursor->property("trailPoints");
        return value.metaType() == QMetaType::fromType<QJSValue>()
            ? value.value<QJSValue>().toVariant().toList() : value.toList();
    };

    const auto enter = [&] {
        const QPointF position(30, 30);
        QEnterEvent event(position, position, window->mapToGlobal(position.toPoint()));
        QCoreApplication::sendEvent(window, &event);
        QTest::mouseMove(window, QPoint(100, 60));
    };
    enter();
    QTRY_VERIFY(image->isVisible());
    QCOMPARE(cursor->property("pointerPosition").toPointF(), QPointF(100, 60));
    QTRY_COMPARE(window->cursor().shape(), Qt::BlankCursor);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 60));
    QCOMPARE(window->property("clicks").toInt(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(samples().isEmpty(), 1000);
    QTest::mouseMove(window, QPoint(120, 100));
    QTest::qWait(30);
    QTest::mouseMove(window, QPoint(220, 100));
    QTest::qWait(30);
    const QVariantList movingTrail = samples();
    QVERIFY(!movingTrail.isEmpty());
    const double headX = movingTrail.first().toMap().value(QStringLiteral("x")).toDouble();
    const double tailX = movingTrail.last().toMap().value(QStringLiteral("x")).toDouble();
    QVERIFY(headX > 120 && headX < 220);
    QVERIFY2(tailX >= 120 && tailX < headX,
             qPrintable(QStringLiteral("Trail head %1, tail %2").arg(headX).arg(tailX)));
    QTRY_VERIFY_WITH_TIMEOUT(samples().isEmpty(), 1000);
    QTest::mouseMove(window, QPoint(280, 220));
    QTest::qWait(50);
    const QImage inside = window->grabWindow();
    QVERIFY(inside.save(QDir(QCoreApplication::applicationDirPath())
                            .filePath(QStringLiteral("custom-cursor-inside.png"))));

    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(window, &leave);
    QTRY_VERIFY(!image->isVisible());
    QVERIFY(cursor->isVisible());
    QVERIFY(samples().isEmpty());
    const QImage outside = window->grabWindow();
    QVERIFY(outside.save(QDir(QCoreApplication::applicationDirPath())
                             .filePath(QStringLiteral("custom-cursor-outside.png"))));
    // Verify the artwork was actually rendered with usable contrast, not just visible=true.
    int contrastingPixels = 0;
    const qreal scale = window->devicePixelRatio();
    for (int y = qRound(190 * scale); y < qRound(250 * scale); ++y) {
        for (int x = qRound(250 * scale); x < qRound(310 * scale); ++x) {
            if (qAbs(qGray(inside.pixel(x, y)) - qGray(outside.pixel(x, y))) > 60)
                ++contrastingPixels;
        }
    }
    QVERIFY(contrastingPixels > 60);
    enter();
    QTRY_VERIFY(image->isVisible());

    // A missing/unloaded image must leave a usable native cursor.
    const QUrl source = image->property("source").toUrl();
    image->setProperty("source", QUrl());
    QTRY_VERIFY(!image->isVisible());
    QTest::mouseMove(window, QPoint(101, 61));
    QTRY_VERIFY(window->cursor().shape() != Qt::BlankCursor);
    image->setProperty("source", source);
    QTRY_VERIFY(image->isVisible());

    QObject *dialog = window->findChild<QObject *>(QStringLiteral("cursorTestDialog"));
    QVERIFY(dialog);
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTest::qWait(200);
    auto *dialogButton = findItem(window->contentItem(), QStringLiteral("cursorTestDialogButton"));
    QVERIFY(dialogButton);
    const QPoint buttonCenter = dialogButton->mapToScene(
        QPointF(dialogButton->width() / 2, dialogButton->height() / 2)).toPoint();
    QTest::mouseMove(window, buttonCenter);
    QTRY_VERIFY(image->isVisible());
    QTRY_COMPARE(window->cursor().shape(), Qt::BlankCursor);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, buttonCenter);
    QCOMPARE(window->property("clicks").toInt(), 2);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    window->hide();
    QTRY_VERIFY(!image->isVisible());
}

void UnitTests::activeProfileNameBinding()
{
    SettingsManager settings;
    ProfileManager profiles(&settings);
    const QString work = profiles.createProfile(QStringLiteral("Work"));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("profiles"), &profiles);
    QQmlComponent component(&engine);
    component.setData(QByteArrayLiteral("import QtQml\nQtObject { property string displayedName: profiles.activeProfileName }"), QUrl());
    std::unique_ptr<QObject> display(component.create());
    QVERIFY2(display, qPrintable(component.errorString()));
    QVERIFY(profiles.setActiveProfile(work));
    QCOMPARE(display->property("displayedName").toString(), QStringLiteral("Work"));
    QVERIFY(profiles.renameProfile(work, QStringLiteral("Development")));
    QCOMPARE(display->property("displayedName").toString(), QStringLiteral("Development"));
}

















void UnitTests::initialWindowIsCenteredAndReopeningPreservesPosition()
{
    ApplicationController controller;
    QQuickWindow window;
    window.resize(640, 480);
    window.setPosition(17, 29);
    controller.initializeWindow(&window);
    QScreen *expectedScreen = QGuiApplication::screenAt(QCursor::pos());
    if (!expectedScreen)
        expectedScreen = QGuiApplication::primaryScreen();
    QVERIFY(expectedScreen);
    controller.showAtStartup();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTRY_COMPARE(window.screen(), expectedScreen);
    // Mixed-DPI monitors round logical coordinates to physical pixels.
    QTRY_VERIFY((window.frameGeometry().center() - expectedScreen->availableGeometry().center()).manhattanLength() <= 2);
    const QPoint movedPosition = window.position() + QPoint(23, 31);
    window.setPosition(movedPosition);
    window.hide();
    controller.showWindow();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCOMPARE(window.position(), movedPosition);
}

void UnitTests::fullShellPagesAndPreferences()
{
    ApplicationController controller;QQmlApplicationEngine engine;engine.addImageProvider(QStringLiteral("thumbnail"),new ThumbnailProvider);engine.addImageProvider(QStringLiteral("qrpreview"),new QrImageProvider(controller.qrCode()));
    QVERIFY(controller.settings()->setVisualStyle(QStringLiteral("retro-arcade")));
    applyRetroTestFont();
    QTemporaryDir droppedAssets(g_testData->filePath(QStringLiteral("qml-drop-assets-XXXXXX")));
    QVERIFY(droppedAssets.isValid());
    const QString shelfDropPath = QDir(droppedAssets.path()).filePath(QStringLiteral("café space % dropped.txt"));
    QFile shelfDropFile(shelfDropPath);
    QVERIFY(shelfDropFile.open(QIODevice::WriteOnly));
    shelfDropFile.close();
    const QString qrDropPath = QDir(droppedAssets.path()).filePath(QStringLiteral("dropped-qr.png"));
    const QImage qrDropImage = QrCodeManager::generateImage(QStringLiteral("https://example.test/QR"), 5, 4,
                                                             QStringLiteral("M"));
    QVERIFY(!qrDropImage.isNull());
    QVERIFY(qrDropImage.save(qrDropPath));
    QVERIFY(!controller.screenshots()->createTag(QStringLiteral("QML tag check")).isEmpty());
    for(const auto &entry:QList<QPair<QString,QObject *>>{{QStringLiteral("app"),&controller},{QStringLiteral("settings"),controller.settings()},{QStringLiteral("profiles"),controller.profiles()},{QStringLiteral("screenshots"),controller.screenshots()},{QStringLiteral("clipboardHistory"),controller.clipboardHistory()},{QStringLiteral("fileShelf"),controller.fileShelf()},{QStringLiteral("qrCode"),controller.qrCode()},{QStringLiteral("hotkeys"),controller.hotkeys()},{QStringLiteral("actions"),controller.actions()},{QStringLiteral("actionRunner"),controller.actionRunner()},{QStringLiteral("windowArrangements"),controller.windowArrangements()},{QStringLiteral("commandPalette"),controller.commandPalette()}})engine.rootContext()->setContextProperty(entry.first,entry.second);
    QSignalSpy warnings(&engine,&QQmlEngine::warnings);engine.loadFromModule(QStringLiteral("ScreenshotHotkeyManagerTest"),QStringLiteral("Main"));QVERIFY(!engine.rootObjects().isEmpty());
    auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());QVERIFY(window);window->show();QVERIFY(QTest::qWaitForWindowExposed(window));
    QQuickItem *profileNameText = findItem(window->contentItem(), QStringLiteral("activeProfileNameText"));
    QQuickItem *saveButtonLabel = findItem(window->contentItem(), QStringLiteral("saveClipboardButtonLabel"));
    QVERIFY(profileNameText);
    QVERIFY(saveButtonLabel);
    QCOMPARE(profileNameText->property("font").value<QFont>().family(), QStringLiteral("Cascadia Code"));
    QCOMPARE(saveButtonLabel->property("font").value<QFont>().family(), QStringLiteral("Cascadia Code"));
    const QStringList stackPages{QStringLiteral("Dashboard"), QStringLiteral("Screenshots"),
                                 QStringLiteral("Profiles"), QStringLiteral("Hotkeys"),
                                 QStringLiteral("Actions"), QStringLiteral("Settings"),
                                 QStringLiteral("Clipboard History"), QStringLiteral("File Shelf"),
                                 QStringLiteral("QR Codes"), QStringLiteral("Window Arrangements")};
    auto *pageStack = findItem(window->contentItem(), QStringLiteral("mainPageStack"));
    QVERIFY(pageStack);
    QCOMPARE(controller.currentPage(), QStringLiteral("Dashboard"));
    QCOMPARE(pageStack->property("currentIndex").toInt(), 0);
    for (const QString &page : stackPages) {
        auto *sidebarItem = findItem(window->contentItem(), QStringLiteral("sidebarItem:") + page);
        QVERIFY(sidebarItem);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          sidebarItem->mapToScene(QPointF(sidebarItem->width() / 2, sidebarItem->height() / 2)).toPoint());
        QTRY_COMPARE(controller.currentPage(), page);
        QCOMPARE(pageStack->property("currentIndex").toInt(), int(stackPages.indexOf(page)));
        QTest::qWait(80);
        const QString pageImage = QStringLiteral("retro-") + page.toLower().replace(QLatin1Char(' '), QLatin1Char('-')) + QStringLiteral(".png");
        QVERIFY(window->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(pageImage)));
        if (page == QStringLiteral("QR Codes")) {
            QVERIFY(findItem(window->contentItem(), QStringLiteral("generateQrButton")));
            QVERIFY(findItem(window->contentItem(), QStringLiteral("qrResultsList")));
            QQuickItem *qrPage = findItem(window->contentItem(), QStringLiteral("qrCodePage"));
            QVERIFY(qrPage);
            QVariant droppedResult;
            const QVariantList droppedUrls{QVariant::fromValue(QUrl::fromLocalFile(qrDropPath))};
            QVERIFY(QMetaObject::invokeMethod(qrPage, "handleDroppedUrls", Q_RETURN_ARG(QVariant, droppedResult),
                                              Q_ARG(QVariant, QVariant::fromValue(droppedUrls))));
            QVERIFY(droppedResult.toBool());
            QTRY_COMPARE_WITH_TIMEOUT(controller.qrCode()->results()->rowCount(), 1, 5000);
            QVERIFY(controller.qrCode()->results()->resultAt(0).contains(QStringLiteral("https://example.test/QR")));
            QVERIFY(window->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("qr-code-page.png"))));
        }
        if (page == QStringLiteral("File Shelf")) {
            QQuickItem *shelfPage = findItem(window->contentItem(), QStringLiteral("fileShelfPage"));
            QVERIFY(shelfPage);
            QVariant droppedResult;
            const QVariantList droppedUrls{QVariant::fromValue(QUrl::fromLocalFile(shelfDropPath))};
            QVERIFY(QMetaObject::invokeMethod(shelfPage, "handleDroppedUrls", Q_RETURN_ARG(QVariant, droppedResult),
                                              Q_ARG(QVariant, QVariant::fromValue(droppedUrls))));
            QVERIFY(droppedResult.toBool());
            QCOMPARE(controller.fileShelf()->rowCount(), 1);
            QCOMPARE(controller.fileShelf()->data(controller.fileShelf()->index(0), FileShelfManager::PathRole).toString(),
                     QFileInfo(shelfDropPath).absoluteFilePath());
            const QVariantList remoteUrls{QVariant::fromValue(QUrl(QStringLiteral("https://example.test/not-local.png")))};
            QVERIFY(QMetaObject::invokeMethod(shelfPage, "handleDroppedUrls", Q_RETURN_ARG(QVariant, droppedResult),
                                              Q_ARG(QVariant, QVariant::fromValue(remoteUrls))));
            QVERIFY(!droppedResult.toBool());
            QCOMPARE(controller.fileShelf()->rowCount(), 1);
        }
        if(page==QStringLiteral("Window Arrangements")){
            QVERIFY(findItem(window->contentItem(),QStringLiteral("windowArrangementWindowList")));
            QVERIFY(findItem(window->contentItem(),QStringLiteral("windowArrangementPreview")));
            QVERIFY(window->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("window-arrangements-page.png"))));
        }
    }
    controller.setCurrentPage(QStringLiteral("Unknown page"));
    QCOMPARE(pageStack->property("currentIndex").toInt(), int(stackPages.indexOf(QStringLiteral("Window Arrangements"))));
    controller.setCurrentPage(QStringLiteral("Settings"));
    QQuickItem *visualStylePicker = findItem(window->contentItem(), QStringLiteral("visualStylePicker"));
    QQuickItem *appearancePicker = findItem(window->contentItem(), QStringLiteral("appearancePicker"));
    QQuickItem *accentEditor = findItem(window->contentItem(), QStringLiteral("accentEditor"));
    QVERIFY(visualStylePicker);
    QVERIFY(appearancePicker);
    QVERIFY(accentEditor);
    QCOMPARE(visualStylePicker->property("currentIndex").toInt(), 1);
    QVERIFY(!appearancePicker->isEnabled());
    QVERIFY(!accentEditor->isEnabled());
    window->hide();
    controller.setClipboardHistoryPopupVisible(true);
    QObject *historyPopup = window->findChild<QObject *>(QStringLiteral("clipboardHistoryPopup"));
    QVERIFY(historyPopup);
    QTRY_VERIFY(historyPopup->property("visible").toBool());
    auto *popupWindow = qobject_cast<QQuickWindow *>(historyPopup);
    QVERIFY(popupWindow);
    auto *popupSearch = findItem(popupWindow->contentItem(), QStringLiteral("clipboardHistoryPopupSearch"));
    auto *popupList = findItem(popupWindow->contentItem(), QStringLiteral("clipboardHistoryPopupList"));
    QVERIFY(popupSearch);
    QVERIFY(popupList);
    QVERIFY(popupSearch->width() > 400);
    QVERIFY(popupList->height() > 300);
    QVERIFY(!window->isVisible());
    popupWindow->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("clipboard-history-popup.png")));
    controller.setClipboardHistoryPopupVisible(false);
    QTRY_VERIFY(!historyPopup->property("visible").toBool());
    controller.setFileShelfPopupVisible(true);
    QObject *shelfPopup = window->findChild<QObject *>(QStringLiteral("fileShelfPopup"));
    QVERIFY(shelfPopup);
    QTRY_VERIFY(shelfPopup->property("visible").toBool());
    auto *shelfPopupWindow = qobject_cast<QQuickWindow *>(shelfPopup);
    QVERIFY(shelfPopupWindow);
    QVERIFY(shelfPopupWindow->width() >= 540);
    QVERIFY(!window->isVisible());
    shelfPopupWindow->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("file-shelf-popup.png")));
    controller.setFileShelfPopupVisible(false);
    QTRY_VERIFY(!shelfPopup->property("visible").toBool());
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    const QString pageBeforeStyleSwitch = controller.currentPage();
    QVERIFY(controller.settings()->setVisualStyle(QStringLiteral("standard")));
    QCOMPARE(controller.currentPage(), pageBeforeStyleSwitch);
    QTest::qWait(80);
    QVERIFY(controller.settings()->setAppearance(QStringLiteral("light")));QTest::qWait(80);window->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("settings-light.png")));
    QVERIFY(controller.settings()->setAppearance(QStringLiteral("dark")));QTest::qWait(80);window->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("settings-dark.png")));
    const QString settingsFile=QDir(AppDataPaths::root()).filePath(QStringLiteral("settings.json"));
    QVERIFY(QFile::rename(settingsFile,settingsFile+QStringLiteral(".original")));QVERIFY(QDir().mkpath(settingsFile));
    QQuickItem *closeSwitch=findItem(window->contentItem(),QStringLiteral("Close to tray"));QVERIFY(closeSwitch);
    const bool before=controller.settings()->closeToTray();
    QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,closeSwitch->mapToScene(QPointF(closeSwitch->width()/2,closeSwitch->height()/2)).toPoint());
    QCOMPARE(controller.settings()->closeToTray(),before);QTRY_COMPARE(closeSwitch->property("checked").toBool(),before);QVERIFY(controller.statusIsError());
    QCOMPARE(warnings.count(),0);
}

void UnitTests::fileShelfQuickAddPopupKeyboardInteraction()
{
    ApplicationController controller;
    QVERIFY(controller.settings()->setVisualStyle(QStringLiteral("retro-arcade")));
    applyRetroTestFont();
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("thumbnail"), new ThumbnailProvider);
    engine.addImageProvider(QStringLiteral("qrpreview"), new QrImageProvider(controller.qrCode()));
    for (const auto &entry : QList<QPair<QString, QObject *>>{
             {QStringLiteral("app"), &controller}, {QStringLiteral("settings"), controller.settings()},
             {QStringLiteral("profiles"), controller.profiles()}, {QStringLiteral("screenshots"), controller.screenshots()},
             {QStringLiteral("clipboardHistory"), controller.clipboardHistory()}, {QStringLiteral("fileShelf"), controller.fileShelf()},
             {QStringLiteral("qrCode"), controller.qrCode()}, {QStringLiteral("hotkeys"), controller.hotkeys()},
             {QStringLiteral("actions"), controller.actions()}, {QStringLiteral("actionRunner"), controller.actionRunner()},
             {QStringLiteral("windowArrangements"), controller.windowArrangements()},
             {QStringLiteral("commandPalette"), controller.commandPalette()}})
        engine.rootContext()->setContextProperty(entry.first, entry.second);
    engine.loadFromModule(QStringLiteral("ScreenshotHotkeyManagerTest"), QStringLiteral("Main"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(mainWindow);
    QVERIFY(mainWindow->isVisible() == false);

    QTemporaryDir copied(g_testData->filePath(QStringLiteral("quick-add-keyboard-XXXXXX")));
    QVERIFY(copied.isValid());
    const QString firstPath = QDir(copied.path()).filePath(QStringLiteral("keyboard-one.txt"));
    QFile firstFile(firstPath);
    QVERIFY(firstFile.open(QIODevice::WriteOnly));
    firstFile.close();
    const QString firstCollection = controller.fileShelf()->createCollection(QStringLiteral("Keyboard A"));
    const QString secondCollection = controller.fileShelf()->createCollection(QStringLiteral("Keyboard B"));
    QVERIFY(!firstCollection.isEmpty());
    QVERIFY(!secondCollection.isEmpty());
    QVERIFY(controller.fileShelf()->setCollectionFavorite(firstCollection, true));
    QApplication::clipboard()->setMimeData(new QMimeData);
    auto *mime = new QMimeData;
    mime->setUrls({QUrl::fromLocalFile(firstPath)});
    QApplication::clipboard()->setMimeData(mime);

    controller.startFileShelfQuickAdd();
    QObject *popupObject = mainWindow->findChild<QObject *>(QStringLiteral("fileShelfQuickAddPopup"));
    QVERIFY(popupObject);
    QTRY_VERIFY(popupObject->property("visible").toBool());
    auto *popup = qobject_cast<QQuickWindow *>(popupObject);
    QVERIFY(popup);
    QVERIFY(popup->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("retro-file-shelf-quick-add.png"))));
    QVERIFY(!mainWindow->isVisible());
    QQuickItem *search = findItem(popup->contentItem(), QStringLiteral("fileShelfQuickAddSearch"));
    QVERIFY(search);
    search->forceActiveFocus();
    QTRY_VERIFY(search->hasActiveFocus());
    QTest::keyClick(popup, Qt::Key_Down);
    QTest::keyClick(popup, Qt::Key_Return);
    QTRY_VERIFY(!popupObject->property("visible").toBool());
    const QVector<FileShelfRecord> entries = controller.screenshots()->database()->fileShelfEntries();
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries.first().collectionIds, QStringList{secondCollection});
    QCOMPARE(QApplication::clipboard()->mimeData()->urls(), QList<QUrl>{QUrl::fromLocalFile(firstPath)});

    controller.startFileShelfQuickAdd();
    QTRY_VERIFY(popupObject->property("visible").toBool());
    QTest::keyClick(popup, Qt::Key_Escape);
    QTRY_VERIFY(!popupObject->property("visible").toBool());
    QCOMPARE(controller.fileShelf()->pendingQuickAddCount(), 0);
    QCOMPARE(controller.screenshots()->database()->fileShelfEntries().size(), 1);
}

void UnitTests::clipboardAndQrTextLayouts()
{
    ApplicationController controller;
    ClipboardSnapshot text;
    text.type=QStringLiteral("text");text.text=QStringLiteral("Readable clipboard preview with enough text to wrap across lines.");
    controller.screenshots()->clipboardService()->processContentChange(text,false);
    QImage image(160,100,QImage::Format_ARGB32);image.fill(Qt::blue);
    controller.screenshots()->clipboardService()->processImageChange(image,false);
    controller.clipboardHistory()->finishPendingSaves();
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("thumbnail"),new ThumbnailProvider);
    engine.addImageProvider(QStringLiteral("qrpreview"),new QrImageProvider(controller.qrCode()));
    for(const auto &entry:QList<QPair<QString,QObject *>>{{QStringLiteral("app"),&controller},{QStringLiteral("settings"),controller.settings()},{QStringLiteral("profiles"),controller.profiles()},{QStringLiteral("screenshots"),controller.screenshots()},{QStringLiteral("clipboardHistory"),controller.clipboardHistory()},{QStringLiteral("fileShelf"),controller.fileShelf()},{QStringLiteral("qrCode"),controller.qrCode()},{QStringLiteral("hotkeys"),controller.hotkeys()},{QStringLiteral("actions"),controller.actions()},{QStringLiteral("actionRunner"),controller.actionRunner()},{QStringLiteral("windowArrangements"),controller.windowArrangements()},{QStringLiteral("commandPalette"),controller.commandPalette()}})
        engine.rootContext()->setContextProperty(entry.first,entry.second);
    QSignalSpy warnings(&engine,&QQmlEngine::warnings);
    engine.loadFromModule(QStringLiteral("ScreenshotHotkeyManagerTest"),QStringLiteral("Main"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());QVERIFY(window);
    window->show();QVERIFY(QTest::qWaitForWindowExposed(window));
    for(const QString &theme:{QStringLiteral("dark"),QStringLiteral("light")}){
        QVERIFY(controller.settings()->setAppearance(theme));
        for(const QSize &size:{QSize(1040,680),QSize(1360,850)}){
            window->resize(size);controller.setCurrentPage(QStringLiteral("Clipboard History"));QTest::qWait(100);
            QQuickItem *list=findItem(window->contentItem(),QStringLiteral("clipboardHistoryList"));QVERIFY(list);
            QVector<QQuickItem *> rows;
            std::function<void(QQuickItem *)> collect=[&](QQuickItem *item){
                if(item->objectName()==QStringLiteral("clipboardHistoryEntry"))rows.append(item);
                for(auto *child:item->childItems())collect(child);
            };collect(list);
            QCOMPARE(rows.size(),2);
            for(auto *row:rows){
                auto *actions=findItem(row,QStringLiteral("clipboardHistoryActions"));QVERIFY(actions);
                const QPointF bottom=actions->mapToItem(row,QPointF(actions->width(),actions->height()));
                QVERIFY2(bottom.y()<=row->height()+0.5,"History actions extend outside their card");
                auto *preview=findItem(row,QStringLiteral("clipboardHistoryPreview"));QVERIFY(preview);
                QCOMPARE(preview->property("color").value<QColor>(),controller.settings()->palette().value(QStringLiteral("#dedde3")).value<QColor>());
            }
            QVERIFY(window->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("history-text-%1-%2.png").arg(theme).arg(size.width()))));
            controller.setCurrentPage(QStringLiteral("QR Codes"));QTest::qWait(80);
            auto *generatePanel=findItem(window->contentItem(),QStringLiteral("qrGeneratePanel"));
            auto *decodePanel=findItem(window->contentItem(),QStringLiteral("qrDecodePanel"));
            QVERIFY(generatePanel&&decodePanel);
            const QRectF generateRect(generatePanel->position(),generatePanel->size());
            const QRectF decodeRect(decodePanel->position(),decodePanel->size());
            QVERIFY2(!generateRect.intersects(decodeRect),"QR panels overlap");
            QVERIFY(generatePanel->x()>=0&&generatePanel->x()+generatePanel->width()<=generatePanel->parentItem()->width()+0.5);
            QVERIFY(decodePanel->x()>=0&&decodePanel->x()+decodePanel->width()<=decodePanel->parentItem()->width()+0.5);
            for(const QString &name:{QStringLiteral("qrTextInput"),QStringLiteral("qrDecodedContent")}){
                auto *area=findItem(window->contentItem(),name);QVERIFY(area);
                QVERIFY(area->property("topPadding").toReal()>=0);
                auto *placeholder=findItem(area,QStringLiteral("insetPlaceholder"));QVERIFY(placeholder);
                QVERIFY(placeholder->isVisible());QVERIFY(placeholder->y()>=0);
                QVERIFY(placeholder->y()+placeholder->height()<=area->height()+0.5);
                area->forceActiveFocus();QTest::qWait(20);QVERIFY(placeholder->y()>=0);
                area->setProperty("text",QStringLiteral("Example content"));QVERIFY(!placeholder->isVisible());
                area->setProperty("text",QString());QVERIFY(placeholder->isVisible());
            }
            QVERIFY(window->grabWindow().save(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("qr-text-%1-%2.png").arg(theme).arg(size.width()))));
        }
    }
    QCOMPARE(warnings.count(),0);
}
