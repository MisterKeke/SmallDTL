#include "ApplicationShortcutCoordinator.h"

#include "../actions/ActionManager.h"
#include "../hotkeys/HotkeyManager.h"
#include "../hotkeys/HotkeyUtils.h"
#include "../profiles/ProfileManager.h"
#include "../settings/SettingsManager.h"
#include "../windows/WindowArrangementManager.h"

#include <QUuid>

namespace {
bool isReservedPasteShortcut(int key, int modifiers)
{
    return key == Qt::Key_V && modifiers == int(Qt::ControlModifier);
}
}

ApplicationShortcutCoordinator::ApplicationShortcutCoordinator(
    SettingsManager *settings, ProfileManager *profiles, HotkeyManager *hotkeys,
    ActionManager *actions, WindowArrangementManager *windowArrangements, QObject *parent)
    : QObject(parent), m_settings(settings), m_profiles(profiles), m_hotkeys(hotkeys),
      m_actions(actions), m_windowArrangements(windowArrangements)
{
}

void ApplicationShortcutCoordinator::setStatus(const QString &message, bool isError)
{
    emit statusRequested(message, isError);
}

bool ApplicationShortcutCoordinator::setBuiltinShortcut(BuiltinShortcuts::Id id, int key, int modifiers)
{
    if (key != 0 && isReservedPasteShortcut(key, modifiers)) {
        setStatus(QStringLiteral("Ctrl+V is reserved for screenshot paste while the Screenshots page is open."), true);
        return false;
    }
    if (key != 0 && !HotkeyManager::isSupportedKey(key, modifiers)) {
        setStatus(QStringLiteral("Choose a supported shortcut with at least one modifier."), true);
        return false;
    }

    if (key != 0) {
        using BuiltinShortcuts::Id;
        struct NamedConflict { Id peer; const char *message; };
        static constexpr NamedConflict namedConflicts[] = {
            {Id::FileShelf, "That shortcut is already assigned to the file shelf."},
            {Id::FileShelfQuickAdd, "That shortcut is already assigned to File Shelf quick-add."},
            {Id::CommandPalette, "That shortcut is already assigned to the command palette."}
        };
        if (id == Id::ClipboardHistory || id == Id::FileShelf) {
            for (const NamedConflict &conflict : namedConflicts) {
                if (conflict.peer == id || !BuiltinShortcuts::definition(conflict.peer).matches(*m_settings, key, modifiers))
                    continue;
                setStatus(QString::fromLatin1(conflict.message), true);
                return false;
            }
        }
        if (hasBindingConflict(key, modifiers, BuiltinShortcuts::registrationId(id)) ||
            HotkeyUtils::assignmentConflict(m_profiles->globalProfile().hotkeys, key, modifiers) ||
            HotkeyUtils::anyProfileAssignmentConflict(m_profiles->profiles(), key, modifiers)) {
            setStatus(QStringLiteral("That shortcut is already assigned. Choose a different combination."), true);
            return false;
        }
    }
    const auto &binding = BuiltinShortcuts::definition(id);
    return (m_settings->*binding.writeBinding)(key, modifiers);
}

bool ApplicationShortcutCoordinator::setProfileActivationShortcut(const QString &profileId,
                                                                   int key, int modifiers)
{
    if (key != 0 && isReservedPasteShortcut(key, modifiers)) {
        setStatus(QStringLiteral("Ctrl+V is reserved for screenshot paste while the Screenshots page is open."), true);
        return false;
    }
    if (key != 0 && !HotkeyManager::isSupportedKey(key, modifiers)) {
        setStatus(QStringLiteral("Use a supported key with Ctrl, Alt, Shift, or Windows."), true);
        return false;
    }
    if (key != 0 && (hasBindingConflict(key, modifiers, QStringLiteral("activation:") + profileId) ||
                     HotkeyUtils::anyProfileAssignmentConflict(m_profiles->profiles(), key, modifiers) ||
                     HotkeyUtils::assignmentConflict(m_profiles->globalProfile().hotkeys, key, modifiers))) {
        setStatus(QStringLiteral("That shortcut is already assigned in a global or profile scope."), true);
        return false;
    }
    if (!m_profiles->setActivationShortcut(profileId, key, modifiers)) {
        setStatus(QStringLiteral("Could not save that profile activation shortcut."), true);
        return false;
    }
    setStatus(key == 0 ? QStringLiteral("Profile activation shortcut cleared.")
                       : QStringLiteral("Profile activation shortcut saved. Windows registration status is shown beside it."));
    return true;
}

