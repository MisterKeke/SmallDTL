#pragma once

#include <QObject>
#include <QString>

#include "../hotkeys/BuiltinShortcuts.h"

class ActionManager;
class HotkeyManager;
class ProfileManager;
class SettingsManager;
class WindowArrangementManager;

class ApplicationShortcutCoordinator final : public QObject
{
    Q_OBJECT

public:
    ApplicationShortcutCoordinator(SettingsManager *settings, ProfileManager *profiles,
                                   HotkeyManager *hotkeys, ActionManager *actions,
                                   WindowArrangementManager *windowArrangements,
                                   QObject *parent = nullptr);

    bool setBuiltinShortcut(BuiltinShortcuts::Id id, int key, int modifiers);
    bool setProfileActivationShortcut(const QString &profileId, int key, int modifiers);
    bool addHotkey(int key, int modifiers, const QString &actionType,
                   const QString &targetProfileId, const QString &sequenceId,
                   const QString &layoutId = {});
    bool updateHotkey(const QString &assignmentId, int key, int modifiers,
                      const QString &actionType, const QString &targetProfileId,
                      const QString &sequenceId, bool enabled, const QString &layoutId = {});
    bool setHotkeyEnabled(const QString &assignmentId, bool enabled);
    bool removeHotkey(const QString &assignmentId);
    QString formatShortcut(int key, int modifiers) const;

signals:
    void statusRequested(const QString &message, bool isError);

private:
    bool hasBindingConflict(int key, int modifiers, const QString &exceptId = {}) const;
    bool validAssignment(const QString &actionType, const QString &targetProfileId,
                         const QString &sequenceId, const QString &layoutId = {}) const;
    void setStatus(const QString &message, bool isError = false);

    SettingsManager *m_settings = nullptr;
    ProfileManager *m_profiles = nullptr;
    HotkeyManager *m_hotkeys = nullptr;
    ActionManager *m_actions = nullptr;
    WindowArrangementManager *m_windowArrangements = nullptr;
};
