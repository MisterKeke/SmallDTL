#include "ApplicationController.h"
#include "CommandPaletteDispatcher.h"
#include "TrayMenuBuilder.h"
#include "../hotkeys/BuiltinShortcuts.h"

#include "../hotkeys/HotkeyUtils.h"
#include "../storage/ThumbnailCache.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUuid>
#include <QWindow>
#include <QCursor>
#include <QScreen>
#include <QDesktopServices>
#include <QUrl>
#include <QQuickWindow>
#include <QScopedValueRollback>
#include <utility>

namespace {
// Keep cursor styling separate from pointer delivery so controls receive hover exits.
class WindowCursorGuard final : public QObject
{
public:
    explicit WindowCursorGuard(QQuickWindow *window) : QObject(window), m_window(window)
    {
        window->installEventFilter(this);
    }

    void setHidden(bool hidden)
    {
        if (m_hidden == hidden)
            return;
        m_hidden = hidden;
        if (hidden)
            m_restoreCursor = m_window->cursor();
        const QScopedValueRollback<bool> updating(m_updating, true);
        m_window->setCursor(hidden ? QCursor(Qt::BlankCursor) : m_restoreCursor);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::CursorChange && m_hidden && !m_updating
            && m_window->cursor().shape() != Qt::BlankCursor) {
            m_restoreCursor = m_window->cursor();
            const QScopedValueRollback<bool> updating(m_updating, true);
            m_window->setCursor(Qt::BlankCursor);
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QQuickWindow *const m_window;
    QCursor m_restoreCursor;
    bool m_hidden = false;
    bool m_updating = false;
};

bool isReservedPasteShortcut(int key, int modifiers)
{
    return key == Qt::Key_V && modifiers == int(Qt::ControlModifier);
}
}

void ApplicationController::setWindowCursorHidden(QObject *object, bool hidden)
{
    auto *window = qobject_cast<QQuickWindow *>(object);
    if (!window)
        return;
    for (QObject *child : window->children()) {
        if (auto *guard = dynamic_cast<WindowCursorGuard *>(child)) {
            guard->setHidden(hidden);
            return;
        }
    }
    if (hidden)
        (new WindowCursorGuard(window))->setHidden(true);
}

ApplicationController::ApplicationController(QObject *parent)
    : QObject(parent), m_settings(this), m_profiles(&m_settings, this),
      m_screenshots(&m_profiles, &m_settings, this),
      m_qrCode(&m_screenshots, this),
      m_clipboardHistory(m_screenshots.database(), m_screenshots.clipboardService(), &m_settings, &m_screenshots, this), m_fileShelf(m_screenshots.database(), m_screenshots.clipboardService(), this), m_actions(&m_profiles, this),
      m_windowArrangements(&m_profiles,this),
      m_actionRunner(&m_actions, &m_profiles, &m_screenshots, &m_qrCode, &m_windowArrangements, this),
      m_hotkeys(&m_profiles, &m_settings, this),
      m_commandPalette(&m_profiles, &m_actions, &m_windowArrangements,
                       m_screenshots.database(), &m_settings, this)
{
    createTrayIcon();
    connect(&m_settings,&SettingsManager::errorOccurred,this,[this](const QString &message){setStatus(message,true,true);});
    connect(&m_hotkeys,&HotkeyManager::registrationFailed,this,[this](const QString &message){setStatus(message,true,true);});
    connect(&m_hotkeys, &HotkeyManager::fileShelfTriggered, this, &ApplicationController::toggleFileShelfPopup);
    connect(&m_hotkeys, &HotkeyManager::fileShelfQuickAddTriggered, this, &ApplicationController::startFileShelfQuickAdd);
    connect(&m_hotkeys, &HotkeyManager::commandPaletteTriggered, this, &ApplicationController::toggleCommandPalettePopup);
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,this,[this]{m_actionRunner.cancel();m_hotkeys.setRecording(true);m_fileShelf.finishTransfer();m_clipboardHistory.shutdown();m_screenshots.finishPendingSaves();});
    const QStringList startup=m_settings.startupMessages()+m_profiles.startupMessages()+m_actions.startupMessages();
    if(!startup.isEmpty())QTimer::singleShot(0,this,[this,startup]{setStatus(startup.join(QLatin1Char('\n')),true,true);});
    connect(&m_screenshots, &ScreenshotManager::messageChanged,
            this, &ApplicationController::onScreenshotMessage);
    connect(&m_screenshots, &ScreenshotManager::automaticClipboardSavingChanged,
            this, &ApplicationController::rebuildTrayMenu);
    connect(&m_clipboardHistory, &ClipboardHistoryManager::messageChanged, this,
            [this](const QString &message, bool isError) { setStatus(message, isError, true); });
    connect(&m_clipboardHistory, &ClipboardHistoryManager::pausedChanged,
            this, &ApplicationController::rebuildTrayMenu);
    connect(&m_hotkeys, &HotkeyManager::clipboardHistoryTriggered,
            this, &ApplicationController::toggleClipboardHistoryPopup);
    connect(&m_profiles, &ProfileManager::errorOccurred, this, [this](const QString &message) {
        setStatus(message, true, true);
    });
    connect(&m_windowArrangements,&WindowArrangementManager::errorOccurred,this,[this](const QString &message){
        if (m_commandPaletteLayoutRequestId || m_commandPaletteSequencePending)
            showCommandPaletteExecutionError(message);
        else {
            setStatus(message,true,true);
            if (m_commandPalettePopupVisible)
                m_commandPalette.setMessage(message,true);
        }
    });
    connect(&m_windowArrangements, &WindowArrangementManager::layoutApplyFinished, this,
            [this](quint64 requestId, bool success, const QString &message) {
        if (requestId != m_commandPaletteLayoutRequestId)
            return;
        m_commandPaletteLayoutRequestId = 0;
        if (!m_commandPaletteSequencePending)
            setCommandPaletteExecutionPending(false);
        if (!success)
            showCommandPaletteExecutionError(message);
    });
    connect(&m_fileShelf, &QAbstractItemModel::modelReset, &m_commandPalette, &CommandPaletteManager::refresh);
    connect(&m_fileShelf, &QAbstractItemModel::dataChanged, &m_commandPalette, &CommandPaletteManager::refresh);
    connect(&m_fileShelf, &QAbstractItemModel::rowsInserted, &m_commandPalette, &CommandPaletteManager::refresh);
    connect(&m_fileShelf, &QAbstractItemModel::rowsRemoved, &m_commandPalette, &CommandPaletteManager::refresh);
    connect(&m_fileShelf, &FileShelfManager::collectionsChanged, &m_commandPalette, &CommandPaletteManager::refresh);
    connect(m_screenshots.gallery(), &ScreenshotGalleryModel::countChanged,
            &m_commandPalette, &CommandPaletteManager::refresh);
    connect(&m_screenshots, &ScreenshotManager::tagsChanged,
            &m_commandPalette, &CommandPaletteManager::refresh);
    connect(&m_screenshots, &ScreenshotManager::tagAssignmentsChanged,
            &m_commandPalette, &CommandPaletteManager::refresh);
    connect(&m_profiles, &ProfileManager::profilesChanged, this, &ApplicationController::rebuildTrayMenu);
    connect(&m_profiles, &ProfileManager::activeProfileChanged, this, [this] {
        const int failures=m_hotkeys.failureCount();
        if(failures>0)setStatus(QStringLiteral("Switched to %1. %2 shortcut(s) could not be registered; see Hotkeys.").arg(m_profiles.activeProfileName()).arg(failures),true);
        else setStatus(QStringLiteral("Switched to %1.").arg(m_profiles.activeProfileName()), false, true);
        emit generalScreenshotDirectoryChanged();
        rebuildTrayMenu();
    });
    connect(&m_settings, &SettingsManager::generalScreenshotDirectoryChanged,
            this, &ApplicationController::generalScreenshotDirectoryChanged);
    connect(&m_settings, &SettingsManager::closeToTrayChanged, this, &ApplicationController::closeToTrayChanged);
    connect(&m_settings, &SettingsManager::startMinimizedChanged, this, &ApplicationController::startMinimizedChanged);
    connect(&m_hotkeys, &HotkeyManager::profileActivationRequested, this, [this](const QString &profileId) {
        m_profiles.setActiveProfile(profileId);
    });
    connect(&m_hotkeys, &HotkeyManager::actionTriggered, this,
            [this](const QString &actionType, const QString &targetProfileId,
                   const QString &sequenceId,const QString &layoutId) {
        if (actionType == QStringLiteral("saveScreenshot")) {
            saveClipboardScreenshot();
        } else if (actionType == QStringLiteral("switchProfile")) {
            if (!m_profiles.setActiveProfile(targetProfileId))
                setStatus(QStringLiteral("The hotkey target profile is unavailable."), true, true);
        } else if (actionType == QStringLiteral("sequence")) {
            runActionSequence(sequenceId);
        } else if(actionType==QStringLiteral("applyWindowLayout")){
            if(!m_windowArrangements.applyLayout(layoutId))
                setStatus(m_windowArrangements.status(),true,true);
        }
    });
    connect(&m_hotkeys, &HotkeyManager::hotkeyTriggered, this, [this](const QString &description) {
        setStatus(QStringLiteral("Shortcut activated: %1").arg(description));
    });
    connect(&m_actions, &ActionManager::errorOccurred, this, [this](const QString &message) {
        setStatus(message, true, true);
    });
    connect(&m_actionRunner, &ActionSequenceRunner::failed, this, [this](const QString &message) {
        if (m_commandPaletteSequencePending) {
            m_commandPaletteSequencePending = false;
            if (!m_commandPaletteLayoutRequestId)
                setCommandPaletteExecutionPending(false);
            showCommandPaletteExecutionError(message);
        } else {
            setStatus(message, true, true);
            if (m_commandPalettePopupVisible)
                m_commandPalette.setMessage(message, true);
        }
    });
    connect(&m_actionRunner, &ActionSequenceRunner::completed, this, [this](const QString &name) {
        Q_UNUSED(name);
        setStatus(m_actionRunner.status());
        if (m_commandPaletteSequencePending) {
            m_commandPaletteSequencePending = false;
            if (!m_commandPaletteLayoutRequestId)
                setCommandPaletteExecutionPending(false);
        }
    });
    connect(&m_actionRunner, &ActionSequenceRunner::runningChanged,
            this, &ApplicationController::actionSequenceRunningChanged);
    connect(&m_actionRunner, &ActionSequenceRunner::statusChanged,
            this, &ApplicationController::actionSequenceStatusChanged);
    rebuildTrayMenu();
}