bool ApplicationShortcutCoordinator::addHotkey(int key, int modifiers, const QString &actionType,
                                                const QString &targetProfileId,
                                                const QString &sequenceId, const QString &layoutId)
{
    if (isReservedPasteShortcut(key, modifiers)) {
        setStatus(QStringLiteral("Ctrl+V is reserved for screenshot paste while the Screenshots page is open."), true);
        return false;
    }
    if (!HotkeyManager::isSupportedKey(key, modifiers)) {
        setStatus(QStringLiteral("Use a supported key with Ctrl, Alt, Shift, or Windows."), true);
        return false;
    }
    if (!validAssignment(actionType, targetProfileId, sequenceId, layoutId)) {
        setStatus(QStringLiteral("Choose a valid shortcut action, profile, or sequence."), true);
        return false;
    }
    const Profile *profile = m_profiles->profileById(
        m_hotkeys->globalScope() ? QStringLiteral("global") : m_profiles->activeProfileId());
    if (!profile)
        return false;
    if (HotkeyUtils::assignmentConflict(profile->hotkeys, key, modifiers) ||
        (m_hotkeys->globalScope()
             ? HotkeyUtils::anyProfileAssignmentConflict(m_profiles->profiles(), key, modifiers)
             : HotkeyUtils::assignmentConflict(m_profiles->globalProfile().hotkeys, key, modifiers))) {
        setStatus(QStringLiteral("That shortcut is already assigned in the active profile."), true);
        return false;
    }
    if (hasBindingConflict(key, modifiers)) {
        setStatus(QStringLiteral("That shortcut conflicts with a profile activation shortcut."), true);
        return false;
    }

    HotkeyAssignment assignment;
    assignment.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    assignment.key = key;
    assignment.modifiers = modifiers;
    assignment.actionType = actionType;
    assignment.targetProfileId = targetProfileId;
    assignment.sequenceId = sequenceId;
    assignment.layoutId = layoutId;
    if (!m_profiles->addHotkey(profile->id, assignment)) {
        setStatus(QStringLiteral("Could not save the shortcut."), true);
        return false;
    }
    setStatus(QStringLiteral("Shortcut saved. Check its registration status in the list."));
    return true;
}

bool ApplicationShortcutCoordinator::updateHotkey(const QString &assignmentId, int key, int modifiers,
                                                   const QString &actionType, const QString &targetProfileId,
                                                   const QString &sequenceId, bool enabled,
                                                   const QString &layoutId)
{
    const Profile *profile = m_profiles->profileById(
        m_hotkeys->globalScope() ? QStringLiteral("global") : m_profiles->activeProfileId());
    if (!profile)
        return false;
    const HotkeyAssignment *current = nullptr;
    for (const HotkeyAssignment &assignment : profile->hotkeys) {
        if (assignment.id == assignmentId) {
            current = &assignment;
            break;
        }
    }
    if (!current)
        return false;
    if (key != 0 && !HotkeyManager::isSupportedKey(key, modifiers)) {
        setStatus(QStringLiteral("Use a supported key with Ctrl, Alt, Shift, or Windows."), true);
        return false;
    }
    if (enabled && isReservedPasteShortcut(key, modifiers)) {
        setStatus(QStringLiteral("Ctrl+V is reserved for screenshot paste while the Screenshots page is open."), true);
        return false;
    }
    if (!validAssignment(actionType, targetProfileId, sequenceId, layoutId) &&
        (enabled || !QStringList{QStringLiteral("saveScreenshot"), QStringLiteral("switchProfile"),
                                 QStringLiteral("sequence"), QStringLiteral("applyWindowLayout")}.contains(actionType))) {
        setStatus(QStringLiteral("Choose a valid shortcut action, profile, or sequence."), true);
        return false;
    }
    if (enabled && key != 0) {
        if (HotkeyUtils::assignmentConflict(profile->hotkeys, key, modifiers, assignmentId) ||
            (m_hotkeys->globalScope()
                 ? HotkeyUtils::anyProfileAssignmentConflict(m_profiles->profiles(), key, modifiers)
                 : HotkeyUtils::assignmentConflict(m_profiles->globalProfile().hotkeys, key, modifiers))) {
            setStatus(QStringLiteral("That shortcut is already assigned in the active profile."), true);
            return false;
        }
        if (hasBindingConflict(key, modifiers)) {
            setStatus(QStringLiteral("That shortcut conflicts with a profile activation shortcut."), true);
            return false;
        }
    }

    HotkeyAssignment updated = *current;
    updated.key = key;
    updated.modifiers = modifiers;
    updated.actionType = actionType;
    updated.targetProfileId = targetProfileId;
    updated.sequenceId = sequenceId;
    updated.layoutId = layoutId;
    updated.enabled = enabled;
    if (!m_profiles->updateHotkey(profile->id, updated)) {
        setStatus(QStringLiteral("Could not update the shortcut."), true);
        return false;
    }
    setStatus(QStringLiteral("Shortcut updated. Check its registration status in the list."));
    return true;
}

