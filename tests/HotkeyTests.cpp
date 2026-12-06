#include "UnitTests.h"

void UnitTests::globalShortcutConflictValidation()
{
    ApplicationController controller;
    const int modifiers=Qt::ControlModifier|Qt::AltModifier|Qt::ShiftModifier;
    controller.setHotkeyScope(true);QVERIFY(controller.addHotkey(Qt::Key_F20,modifiers,QStringLiteral("saveScreenshot"),QString(),QString()));
    controller.setHotkeyScope(false);QVERIFY(!controller.addHotkey(Qt::Key_F20,modifiers,QStringLiteral("saveScreenshot"),QString(),QString()));
    QVERIFY(!controller.setProfileActivationShortcut(controller.profiles()->activeProfileId(),Qt::Key_F20,modifiers));
}

void UnitTests::globalHotkeysScopeAndNativeRegistration()
{
#ifdef Q_OS_WIN
    SettingsManager settings;
    const int testModifiers = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier;
    QVERIFY(settings.setClipboardHistoryShortcut(Qt::Key_F19, testModifiers));
    QVERIFY(settings.setFileShelfShortcut(Qt::Key_F18, testModifiers));
    ProfileManager profiles(&settings);HotkeyManager manager(&profiles,&settings,nullptr);QWindow owner;manager.setOwnerWindow(&owner);
    const QString original=profiles.activeProfileId();const QString second=profiles.createProfile(QStringLiteral("Other"));
    HotkeyAssignment global;global.id=QStringLiteral("global-action");global.key=Qt::Key_F20;global.modifiers=Qt::ControlModifier|Qt::AltModifier|Qt::ShiftModifier;
    QVERIFY(profiles.addHotkey(QStringLiteral("global"),global));
    if (!manager.isRegistered(global.id))
        QSKIP("Windows denied native hotkey registration in this execution environment.");
    QVERIFY(manager.isRegistered(QStringLiteral("clipboard-history")));
    QCOMPARE(manager.clipboardHistoryStatus(), QStringLiteral("Registered globally"));
    const int historyNativeId=manager.nativeIdFor(QStringLiteral("clipboard-history"));
    QSignalSpy historyTriggered(&manager,&HotkeyManager::clipboardHistoryTriggered);
    QVERIFY(PostThreadMessageW(GetCurrentThreadId(),WM_HOTKEY,WPARAM(historyNativeId),0));QTRY_COMPARE(historyTriggered.count(),1);
    QVERIFY(manager.isRegistered(QStringLiteral("file-shelf")));
    QCOMPARE(manager.fileShelfStatus(), QStringLiteral("Registered globally"));
    const int shelfNativeId = manager.nativeIdFor(QStringLiteral("file-shelf"));
    QSignalSpy shelfTriggered(&manager, &HotkeyManager::fileShelfTriggered);
    QVERIFY(PostThreadMessageW(GetCurrentThreadId(), WM_HOTKEY, WPARAM(shelfNativeId), 0));
    QTRY_COMPARE(shelfTriggered.count(), 1);
    const int globalNativeId=manager.nativeIdFor(global.id);
    QVERIFY(profiles.setActivationShortcut(second,Qt::Key_F21,Qt::ControlModifier|Qt::AltModifier|Qt::ShiftModifier));const QString activation=QStringLiteral("activation:")+second;QVERIFY(manager.isRegistered(activation));const int activationNativeId=manager.nativeIdFor(activation);
    HotkeyAssignment active=global;active.id=QStringLiteral("profile-action");active.key=Qt::Key_F22;QVERIFY(profiles.addHotkey(original,active));QVERIFY(manager.isRegistered(active.id));
    QVERIFY(profiles.setActiveProfile(second));QVERIFY(!manager.isRegistered(active.id));QCOMPARE(manager.nativeIdFor(global.id),globalNativeId);QCOMPARE(manager.nativeIdFor(activation),activationNativeId);
    QVERIFY(profiles.setActiveProfile(original));QVERIFY(manager.isRegistered(active.id));
    QSignalSpy triggered(&manager,&HotkeyManager::actionTriggered);
    QVERIFY(PostThreadMessageW(GetCurrentThreadId(),WM_HOTKEY,WPARAM(globalNativeId),0));QTRY_COMPARE(triggered.count(),1);
    manager.setRecording(true);QVERIFY(!manager.isRegistered(global.id));manager.setRecording(false);QTRY_VERIFY(manager.isRegistered(global.id));
    constexpr int competingId=0xbffe;QVERIFY(RegisterHotKey(nullptr,competingId,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,VK_F23));
    const auto release=qScopeGuard([]{UnregisterHotKey(nullptr,competingId);});
    active.id=QStringLiteral("conflicting");active.key=Qt::Key_F23;QVERIFY(profiles.addHotkey(original,active));QVERIFY(!manager.isRegistered(active.id));
#else
    QSKIP("Windows native hotkey registration requires Windows.");
#endif
}

