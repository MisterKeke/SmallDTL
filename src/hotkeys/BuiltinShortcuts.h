#pragma once

#include "../settings/SettingsManager.h"

#include <QString>
#include <array>

namespace BuiltinShortcuts {
enum class Id {
    ClipboardHistory,
    FileShelf,
    FileShelfQuickAdd,
    CommandPalette
};

struct Definition {
    Id identity;
    const char *registrationId;
    const char *actionType;
    const char *descriptionTemplate;
    int (SettingsManager::*readKey)() const;
    int (SettingsManager::*readModifiers)() const;
    bool (SettingsManager::*writeBinding)(int, int);

    bool matches(const SettingsManager &settings, int key, int modifiers) const
    {
        return (settings.*readKey)() == key && (settings.*readModifiers)() == modifiers;
    }
};

inline constexpr std::array<Definition, 4> definitions{{
    {Id::ClipboardHistory, "clipboard-history", "clipboardHistory", "Open clipboard history (%1)",
     &SettingsManager::clipboardHistoryShortcutKey, &SettingsManager::clipboardHistoryShortcutModifiers,
     &SettingsManager::setClipboardHistoryShortcut},
    {Id::FileShelf, "file-shelf", "fileShelf", "Open file shelf (%1)",
     &SettingsManager::fileShelfShortcutKey, &SettingsManager::fileShelfShortcutModifiers,
     &SettingsManager::setFileShelfShortcut},
    {Id::FileShelfQuickAdd, "file-shelf-quick-add", "fileShelfQuickAdd", "Quick-add to file shelf (%1)",
     &SettingsManager::fileShelfQuickAddShortcutKey, &SettingsManager::fileShelfQuickAddShortcutModifiers,
     &SettingsManager::setFileShelfQuickAddShortcut},
    {Id::CommandPalette, "command-palette", "commandPalette", "Open command palette (%1)",
     &SettingsManager::commandPaletteShortcutKey, &SettingsManager::commandPaletteShortcutModifiers,
     &SettingsManager::setCommandPaletteShortcut}
}};

inline const Definition &definition(Id id)
{
    for (const Definition &item : definitions)
        if (item.identity == id)
            return item;
    return definitions.front();
}

inline QString registrationId(Id id)
{
    return QString::fromLatin1(definition(id).registrationId);
}

inline QString actionType(Id id)
{
    return QString::fromLatin1(definition(id).actionType);
}
}
