#pragma once

#include <QObject>
#include <QString>

class ClipboardHistoryManager;
class CommandPaletteManager;
class FileShelfManager;

class ApplicationPopupCoordinator final : public QObject
{
    Q_OBJECT

public:
    ApplicationPopupCoordinator(ClipboardHistoryManager *clipboardHistory,
                                FileShelfManager *fileShelf,
                                CommandPaletteManager *commandPalette,
                                QObject *parent = nullptr);

    bool clipboardHistoryVisible() const { return m_clipboardHistoryVisible; }
    bool fileShelfVisible() const { return m_fileShelfVisible; }
    bool fileShelfQuickAddVisible() const { return m_fileShelfQuickAddVisible; }
    bool commandPaletteVisible() const { return m_commandPaletteVisible; }

    void toggleClipboardHistory();
    void setClipboardHistoryVisible(bool visible);
    void toggleFileShelf();
    void setFileShelfVisible(bool visible);
    void startFileShelfQuickAdd();
    void setFileShelfQuickAddVisible(bool visible);
    void toggleCommandPalette();
    void setCommandPaletteVisible(bool visible);

signals:
    void clipboardHistoryVisibleChanged();
    void fileShelfVisibleChanged();
    void fileShelfQuickAddVisibleChanged();
    void commandPaletteVisibleChanged();
    void statusRequested(const QString &message, bool isError);

private:
    ClipboardHistoryManager *m_clipboardHistory = nullptr;
    FileShelfManager *m_fileShelf = nullptr;
    CommandPaletteManager *m_commandPalette = nullptr;
    bool m_clipboardHistoryVisible = false;
    bool m_fileShelfVisible = false;
    bool m_fileShelfQuickAddVisible = false;
    bool m_commandPaletteVisible = false;
};
