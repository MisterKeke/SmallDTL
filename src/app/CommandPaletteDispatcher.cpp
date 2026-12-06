#include "CommandPaletteDispatcher.h"

#include "../actions/ActionManager.h"

#include <QFileInfo>
#include <utility>

CommandPaletteDispatcher::CommandPaletteDispatcher(ProfileManager *profiles, ActionManager *actions,
                                                   WindowArrangementManager *windowArrangements,
                                                   ScreenshotManager *screenshots, FileShelfManager *fileShelf,
                                                   ActionSequenceRunner *actionRunner,
                                                   CommandPaletteManager *commandPalette, Hooks hooks)
    : m_profiles(profiles), m_actions(actions), m_windowArrangements(windowArrangements),
      m_screenshots(screenshots), m_fileShelf(fileShelf), m_actionRunner(actionRunner),
      m_commandPalette(commandPalette), m_hooks(std::move(hooks))
{}

bool CommandPaletteDispatcher::fail(const QString &message) const
{
    const QString detail = message.isEmpty() ? QStringLiteral("This command is no longer available.") : message;
    if (m_hooks.setStatus)
        m_hooks.setStatus(detail, true, true);
    if (m_commandPalette)
        m_commandPalette->setMessage(detail, true);
    return false;
}

bool CommandPaletteDispatcher::execute(const QString &type, const QString &id) const
{
    if (type == QStringLiteral("profile")) {
        const Profile *profile = m_profiles->profileById(id);
        if (!profile)
            return fail(QStringLiteral("That profile is no longer available."));
        if (profile->id == m_profiles->activeProfileId())
            return fail(QStringLiteral("That profile is already active."));
        if (!m_profiles->setActiveProfile(id))
            return fail(QStringLiteral("Could not activate that profile."));
        m_commandPalette->remember(type, id);
        m_hooks.setStatus(QStringLiteral("Activated profile: %1").arg(m_profiles->activeProfileName()), false, false);
        return true;
    }
    if (type == QStringLiteral("sequence")) {
        const ActionSequence *sequence = m_actions->sequenceById(id);
        if (!sequence)
            return fail(QStringLiteral("That action sequence is no longer available."));
        const QString owner = m_actions->sequenceOwner(id);
        if (owner != QStringLiteral("global") && owner != m_profiles->activeProfileId())
            return fail(QStringLiteral("That sequence belongs to an inactive profile."));
        QString validationError;
        if (!sequence->enabled || m_actions->validateSequence(id, &validationError).isEmpty())
            return fail(validationError.isEmpty() ? QStringLiteral("That action sequence is disabled.") : validationError);
        m_hooks.setSequencePending(true);
        m_hooks.setExecutionPending(true);
        if (!m_actionRunner->start(id)) {
            if (m_hooks.sequencePending()) {
                m_hooks.setSequencePending(false);
                if (!m_hooks.layoutRequestPending())
                    m_hooks.setExecutionPending(false);
            }
            return fail(m_actionRunner->status());
        }
        m_commandPalette->remember(type, id);
        return true;
    }
    if (type == QStringLiteral("layout")) {
        const QVariantMap info = m_windowArrangements->layoutInfo(id);
        if (info.isEmpty())
            return fail(QStringLiteral("That window layout is no longer available."));
        const QString owner = info.value(QStringLiteral("profileId")).toString();
        if (owner != QStringLiteral("global") && owner != m_profiles->activeProfileId())
            return fail(QStringLiteral("That layout belongs to an inactive profile."));
        const quint64 requestId = m_windowArrangements->requestApplyLayout(id);
        if (requestId == 0)
            return fail(m_windowArrangements->status());
        m_hooks.setLayoutRequestId(requestId);
        m_hooks.setExecutionPending(true);
        m_commandPalette->remember(type, id);
        m_hooks.setStatus(QStringLiteral("Applying window layout: %1").arg(info.value(QStringLiteral("name")).toString()), false, false);
        return true;
    }
    if (type == QStringLiteral("screenshot")) {
        const ScreenshotRecord record = m_screenshots->database()->screenshotById(id);
        const QFileInfo file(record.path);
        if (record.id.isEmpty() || !file.exists() || !file.isFile())
            return fail(QStringLiteral("That screenshot file is missing or no longer available."));
        m_hooks.openScreenshot(file.absoluteFilePath(), record.id, record.width, record.height);
        m_commandPalette->remember(type, id);
        return true;
    }
    if (type == QStringLiteral("shelf")) {
        const FileShelfRecord *record = nullptr;
        const QVector<FileShelfRecord> entries = m_screenshots->database()->fileShelfEntries();
        for (const FileShelfRecord &entry : entries)
            if (entry.id == id) { record = &entry; break; }
        if (!record)
            return fail(QStringLiteral("That File Shelf reference is no longer available."));
        const QFileInfo path(record->path);
        if (!path.exists() || (record->itemType == QStringLiteral("folder") ? !path.isDir() : !path.isFile()))
            return fail(QStringLiteral("That File Shelf reference is missing."));
        if (!m_fileShelf->openEntry(id))
            return fail(m_fileShelf->message());
        m_commandPalette->remember(type, id);
        return true;
    }
    return fail(QStringLiteral("That command type is not supported."));
}