bool ApplicationShortcutCoordinator::setHotkeyEnabled(const QString &assignmentId, bool enabled)
{
    const Profile *profile = m_profiles->profileById(
        m_hotkeys->globalScope() ? QStringLiteral("global") : m_profiles->activeProfileId());
    if (!profile)
        return false;
    for (const HotkeyAssignment &assignment : profile->hotkeys) {
        if (assignment.id == assignmentId) {
            return updateHotkey(assignmentId, assignment.key, assignment.modifiers,
                                assignment.actionType, assignment.targetProfileId,
                                assignment.sequenceId, enabled, assignment.layoutId);
        }
    }
    return false;
}

bool ApplicationShortcutCoordinator::removeHotkey(const QString &assignmentId)
{
    const QString profileId = m_hotkeys->globalScope() ? QStringLiteral("global")
                                                       : m_profiles->activeProfileId();
    if (!m_profiles->removeHotkey(profileId, assignmentId)) {
        setStatus(QStringLiteral("Could not remove that shortcut."), true);
        return false;
    }
    setStatus(QStringLiteral("Shortcut removed."));
    return true;
}

QString ApplicationShortcutCoordinator::formatShortcut(int key, int modifiers) const
{
    return HotkeyUtils::formatShortcut(key, modifiers);
}

bool ApplicationShortcutCoordinator::hasBindingConflict(int key, int modifiers,
                                                         const QString &exceptId) const
{
    for (const auto &binding : BuiltinShortcuts::definitions) {
        if (exceptId != QLatin1StringView(binding.registrationId) &&
            binding.matches(*m_settings, key, modifiers))
            return true;
    }
    QString exceptProfileId;
    if (exceptId.startsWith(QStringLiteral("activation:")))
        exceptProfileId = exceptId.mid(QStringLiteral("activation:").size());
    return HotkeyUtils::profileActivationConflict(m_profiles->profiles(), key, modifiers, exceptProfileId) ||
           HotkeyUtils::profileActivationConflict({m_profiles->globalProfile()}, key, modifiers);
}

bool ApplicationShortcutCoordinator::validAssignment(const QString &actionType,
                                                     const QString &targetProfileId,
                                                     const QString &sequenceId,
                                                     const QString &layoutId) const
{
    if (actionType == QStringLiteral("saveScreenshot"))
        return true;
    if (actionType == QStringLiteral("switchProfile"))
        return targetProfileId != QStringLiteral("global") && m_profiles->profileById(targetProfileId) != nullptr;
    if (actionType == QStringLiteral("applyWindowLayout"))
        return m_windowArrangements->containsLayout(layoutId);
    return actionType == QStringLiteral("sequence") &&
           m_actions->sequenceOwner(sequenceId) ==
               (m_hotkeys->globalScope() ? QStringLiteral("global") : m_profiles->activeProfileId());
}
