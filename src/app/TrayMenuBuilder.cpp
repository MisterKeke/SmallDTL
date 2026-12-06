#include "TrayMenuBuilder.h"

#include <QAction>
#include <QMenu>
#include <QObject>

namespace {
void connectAction(QAction *action, QObject *receiver, const std::function<void()> &callback)
{
    QObject::connect(action, &QAction::triggered, receiver, [callback] { callback(); });
}
}

void TrayMenuBuilder::rebuild(QMenu *menu, QObject *receiver, const QString &activeProfileName,
                              const QString &activeProfileId, const QVector<Profile> &profiles,
                              bool historyPaused, bool automaticSavingEnabled,
                              bool automaticSavingPaused, const Callbacks &callbacks)
{
    if (!menu)
        return;
    menu->clear();
    connectAction(menu->addAction(QStringLiteral("Open Application")), receiver, callbacks.openApplication);
    connectAction(menu->addAction(QStringLiteral("Save Clipboard Screenshot")), receiver,
                  callbacks.saveClipboardScreenshot);
    connectAction(menu->addAction(QStringLiteral("Open Clipboard History")), receiver,
                  callbacks.openClipboardHistory);
    connectAction(menu->addAction(historyPaused ? QStringLiteral("Resume Clipboard History")
                                                : QStringLiteral("Pause Clipboard History")),
                  receiver, callbacks.toggleClipboardHistory);
    connectAction(menu->addAction(QStringLiteral("Open File Shelf")), receiver, callbacks.openFileShelf);

    QAction *automaticSaving = menu->addAction(
        !automaticSavingEnabled ? QStringLiteral("Automatic Clipboard Saving Off") :
        automaticSavingPaused ? QStringLiteral("Resume Automatic Clipboard Saving") :
                                QStringLiteral("Pause Automatic Clipboard Saving"));
    automaticSaving->setEnabled(automaticSavingEnabled);
    connectAction(automaticSaving, receiver, callbacks.toggleAutomaticClipboardSaving);

    menu->addSeparator();
    QAction *active = menu->addAction(QStringLiteral("Active Profile: %1").arg(activeProfileName));
    active->setEnabled(false);
    QMenu *switchMenu = menu->addMenu(QStringLiteral("Switch Profile"));
    for (const Profile &profile : profiles) {
        QAction *action = switchMenu->addAction(profile.name);
        action->setCheckable(true);
        action->setChecked(profile.id == activeProfileId);
        QObject::connect(action, &QAction::triggered, receiver,
                         [callback = callbacks.activateProfile, id = profile.id] { callback(id); });
    }
    menu->addSeparator();
    connectAction(menu->addAction(QStringLiteral("Settings")), receiver, callbacks.openSettings);
    connectAction(menu->addAction(QStringLiteral("Exit")), receiver, callbacks.exitApplication);
}
