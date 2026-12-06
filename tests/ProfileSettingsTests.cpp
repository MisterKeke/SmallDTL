#include "UnitTests.h"

void UnitTests::oversizedProfileEditPreservesSavedState()
{
    SettingsManager settings;
    ProfileManager profiles(&settings);
    ActionManager actions(&profiles);
    const QString id = profiles.activeProfileId();
    const QString sequence = actions.createSequence(QStringLiteral("Size boundary"));
    const QString step = actions.addStep(sequence, QStringLiteral("launchApplication"));
    QVERIFY(actions.updateStep(sequence, step, {{QStringLiteral("arguments"), QStringLiteral("--original")}}));
    const QString path = QDir(AppDataPaths::root()).filePath(QStringLiteral("profiles/") + id + QStringLiteral(".json"));
    auto read = [&] { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); };
    const QByteArray before = read();
    QVERIFY(!before.isEmpty());
    QSignalSpy errors(&profiles, &ProfileManager::errorOccurred);
    QVERIFY(!actions.updateStep(sequence, step, {{QStringLiteral("arguments"), QString(5 * 1024 * 1024, QLatin1Char('x'))}}));
    QCOMPARE(read(), before);
    QVERIFY(!errors.isEmpty());
    QVERIFY(errors.last().first().toString().contains(QStringLiteral("4 MiB")));
    QCOMPARE(actions.steps(sequence).first().toMap().value(QStringLiteral("arguments")).toString(), QStringLiteral("--original"));
    ProfileManager restarted(&settings);
    QVERIFY(restarted.profileById(id));
    QCOMPARE(restarted.profileById(id)->sequences.first().steps.first().arguments, QStringLiteral("--original"));
}

void UnitTests::startupErrorsReachTheInterface()
{
    QFile file(QDir(AppDataPaths::root()).filePath(QStringLiteral("actions.json")));QVERIFY(file.open(QIODevice::WriteOnly));file.write("{broken");file.close();
    ApplicationController controller;QTRY_VERIFY(controller.statusIsError());QVERIFY(controller.statusMessage().contains(QStringLiteral("Legacy action")));
}

void UnitTests::profileExportImportAndDetails()
{
    SettingsManager settings;ProfileManager profiles(&settings);ActionManager actions(&profiles);
    const QString original=profiles.activeProfileId();
    QVERIFY(profiles.setDetails(original,QStringLiteral("Development environment"),QStringLiteral("D")));
    const QString sequence=actions.createSequence(QStringLiteral("Switch back"));
    const QString step=actions.addStep(sequence,QStringLiteral("switchProfile"));
    QVERIFY(actions.updateStep(sequence,step,{{QStringLiteral("targetProfileId"),original}}));
    HotkeyAssignment binding;binding.id=QStringLiteral("export-binding");binding.key=Qt::Key_F19;binding.modifiers=Qt::AltModifier;binding.actionType=QStringLiteral("sequence");binding.sequenceId=sequence;
    QVERIFY(profiles.addHotkey(original,binding));
    QVERIFY(profiles.setActivationShortcut(original,Qt::Key_F20,Qt::AltModifier));
    const QString path=QDir(AppDataPaths::root()).filePath(QStringLiteral("export.json"));
    QVERIFY(profiles.exportProfile(original,path));
    const QString imported=profiles.importProfile(path);QVERIFY(!imported.isEmpty());QVERIFY(imported!=original);
    const auto *p=profiles.profileById(imported);QVERIFY(p);QCOMPARE(p->description,QStringLiteral("Development environment"));QCOMPARE(p->icon,QStringLiteral("D"));QCOMPARE(p->activationKey,0);QVERIFY(!p->isDefault);QVERIFY(!p->hotkeys.first().enabled);
    QCOMPARE(p->sequences.first().steps.first().targetProfileId,imported);
    QCOMPARE(p->hotkeys.first().sequenceId,p->sequences.first().id);
    QVERIFY(p->sequences.first().id!=sequence);
}