void UnitTests::hotkeyEditorRestoresRejectedEdits()
{
    ApplicationController controller;
    QVERIFY(controller.addHotkey(Qt::Key_F19,Qt::ControlModifier,QStringLiteral("saveScreenshot"),QString(),QString()));
    controller.setCurrentPage(QStringLiteral("Hotkeys"));
    QQmlApplicationEngine engine;engine.addImageProvider(QStringLiteral("thumbnail"),new ThumbnailProvider);engine.addImageProvider(QStringLiteral("qrpreview"),new QrImageProvider(controller.qrCode()));
    for(const auto &entry:QList<QPair<QString,QObject *>>{{QStringLiteral("app"),&controller},{QStringLiteral("settings"),controller.settings()},{QStringLiteral("profiles"),controller.profiles()},{QStringLiteral("screenshots"),controller.screenshots()},{QStringLiteral("clipboardHistory"),controller.clipboardHistory()},{QStringLiteral("fileShelf"),controller.fileShelf()},{QStringLiteral("qrCode"),controller.qrCode()},{QStringLiteral("hotkeys"),controller.hotkeys()},{QStringLiteral("actions"),controller.actions()},{QStringLiteral("actionRunner"),controller.actionRunner()},{QStringLiteral("windowArrangements"),controller.windowArrangements()},{QStringLiteral("commandPalette"),controller.commandPalette()}})engine.rootContext()->setContextProperty(entry.first,entry.second);
    QSignalSpy warnings(&engine,&QQmlEngine::warnings);engine.loadFromModule(QStringLiteral("ScreenshotHotkeyManagerTest"),QStringLiteral("Main"));QVERIFY(!engine.rootObjects().isEmpty());
    auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());QVERIFY(window);window->show();QVERIFY(QTest::qWaitForWindowExposed(window));QTest::qWait(80);
    auto *picker=findItem(window->contentItem(),QStringLiteral("hotkeyActionTypePicker"));QVERIFY(picker);
    picker->setProperty("currentIndex",2);QVERIFY(QMetaObject::invokeMethod(picker,"activated",Q_ARG(int,2)));
    QCOMPARE(picker->property("currentIndex").toInt(),0);QVERIFY(controller.statusIsError());

    const auto pickerCount = [window](const QString &name) {
        const auto *target = findItem(window->contentItem(), name);
        return target ? target->property("count").toInt() : -1;
    };
    const QString profilePickerName = QStringLiteral("hotkeyProfileTargetPicker");
    const QString sequencePickerName = QStringLiteral("newHotkeySequencePicker");
    const int initialProfileCount = pickerCount(profilePickerName);
    const int initialSequenceCount = pickerCount(sequencePickerName);
    QVERIFY(initialProfileCount >= 0);
    QVERIFY(initialSequenceCount >= 0);
    QVERIFY(!controller.profiles()->createProfile(QStringLiteral("New shortcut target")).isEmpty());
    QTRY_COMPARE(pickerCount(profilePickerName), initialProfileCount + 1);
    const QString sequenceId = controller.actions()->createSequence(QStringLiteral("New shortcut sequence"));
    QVERIFY(!sequenceId.isEmpty());
    QTRY_COMPARE(pickerCount(sequencePickerName), initialSequenceCount + 1);
    QVERIFY(controller.actions()->deleteSequence(sequenceId));
    QTRY_COMPARE(pickerCount(sequencePickerName), initialSequenceCount);

    const QString path=QDir(AppDataPaths::root()).filePath(QStringLiteral("profiles/%1.json").arg(controller.profiles()->activeProfileId()));
    QVERIFY(QFile::rename(path,path+QStringLiteral(".original")));QVERIFY(QDir().mkpath(path));
    auto *toggle=findItem(window->contentItem(),QStringLiteral("hotkeyEnabledSwitch"));QVERIFY(toggle);QTest::qWait(50);
    QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,toggle->mapToScene(QPointF(toggle->width()/2,toggle->height()/2)).toPoint());
    QTRY_VERIFY(toggle->property("checked").toBool());QVERIFY(controller.profiles()->activeProfile()->hotkeys.first().enabled);
    QVERIFY(QDir().rmdir(path));QVERIFY(QFile::rename(path+QStringLiteral(".original"),path));
    QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,toggle->mapToScene(QPointF(toggle->width()/2,toggle->height()/2)).toPoint());
    QTRY_VERIFY(!controller.profiles()->activeProfile()->hotkeys.first().enabled);
    QTRY_VERIFY(findItem(window->contentItem(),QStringLiteral("hotkeyEnabledSwitch")) && !findItem(window->contentItem(),QStringLiteral("hotkeyEnabledSwitch"))->property("checked").toBool());
    QCOMPARE(warnings.count(),0);
}