ApplicationController::~ApplicationController()
{
    m_actionRunner.cancel();
    m_screenshots.finishPendingSaves();
    if (m_tray) {
        m_tray->hide();
        m_tray->setContextMenu(nullptr);
    }
    delete m_trayMenu;
    m_trayMenu = nullptr;
}

SettingsManager *ApplicationController::settings() { return &m_settings; }
ProfileManager *ApplicationController::profiles() { return &m_profiles; }
ScreenshotManager *ApplicationController::screenshots() { return &m_screenshots; }
ClipboardHistoryManager *ApplicationController::clipboardHistory() { return &m_clipboardHistory; }
FileShelfManager *ApplicationController::fileShelf() { return &m_fileShelf; }
QrCodeManager *ApplicationController::qrCode() { return &m_qrCode; }
HotkeyManager *ApplicationController::hotkeys() { return &m_hotkeys; }
ActionManager *ApplicationController::actions() { return &m_actions; }
ActionSequenceRunner *ApplicationController::actionRunner() { return &m_actionRunner; }
WindowArrangementManager *ApplicationController::windowArrangements(){return &m_windowArrangements;}
CommandPaletteManager *ApplicationController::commandPalette(){return &m_commandPalette;}

QString ApplicationController::currentPage() const { return m_currentPage; }
QString ApplicationController::statusMessage() const { return m_statusMessage; }
bool ApplicationController::statusIsError() const { return m_statusIsError; }
bool ApplicationController::trayAvailable() const { return m_tray && m_tray->isVisible(); }
bool ApplicationController::closeToTray() const { return m_settings.closeToTray(); }
bool ApplicationController::startMinimized() const { return m_settings.startMinimized(); }
QString ApplicationController::generalScreenshotDirectory() const { return m_settings.generalScreenshotDirectory(); }
bool ApplicationController::actionSequenceRunning() const { return m_actionRunner.running(); }
QString ApplicationController::actionSequenceStatus() const { return m_actionRunner.status(); }

