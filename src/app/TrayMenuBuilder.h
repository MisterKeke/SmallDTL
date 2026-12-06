#pragma once

#include "../profiles/ProfileManager.h"

#include <QVector>
#include <functional>

class QMenu;
class QObject;

class TrayMenuBuilder final
{
public:
    struct Callbacks {
        std::function<void()> openApplication;
        std::function<void()> saveClipboardScreenshot;
        std::function<void()> openClipboardHistory;
        std::function<void()> toggleClipboardHistory;
        std::function<void()> openFileShelf;
        std::function<void()> toggleAutomaticClipboardSaving;
        std::function<void(const QString &)> activateProfile;
        std::function<void()> openSettings;
        std::function<void()> exitApplication;
    };

    static void rebuild(QMenu *menu, QObject *receiver, const QString &activeProfileName,
                        const QString &activeProfileId, const QVector<Profile> &profiles,
                        bool historyPaused, bool automaticSavingEnabled, bool automaticSavingPaused,
                        const Callbacks &callbacks);
};