void UnitTests::invalidGlobalConfigurationIsPreserved()
{
    SettingsManager settings;ProfileManager initial(&settings);
    const QString path=QDir(AppDataPaths::root()).filePath(QStringLiteral("profiles/global.json"));
    QFile future(path);QVERIFY(future.open(QIODevice::WriteOnly));const QByteArray bytes=QByteArrayLiteral("{\"schemaVersion\":99}");future.write(bytes);future.close();
    ProfileManager profiles(&settings);QVERIFY(!profiles.startupMessages().isEmpty());
    HotkeyAssignment assignment;assignment.id=QStringLiteral("safe-id");assignment.key=Qt::Key_F20;assignment.modifiers=Qt::ControlModifier;
    QVERIFY(!profiles.addHotkey(QStringLiteral("global"),assignment));QVERIFY(future.open(QIODevice::ReadOnly));QCOMPARE(future.readAll(),bytes);
}

void UnitTests::profileSerializationRoundTrip()
{
    SettingsManager settings;
    ProfileManager profiles(&settings);
    const QString profileId = profiles.createProfile(QStringLiteral("Serialization profile"));
    QVERIFY(!profileId.isEmpty());
    QVERIFY(profiles.setActiveProfile(profileId));
    ActionManager actions(&profiles);
    const QString sequence=actions.createSequence(QStringLiteral("Serialized actions"));
    QVERIFY(!actions.addStep(sequence,QStringLiteral("wait")).isEmpty());
    HotkeyAssignment assignment;
    assignment.id = QStringLiteral("sequence-assignment");
    assignment.key = Qt::Key_K;
    assignment.modifiers = Qt::ControlModifier;
    assignment.actionType = QStringLiteral("sequence");
    assignment.sequenceId = sequence;
    QVERIFY(profiles.addHotkey(profileId, assignment));

    ProfileManager restored(&settings);
    const Profile *profile = restored.profileById(profileId);
    QVERIFY(profile);
    QCOMPARE(profile->hotkeys.size(), 1);
    QCOMPARE(profile->hotkeys.first().actionType, QStringLiteral("sequence"));
    QCOMPARE(profile->hotkeys.first().sequenceId, sequence);
    QCOMPARE(profile->sequences.size(),1);
}

void UnitTests::settingsFailureAndFutureSchemaPreserveState()
{
    SettingsManager settings;
    const QString file=QDir(AppDataPaths::root()).filePath(QStringLiteral("settings.json"));
    QVERIFY(QFile::rename(file,file+QStringLiteral(".original")));QVERIFY(QDir().mkpath(file));
    QSignalSpy errors(&settings,&SettingsManager::errorOccurred);
    const bool before=settings.closeToTray();QVERIFY(!settings.setCloseToTray(!before));QCOMPARE(settings.closeToTray(),before);QCOMPARE(errors.count(),1);
    QVERIFY(QDir().rmdir(file));
    QFile future(file);QVERIFY(future.open(QIODevice::WriteOnly));const QByteArray bytes=QByteArrayLiteral("{\"schemaVersion\":99,\"closeToTray\":false}");future.write(bytes);future.close();
    SettingsManager newer;QVERIFY(!newer.startupMessages().isEmpty());QVERIFY(!newer.setCloseToTray(false));
    QVERIFY(future.open(QIODevice::ReadOnly));QCOMPARE(future.readAll(),bytes);
}

void UnitTests::profileCrudAndActivation()
{
    SettingsManager settings;
    ProfileManager profiles(&settings);
    const QString profileId = profiles.createProfile(QStringLiteral("Work"));
    QVERIFY(!profileId.isEmpty());
    QVERIFY(profiles.renameProfile(profileId, QStringLiteral("Focused work")));
    QCOMPARE(profiles.profileInfo(profileId).value(QStringLiteral("name")).toString(),
             QStringLiteral("Focused work"));
    const QString copyId = profiles.duplicateProfile(profileId);
    QVERIFY(!copyId.isEmpty());
    QVERIFY(profiles.setActiveProfile(profileId));
    QCOMPARE(profiles.activeProfileId(), profileId);
    QVERIFY(profiles.deleteProfile(profileId));
    QVERIFY(!profiles.profileById(profileId));
    QVERIFY(!profiles.activeProfileId().isEmpty());
    QVERIFY(profiles.profileById(profiles.activeProfileId()));
    QVERIFY(!profiles.deleteProfile(profiles.activeProfileId()));
    QCOMPARE(profiles.rowCount(), 2);
}