void ApplicationController::initializeWindow(QWindow *window)
{
    m_window = window;
    m_initialWindowPositioned = false;
    if (m_window) {
        m_hotkeys.setOwnerWindow(m_window);
        connect(m_window,&QWindow::windowStateChanged,this,[this](Qt::WindowState state){
            if(state==Qt::WindowMinimized && m_settings.minimizeToTray() && trayAvailable())hideToTray();
        });
    }
}

void ApplicationController::showAtStartup()
{
    if (!m_window)
        return;
    if (m_settings.startMinimized() && trayAvailable()) {
        m_window->hide();
        return;
    }
    showWindow();
}

void ApplicationController::setCurrentPage(const QString &page)
{
    if (m_currentPage == page)
        return;
    m_currentPage = page;
    if(page==QStringLiteral("Window Arrangements"))m_windowArrangements.refreshWindows();
    emit currentPageChanged();
}

void ApplicationController::showPage(const QString &page)
{
    setCurrentPage(page);
    showWindow();
}

void ApplicationController::hideToTray()
{
    if (m_window && trayAvailable())
        m_window->hide();
}

void ApplicationController::showWindow()
{
    if (!m_window)
        return;
    const bool firstShow = !m_initialWindowPositioned;
    QRect initialAvailableGeometry;
    if (firstShow) {
        QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        if (screen) {
            initialAvailableGeometry = screen->availableGeometry();
            m_window->setScreen(screen);
            // Native creation uses the position to choose a monitor. Move into
            // the target screen first, including monitors with a different DPI.
            m_window->setPosition(initialAvailableGeometry.center()
                                  - QPoint(m_window->width() / 2, m_window->height() / 2));
        }
        // Create the native window so its title bar and borders are included.
        m_window->create();
        if (initialAvailableGeometry.isValid()) {
            QRect frame = m_window->frameGeometry();
            frame.moveCenter(initialAvailableGeometry.center());
            m_window->setFramePosition(frame.topLeft());
        }
    }
    m_window->showNormal();
    if (firstShow && initialAvailableGeometry.isValid()) {
        // Some platforms finalize their frame margins only when shown.
        QRect frame = m_window->frameGeometry();
        frame.moveCenter(initialAvailableGeometry.center());
        m_window->setFramePosition(frame.topLeft());
        m_initialWindowPositioned = true;
    }
    m_window->raise();
    m_window->requestActivate();
}

