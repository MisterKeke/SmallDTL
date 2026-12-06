#pragma once

#include "CommandPaletteManager.h"
#include "../actions/ActionSequenceRunner.h"
#include "../fileshelf/FileShelfManager.h"
#include "../profiles/ProfileManager.h"
#include "../screenshots/ScreenshotManager.h"
#include "../windows/WindowArrangementManager.h"

#include <QUrl>
#include <functional>

class CommandPaletteDispatcher final
{
public:
    struct Hooks {
        std::function<void(const QString &, bool, bool)> setStatus;
        std::function<void(bool)> setExecutionPending;
        std::function<void(bool)> setSequencePending;
        std::function<bool()> sequencePending;
        std::function<bool()> layoutRequestPending;
        std::function<void(quint64)> setLayoutRequestId;
        std::function<void(const QString &, const QString &, int, int)> openScreenshot;
    };

    CommandPaletteDispatcher(ProfileManager *profiles, ActionManager *actions,
                             WindowArrangementManager *windowArrangements,
                             ScreenshotManager *screenshots, FileShelfManager *fileShelf,
                             ActionSequenceRunner *actionRunner, CommandPaletteManager *commandPalette,
                             Hooks hooks);
    bool execute(const QString &type, const QString &id) const;

private:
    bool fail(const QString &message) const;

    ProfileManager *m_profiles = nullptr;
    ActionManager *m_actions = nullptr;
    WindowArrangementManager *m_windowArrangements = nullptr;
    ScreenshotManager *m_screenshots = nullptr;
    FileShelfManager *m_fileShelf = nullptr;
    ActionSequenceRunner *m_actionRunner = nullptr;
    CommandPaletteManager *m_commandPalette = nullptr;
    Hooks m_hooks;
};
