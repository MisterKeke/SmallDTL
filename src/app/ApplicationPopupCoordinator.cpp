#include "ApplicationPopupCoordinator.h"

#include "CommandPaletteManager.h"
#include "../clipboard/ClipboardHistoryManager.h"
#include "../fileshelf/FileShelfManager.h"

ApplicationPopupCoordinator::ApplicationPopupCoordinator(ClipboardHistoryManager *clipboardHistory,
                                                         FileShelfManager *fileShelf,
                                                         CommandPaletteManager *commandPalette,
                                                         QObject *parent)
    : QObject(parent), m_clipboardHistory(clipboardHistory), m_fileShelf(fileShelf),
      m_commandPalette(commandPalette)
{
}

void ApplicationPopupCoordinator::toggleClipboardHistory()
{
    setClipboardHistoryVisible(!m_clipboardHistoryVisible);
}

void ApplicationPopupCoordinator::setClipboardHistoryVisible(bool visible)
{
    if (m_clipboardHistoryVisible == visible)
        return;
    m_clipboardHistoryVisible = visible;
    if (visible)
        m_clipboardHistory->refresh();
    emit clipboardHistoryVisibleChanged();
}

void ApplicationPopupCoordinator::toggleFileShelf()
{
    setFileShelfVisible(!m_fileShelfVisible);
}

void ApplicationPopupCoordinator::setFileShelfVisible(bool visible)
{
    if (m_fileShelfVisible == visible)
        return;
    m_fileShelfVisible = visible;
    if (visible)
        m_fileShelf->refresh();
    emit fileShelfVisibleChanged();
}

void ApplicationPopupCoordinator::startFileShelfQuickAdd()
{
    if (!m_fileShelf->beginQuickAdd()) {
        emit statusRequested(m_fileShelf->message(), m_fileShelf->messageIsError());
        return;
    }
    setFileShelfQuickAddVisible(true);
}

void ApplicationPopupCoordinator::setFileShelfQuickAddVisible(bool visible)
{
    if (m_fileShelfQuickAddVisible == visible)
        return;
    m_fileShelfQuickAddVisible = visible;
    if (!visible)
        m_fileShelf->cancelQuickAdd();
    emit fileShelfQuickAddVisibleChanged();
}

void ApplicationPopupCoordinator::toggleCommandPalette()
{
    setCommandPaletteVisible(!m_commandPaletteVisible);
}

void ApplicationPopupCoordinator::setCommandPaletteVisible(bool visible)
{
    if (m_commandPaletteVisible == visible)
        return;
    m_commandPaletteVisible = visible;
    if (visible)
        m_commandPalette->refresh();
    else
        m_commandPalette->setMessage({}, false);
    emit commandPaletteVisibleChanged();
}