void UnitTests::hotkeyConflictAndScope()
{
    Profile active;
    active.id = QStringLiteral("active");
    HotkeyAssignment used;
    used.id = QStringLiteral("one");
    used.key = Qt::Key_K;
    used.modifiers = Qt::ControlModifier;
    active.hotkeys.append(used);
    QVERIFY(HotkeyUtils::assignmentConflict(active.hotkeys, Qt::Key_K, Qt::ControlModifier));
    QVERIFY(!HotkeyUtils::assignmentConflict(active.hotkeys, Qt::Key_L, Qt::ControlModifier));

    Profile other;
    other.id = QStringLiteral("other");
    other.activationKey = Qt::Key_F8;
    other.activationModifiers = Qt::AltModifier;
    QVector<Profile> profiles{active, other};
    QVERIFY(HotkeyUtils::profileActivationConflict(profiles, Qt::Key_F8, Qt::AltModifier));
    QVERIFY(!HotkeyUtils::profileActivationConflict(profiles, Qt::Key_F8, Qt::AltModifier,
                                                    QStringLiteral("other")));

    used.enabled = false;
    active.hotkeys[0] = used;
    QVERIFY(!HotkeyUtils::assignmentConflict(active.hotkeys, Qt::Key_K, Qt::ControlModifier));
    QVERIFY(HotkeyUtils::sameShortcut(Qt::Key_K, Qt::ControlModifier,
                                      Qt::Key_K, Qt::ControlModifier));
    other.hotkeys.append(HotkeyAssignment{QStringLiteral("inactive"), Qt::Key_L,
                                           Qt::ControlModifier});
    profiles[0] = active;
    profiles[1] = other;
    QVERIFY(!HotkeyUtils::anyProfileAssignmentConflict(profiles, Qt::Key_K, Qt::ControlModifier));
    QVERIFY(HotkeyUtils::anyProfileAssignmentConflict(profiles, Qt::Key_L, Qt::ControlModifier));
}

void UnitTests::recorderFocusAndModifiedControlKeys()
{
    ApplicationController controller;QQmlEngine engine;engine.rootContext()->setContextProperty(QStringLiteral("app"),&controller);engine.rootContext()->setContextProperty(QStringLiteral("settings"),controller.settings());
    QQuickWindow window;window.resize(400,200);QQmlComponent component(&engine,QUrl::fromLocalFile(QStringLiteral(TEST_QML_DIR "/components/HotkeyRecorder.qml")));QTRY_VERIFY(component.status()!=QQmlComponent::Loading);
    std::unique_ptr<QObject> object(component.create());QVERIFY2(object,qPrintable(component.errorString()));auto *recorder=qobject_cast<QQuickItem *>(object.get());recorder->setParentItem(window.contentItem());window.show();QVERIFY(QTest::qWaitForWindowExposed(&window));
    recorder->forceActiveFocus();recorder->setProperty("recording",true);QSignalSpy recorded(recorder,SIGNAL(recorded(int,int)));
    QTest::keyClick(&window,Qt::Key_Delete,Qt::ControlModifier);QCOMPARE(recorded.count(),1);QCOMPARE(recorded.first().at(0).toInt(),int(Qt::Key_Delete));QCOMPARE(recorded.first().at(1).toInt(),int(Qt::ControlModifier));
    recorder->forceActiveFocus();recorder->setProperty("recording",true);
    const int numpadModifiers = int(Qt::AltModifier | Qt::KeypadModifier);
    QTest::keyClick(&window, Qt::Key_5, Qt::KeyboardModifiers(numpadModifiers));
    QCOMPARE(recorded.count(), 2);
    QCOMPARE(recorded.at(1).at(0).toInt(), int(Qt::Key_5));
    QCOMPARE(recorded.at(1).at(1).toInt(), numpadModifiers);
    recorder->setProperty("recording",true);recorder->setVisible(false);QVERIFY(!recorder->property("recording").toBool());
    recorder->setVisible(true);recorder->forceActiveFocus();recorder->setProperty("recording",true);QQuickItem other(window.contentItem());other.setParentItem(window.contentItem());other.forceActiveFocus();QVERIFY(!recorder->property("recording").toBool());
}
