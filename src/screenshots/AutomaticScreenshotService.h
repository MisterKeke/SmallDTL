#pragma once

#include <QByteArray>
#include <QFuture>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QString>
#include <QSet>

#include "ScreenshotSaveService.h"

class ClipboardService;
class ApplicationDatabase;
class ProfileManager;
class SettingsManager;

class AutomaticScreenshotService final : public QObject
{
    Q_OBJECT

public:
    AutomaticScreenshotService(ClipboardService *clipboard, ScreenshotSaveService *saveService,
                                ProfileManager *profiles, SettingsManager *settings,
                                ApplicationDatabase *database,
                                QObject *parent = nullptr);
    ~AutomaticScreenshotService() override;

    bool enabled() const;
    bool paused() const { return m_paused; }
    void setPaused(bool paused);
    void setDestinationOverride(const QString &directory);
    void clearDestinationOverride();
    void finishPendingFingerprints();
    void saveCompleted(const QByteArray &fingerprint, bool collected);

signals:
    void pausedChanged();
    void messageChanged(const QString &message, bool isError);

private:
    struct AutomaticEvent {
        QImage image;
        QString destination;
        QString profileId;
        QString tagId;
        qint64 reservedBytes = 0;
        quint64 reservationId = 0;
    };

    void acceptClipboardImage(const QImage &image);
    void finishFingerprint(quint64 eventId, const QByteArray &fingerprint);
    void processFingerprint(quint64 eventId, const QByteArray &fingerprint);
    static QByteArray imageFingerprint(const QImage &image);

    ClipboardService *m_clipboard = nullptr;
    ScreenshotSaveService *m_saveService = nullptr;
    ProfileManager *m_profiles = nullptr;
    SettingsManager *m_settings = nullptr;
    ApplicationDatabase *m_database = nullptr;
    QString m_destinationOverride;
    QHash<quint64, AutomaticEvent> m_events;
    QHash<quint64, QFuture<QByteArray>> m_fingerprintJobs;
    QHash<quint64, QByteArray> m_readyFingerprints;
    QSet<QByteArray> m_savedFingerprints;
    QSet<QByteArray> m_inFlightFingerprints;
    quint64 m_nextEventId = 1;
    quint64 m_nextFingerprintToProcess = 1;
    bool m_paused = false;
};