void UnitTests::settingsPreferencesRoundTrip()
{
    SettingsManager settings;
    QVERIFY(settings.setFilenamePattern(QStringLiteral("Capture_{date}_{time}")));
    QVERIFY(!settings.setFilenamePattern(QStringLiteral("../{timestamp}")));
    QVERIFY(settings.setAppearance(QStringLiteral("light")));QVERIFY(!settings.darkTheme());
    QVERIFY(settings.setAccentColor(QStringLiteral("#4287f5")));
    QVERIFY(settings.setNotificationsEnabled(false));QVERIFY(settings.setMinimizeToTray(true));
    QVERIFY(settings.setAutomaticClipboardSavingEnabled(true));
    QVERIFY(settings.setAutomaticClipboardSaveTagId(QStringLiteral("tag-identifier")));
#ifdef Q_OS_WIN
    QVERIFY(settings.setStartWithWindows(true));
    QSettings startup(QDir(AppDataPaths::root()).filePath(QStringLiteral("test-startup.ini")),QSettings::IniFormat);
    QVERIFY(startup.value(QStringLiteral("ScreenshotHotkeyManager")).toString().startsWith(QLatin1Char('"')));
#endif
    SettingsManager restored;QCOMPARE(restored.filenamePattern(),settings.filenamePattern());QCOMPARE(restored.accentColor(),settings.accentColor());QVERIFY(!restored.notificationsEnabled());QVERIFY(restored.minimizeToTray());QVERIFY(!restored.darkTheme());QVERIFY(restored.automaticClipboardSavingEnabled());QCOMPARE(restored.automaticClipboardSaveTagId(),QStringLiteral("tag-identifier"));
    const QColor accent=restored.palette().value(QStringLiteral("#e96782")).value<QColor>();QCOMPARE(accent,QColor(QStringLiteral("#4287f5")));
}

void UnitTests::visualStylePreferenceIsBackwardCompatibleAndPersistent()
{
    const QString filePath = QDir(AppDataPaths::root()).filePath(QStringLiteral("settings.json"));
    QDir().mkpath(AppDataPaths::root());
    QFile legacy(filePath);
    QVERIFY(legacy.open(QIODevice::WriteOnly));
    const QJsonObject oldSettings{{QStringLiteral("schemaVersion"), 1},
                                  {QStringLiteral("appearance"), QStringLiteral("system")},
                                  {QStringLiteral("accentColor"), QStringLiteral("#4287f5")},
                                  {QStringLiteral("futurePreference"), QJsonObject{{QStringLiteral("kept"), true}}}};
    legacy.write(QJsonDocument(oldSettings).toJson());
    legacy.close();

    SettingsManager settings;
    QCOMPARE(settings.visualStyle(), QStringLiteral("standard"));
    QCOMPARE(settings.appearance(), QStringLiteral("system"));
    QCOMPARE(settings.accentColor(), QStringLiteral("#4287f5"));
    QVERIFY(settings.setVisualStyle(QStringLiteral("retro-arcade")));
    QVERIFY(settings.retroArcade());
    QVERIFY(settings.darkTheme());
    QCOMPARE(settings.palette().value(QStringLiteral("accent")).value<QColor>(), QColor(QStringLiteral("#00d9ff")));
    QCOMPARE(settings.palette().value(QStringLiteral("selection")).value<QColor>(), QColor(QStringLiteral("#0752e6")));
    QVERIFY(!settings.setVisualStyle(QStringLiteral("neon")));

    SettingsManager restored;
    QCOMPARE(restored.visualStyle(), QStringLiteral("retro-arcade"));
    QCOMPARE(restored.appearance(), QStringLiteral("system"));
    QCOMPARE(restored.accentColor(), QStringLiteral("#4287f5"));
    QVERIFY(restored.setAppearance(QStringLiteral("light")));
    QVERIFY(restored.darkTheme());
    QVERIFY(restored.setVisualStyle(QStringLiteral("standard")));
    QVERIFY(!restored.darkTheme());
    QCOMPARE(restored.palette().value(QStringLiteral("accent")).value<QColor>(), QColor(QStringLiteral("#4287f5")));

    QFile saved(filePath);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    const QJsonObject persisted = QJsonDocument::fromJson(saved.readAll()).object();
    QCOMPARE(persisted.value(QStringLiteral("visualStyle")).toString(), QStringLiteral("standard"));
    QCOMPARE(persisted.value(QStringLiteral("futurePreference")).toObject().value(QStringLiteral("kept")).toBool(), true);
}