void ApplicationController::exitApplication()
{
    if (m_tray)
        m_tray->hide();
    QCoreApplication::quit();
}

void ApplicationController::saveClipboardScreenshot()
{
    m_screenshots.saveClipboardImage();
}

void ApplicationController::toggleClipboardHistoryPopup()
{
    setClipboardHistoryPopupVisible(!m_clipboardHistoryPopupVisible);
}

void ApplicationController::setClipboardHistoryPopupVisible(bool visible)
{
    if (m_clipboardHistoryPopupVisible == visible)
        return;
    m_clipboardHistoryPopupVisible = visible;
    if (visible)
        m_clipboardHistory.refresh();
    emit clipboardHistoryPopupVisibleChanged();
}

bool ApplicationController::setClipboardHistoryShortcut(int key, int modifiers)
{
    return setBuiltinShortcut(BuiltinShortcuts::Id::ClipboardHistory, key, modifiers);
}

bool ApplicationController::setBuiltinShortcut(BuiltinShortcuts::Id id, int key, int modifiers)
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
        // These two editors have more specific messages for some built-in conflicts.
        if (id == Id::ClipboardHistory || id == Id::FileShelf) {
            for (const NamedConflict &conflict : namedConflicts) {
                if (conflict.peer == id || !BuiltinShortcuts::definition(conflict.peer).matches(m_settings, key, modifiers))
                    continue;
                setStatus(QString::fromLatin1(conflict.message), true);
                return false;
            }
        }
        if (hasBindingConflict(key, modifiers, BuiltinShortcuts::registrationId(id)) ||
            HotkeyUtils::assignmentConflict(m_profiles.globalProfile().hotkeys, key, modifiers) ||
            HotkeyUtils::anyProfileAssignmentConflict(m_profiles.profiles(), key, modifiers)) {
            setStatus(QStringLiteral("That shortcut is already assigned. Choose a different combination."), true);
            return false;
        }
    }
    const auto &binding = BuiltinShortcuts::definition(id);
    return (m_settings.*binding.writeBinding)(key, modifiers);
}

void ApplicationController::toggleFileShelfPopup()
{
    setFileShelfPopupVisible(!m_fileShelfPopupVisible);
}

void ApplicationController::setFileShelfPopupVisible(bool visible)
{
    if (m_fileShelfPopupVisible == visible)
        return;
    m_fileShelfPopupVisible = visible;
    if (visible)
        m_fileShelf.refresh();
    emit fileShelfPopupVisibleChanged();
}

void ApplicationController::startFileShelfQuickAdd()
{
    if (!m_fileShelf.beginQuickAdd()) {
        setStatus(m_fileShelf.message(), m_fileShelf.messageIsError(), true);
        return;
    }
    setFileShelfQuickAddPopupVisible(true);
}

void ApplicationController::setFileShelfQuickAddPopupVisible(bool visible)
{
    if (m_fileShelfQuickAddPopupVisible == visible)
        return;
    m_fileShelfQuickAddPopupVisible = visible;
    if (!visible)
        m_fileShelf.cancelQuickAdd();
    emit fileShelfQuickAddPopupVisibleChanged();
}

void ApplicationController::toggleCommandPalettePopup()
{
    setCommandPalettePopupVisible(!m_commandPalettePopupVisible);
}

void ApplicationController::setCommandPalettePopupVisible(bool visible)
{
    if (m_commandPalettePopupVisible == visible)
        return;
    m_commandPalettePopupVisible = visible;
    if (visible)
        m_commandPalette.refresh();
    else
        m_commandPalette.setMessage({}, false);
    emit commandPalettePopupVisibleChanged();
}

bool ApplicationController::setCommandPaletteShortcut(int key, int modifiers)
{
    return setBuiltinShortcut(BuiltinShortcuts::Id::CommandPalette, key, modifiers);
}

bool ApplicationController::executeCommandPaletteResult(const QString &type, const QString &id)
{
    CommandPaletteDispatcher::Hooks hooks;
    hooks.setStatus = [this](const QString &message, bool isError, bool notifyTray) {
        setStatus(message, isError, notifyTray);
    };
    hooks.setExecutionPending = [this](bool pending) { setCommandPaletteExecutionPending(pending); };
    hooks.setSequencePending = [this](bool pending) { m_commandPaletteSequencePending = pending; };
    hooks.sequencePending = [this] { return m_commandPaletteSequencePending; };
    hooks.layoutRequestPending = [this] { return m_commandPaletteLayoutRequestId != 0; };
    hooks.setLayoutRequestId = [this](quint64 requestId) { m_commandPaletteLayoutRequestId = requestId; };
    hooks.openScreenshot = [this](const QString &path, const QString &screenshotId, int width, int height) {
        setCurrentPage(QStringLiteral("Screenshots"));
        showWindow();
        emit commandPaletteScreenshotRequested(path, QUrl::fromLocalFile(path), screenshotId, width, height);
    };
    CommandPaletteDispatcher dispatcher(&m_profiles, &m_actions, &m_windowArrangements, &m_screenshots,
                                        &m_fileShelf, &m_actionRunner, &m_commandPalette, std::move(hooks));
    return dispatcher.execute(type, id);
}
bool ApplicationController::setFileShelfShortcut(int key, int modifiers)
{
    return setBuiltinShortcut(BuiltinShortcuts::Id::FileShelf, key, modifiers);
}

bool ApplicationController::setFileShelfQuickAddShortcut(int key, int modifiers)
{
    return setBuiltinShortcut(BuiltinShortcuts::Id::FileShelfQuickAdd, key, modifiers);
}

void ApplicationController::chooseScreenshotDestination()
{
    const QString selected = QFileDialog::getExistingDirectory(
        nullptr, QStringLiteral("Choose screenshot destination"), m_screenshots.destination(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!selected.isEmpty())
        m_screenshots.setDestinationOverride(selected);
}

void ApplicationController::useProfileScreenshotDestination()
{
    m_screenshots.clearDestinationOverride();
}

void ApplicationController::chooseGeneralScreenshotDirectory()
{
    const QString selected = QFileDialog::getExistingDirectory(
        nullptr, QStringLiteral("Choose general screenshot directory"), m_settings.generalScreenshotDirectory(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!selected.isEmpty())
        setGeneralScreenshotDirectory(selected);
}

void ApplicationController::chooseProfileScreenshotDirectory(const QString &profileId)
{
    const QString current = m_screenshots.profileDestination(profileId);
    const QString selected = QFileDialog::getExistingDirectory(
        nullptr, QStringLiteral("Choose profile screenshot directory"), current,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!selected.isEmpty())
        m_profiles.setScreenshotDirectory(profileId, selected);
}

QString ApplicationController::chooseActionPath(const QString &actionType, const QString &currentPath)
{
    if (actionType == QStringLiteral("decodeQrImage")) {
        return QFileDialog::getOpenFileName(nullptr, QStringLiteral("Choose image to decode"), currentPath,
            QStringLiteral("Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tif *.tiff);;All files (*)"));
    }
    if (actionType == QStringLiteral("openFolder")) {
        return QFileDialog::getExistingDirectory(nullptr, QStringLiteral("Choose folder"), currentPath,
                                                  QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    }
    const QString filter = actionType == QStringLiteral("launchApplication")
        ? QStringLiteral("Applications (*.exe *.com);;All files (*)")
        : QStringLiteral("All files (*)");
    return QFileDialog::getOpenFileName(nullptr,
        actionType == QStringLiteral("launchApplication") ? QStringLiteral("Choose application")
                                                           : QStringLiteral("Choose file"),
        currentPath, filter);
}

void ApplicationController::openScreenshotDestination()
{
    const QString destination = m_screenshots.destination();
    if (!QDir(destination).exists()) {
        setStatus(QStringLiteral("Screenshot destination is unavailable: %1").arg(destination), true, true);
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(destination));
}

bool ApplicationController::setProfileActivationShortcut(const QString &profileId, int key, int modifiers)
{
    if (key != 0 && isReservedPasteShortcut(key, modifiers)) {
        setStatus(QStringLiteral("Ctrl+V is reserved for screenshot paste while the Screenshots page is open."), true);
        return false;
    }
    if (key != 0 && !HotkeyManager::isSupportedKey(key, modifiers)) {
        setStatus(QStringLiteral("Use a supported key with Ctrl, Alt, Shift, or Windows."), true);
        return false;
    }
    if (key != 0 && (hasBindingConflict(key, modifiers, QStringLiteral("activation:") + profileId)
                     || HotkeyUtils::anyProfileAssignmentConflict(m_profiles.profiles(), key, modifiers)
                     || HotkeyUtils::assignmentConflict(m_profiles.globalProfile().hotkeys,key,modifiers))) {
        setStatus(QStringLiteral("That shortcut is already assigned in a global or profile scope."), true);
        return false;
    }
    if (!m_profiles.setActivationShortcut(profileId, key, modifiers)) {
        setStatus(QStringLiteral("Could not save that profile activation shortcut."), true);
        return false;
    }
    setStatus(key == 0 ? QStringLiteral("Profile activation shortcut cleared.")
                       : QStringLiteral("Profile activation shortcut saved. Windows registration status is shown beside it."));
    return true;
}

bool ApplicationController::addHotkey(int key, int modifiers, const QString &actionType,
                                      const QString &targetProfileId, const QString &sequenceId,
                                      const QString &layoutId)
{
    if (isReservedPasteShortcut(key, modifiers)) {
        setStatus(QStringLiteral("Ctrl+V is reserved for screenshot paste while the Screenshots page is open."), true);
        return false;
    }
    if (!HotkeyManager::isSupportedKey(key, modifiers)) {
        setStatus(QStringLiteral("Use a supported key with Ctrl, Alt, Shift, or Windows."), true);
        return false;
    }
    if (!validAssignment(actionType, targetProfileId, sequenceId,layoutId)) {
        setStatus(QStringLiteral("Choose a valid shortcut action, profile, or sequence."), true);
        return false;
    }
    const Profile *profile = m_profiles.profileById(m_hotkeys.globalScope()?QStringLiteral("global"):m_profiles.activeProfileId());
    if (!profile)
        return false;
    if (HotkeyUtils::assignmentConflict(profile->hotkeys, key, modifiers) ||
        (m_hotkeys.globalScope()?HotkeyUtils::anyProfileAssignmentConflict(m_profiles.profiles(),key,modifiers):HotkeyUtils::assignmentConflict(m_profiles.globalProfile().hotkeys,key,modifiers))) {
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
    if (!m_profiles.addHotkey(profile->id, assignment)) {
        setStatus(QStringLiteral("Could not save the shortcut."), true);
        return false;
    }
    setStatus(QStringLiteral("Shortcut saved. Check its registration status in the list."));
    return true;
}

bool ApplicationController::updateHotkey(const QString &assignmentId, int key, int modifiers,
                                         const QString &actionType, const QString &targetProfileId,
                                         const QString &sequenceId, bool enabled,const QString &layoutId)
{
    const Profile *profile = m_profiles.profileById(m_hotkeys.globalScope()?QStringLiteral("global"):m_profiles.activeProfileId());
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
    if (!validAssignment(actionType, targetProfileId, sequenceId,layoutId) &&
        (enabled || !QStringList{QStringLiteral("saveScreenshot"),QStringLiteral("switchProfile"),QStringLiteral("sequence"),QStringLiteral("applyWindowLayout")}.contains(actionType))) {
        setStatus(QStringLiteral("Choose a valid shortcut action, profile, or sequence."), true);
        return false;
    }
    if (enabled && key != 0) {
        if (HotkeyUtils::assignmentConflict(profile->hotkeys, key, modifiers, assignmentId) ||
            (m_hotkeys.globalScope()?HotkeyUtils::anyProfileAssignmentConflict(m_profiles.profiles(),key,modifiers):HotkeyUtils::assignmentConflict(m_profiles.globalProfile().hotkeys,key,modifiers))) {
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
    if (!m_profiles.updateHotkey(profile->id, updated)) {
        setStatus(QStringLiteral("Could not update the shortcut."), true);
        return false;
    }
    setStatus(QStringLiteral("Shortcut updated. Check its registration status in the list."));
    return true;
}

bool ApplicationController::setHotkeyEnabled(const QString &assignmentId, bool enabled)
{
    const Profile *profile = m_profiles.profileById(m_hotkeys.globalScope()?QStringLiteral("global"):m_profiles.activeProfileId());
    if (!profile)
        return false;
    for (const HotkeyAssignment &assignment : profile->hotkeys) {
        if (assignment.id == assignmentId)
            return updateHotkey(assignmentId, assignment.key, assignment.modifiers,
                                assignment.actionType, assignment.targetProfileId,
                                assignment.sequenceId, enabled,assignment.layoutId);
    }
    return false;
}

bool ApplicationController::removeHotkey(const QString &assignmentId)
{
    const QString profileId = m_hotkeys.globalScope()?QStringLiteral("global"):m_profiles.activeProfileId();
    if (!m_profiles.removeHotkey(profileId, assignmentId)) {
        setStatus(QStringLiteral("Could not remove that shortcut."), true);
        return false;
    }
    setStatus(QStringLiteral("Shortcut removed."));
    return true;
}

QString ApplicationController::formatShortcut(int key, int modifiers) const
{
    return HotkeyUtils::formatShortcut(key, modifiers);
}

void ApplicationController::setCloseToTray(bool enabled) { m_settings.setCloseToTray(enabled); }
void ApplicationController::setStartMinimized(bool enabled) { m_settings.setStartMinimized(enabled); }
void ApplicationController::setHotkeyRecording(bool recording) { m_hotkeys.setRecording(recording); }

void ApplicationController::setGeneralScreenshotDirectory(const QString &directory)
{
    if (!QDir(directory).exists()) {
        setStatus(QStringLiteral("Choose an existing screenshot directory."), true);
        return;
    }
    if (!m_settings.setGeneralScreenshotDirectory(directory)) return;
    setStatus(QStringLiteral("General screenshot directory updated."));
}

void ApplicationController::dismissMessage()
{
    if (m_statusMessage.isEmpty())
        return;
    m_statusMessage.clear();
    m_statusIsError = false;
    emit statusMessageChanged();
}

bool ApplicationController::runActionSequence(const QString &sequenceId)
{
    return m_actionRunner.start(sequenceId);
}

void ApplicationController::cancelActionSequence()
{
    m_commandPaletteSequencePending = false;
    if (!m_commandPaletteLayoutRequestId)
        setCommandPaletteExecutionPending(false);
    m_actionRunner.cancel();
}

void ApplicationController::rebuildTrayMenu()
{
    TrayMenuBuilder::Callbacks callbacks;
    callbacks.openApplication = [this] { showWindow(); };
    callbacks.saveClipboardScreenshot = [this] { saveClipboardScreenshot(); };
    callbacks.openClipboardHistory = [this] { showPage(QStringLiteral("Clipboard History")); };
    callbacks.toggleClipboardHistory = [this] { m_clipboardHistory.setPaused(!m_clipboardHistory.paused()); };
    callbacks.openFileShelf = [this] { showPage(QStringLiteral("File Shelf")); };
    callbacks.toggleAutomaticClipboardSaving = [this] {
        m_screenshots.setAutomaticClipboardSavingPaused(!m_screenshots.automaticClipboardSavingPaused());
    };
    callbacks.activateProfile = [this](const QString &id) { m_profiles.setActiveProfile(id); };
    callbacks.openSettings = [this] { showPage(QStringLiteral("Settings")); };
    callbacks.exitApplication = [this] { exitApplication(); };
    TrayMenuBuilder::rebuild(m_trayMenu, this, m_profiles.activeProfileName(), m_profiles.activeProfileId(),
                             m_profiles.profiles(), m_clipboardHistory.paused(),
                             m_screenshots.automaticClipboardSavingEnabled(),
                             m_screenshots.automaticClipboardSavingPaused(), callbacks);
}

void ApplicationController::onScreenshotMessage(const QString &message, bool isError)
{
    setStatus(message, isError, true);
}

void ApplicationController::setStatus(const QString &message, bool isError, bool notifyTray)
{
    m_statusMessage = message;
    m_statusIsError = isError;
    emit statusMessageChanged();
    if (notifyTray && trayAvailable() && (isError || m_settings.notificationsEnabled())) {
        m_tray->showMessage(QStringLiteral("SmallDTL"), message,
                            isError ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information, 3500);
    }
}

void ApplicationController::showCommandPaletteExecutionError(const QString &message)
{
    const QString detail = message.isEmpty() ? QStringLiteral("The command could not be completed.") : message;
    setStatus(detail, true, true);
    if (!m_commandPalettePopupVisible)
        setCommandPalettePopupVisible(true);
    QTimer::singleShot(0, this, [this, detail] {
        m_commandPalette.setMessage(detail, true);
    });
}

void ApplicationController::setCommandPaletteExecutionPending(bool pending)
{
    if (m_commandPaletteExecutionPending == pending)
        return;
    m_commandPaletteExecutionPending = pending;
    emit commandPaletteExecutionPendingChanged();
}

bool ApplicationController::hasBindingConflict(int key, int modifiers, const QString &exceptId) const
{
    for (const auto &binding : BuiltinShortcuts::definitions) {
        if (exceptId != QLatin1StringView(binding.registrationId) && binding.matches(m_settings, key, modifiers))
            return true;
    }
    QString exceptProfileId;
    if (exceptId.startsWith(QStringLiteral("activation:")))
        exceptProfileId = exceptId.mid(QStringLiteral("activation:").size());
    return HotkeyUtils::profileActivationConflict(m_profiles.profiles(), key, modifiers, exceptProfileId) ||
           HotkeyUtils::profileActivationConflict({m_profiles.globalProfile()}, key, modifiers);
}

bool ApplicationController::validAssignment(const QString &actionType, const QString &targetProfileId,
                                            const QString &sequenceId,const QString &layoutId) const
{
    if (actionType == QStringLiteral("saveScreenshot"))
        return true;
    if (actionType == QStringLiteral("switchProfile"))
        return targetProfileId!=QStringLiteral("global") && m_profiles.profileById(targetProfileId) != nullptr;
    if(actionType==QStringLiteral("applyWindowLayout"))return m_windowArrangements.containsLayout(layoutId);
    return actionType == QStringLiteral("sequence") && m_actions.sequenceOwner(sequenceId)==(m_hotkeys.globalScope()?QStringLiteral("global"):m_profiles.activeProfileId());
}

void ApplicationController::createTrayIcon()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    m_tray = new QSystemTrayIcon(QGuiApplication::windowIcon(), this);
    m_tray->setToolTip(QStringLiteral("SmallDTL"));
    m_trayMenu = new QMenu;
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            showWindow();
    });
    m_tray->show();
}

void ApplicationController::setHotkeyScope(bool global) {m_actions.setGlobalScope(global);m_hotkeys.setGlobalScope(global);}
void ApplicationController::importProfile() {
    const QString path=QFileDialog::getOpenFileName(nullptr,QStringLiteral("Import profile"),QString(),QStringLiteral("Profile JSON (*.json)"));
    if(path.isEmpty())return;
    const QString id=m_profiles.importProfile(path);
    if(!id.isEmpty())setStatus(QStringLiteral("Profile imported. Shortcuts and unavailable profile-switch steps are disabled; review them before running."));
}
void ApplicationController::exportProfile(const QString &id) {
    const QString path=QFileDialog::getSaveFileName(nullptr,QStringLiteral("Export profile"),QStringLiteral("profile.json"),QStringLiteral("Profile JSON (*.json)"));
    if(!path.isEmpty() && m_profiles.exportProfile(id,path))setStatus(QStringLiteral("Profile exported with its action sequences."));
}
