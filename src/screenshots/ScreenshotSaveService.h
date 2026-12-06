#pragma once

#include <QFuture>
#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <functional>

class ScreenshotSaveService final : public QObject
{
    Q_OBJECT

public:
    static constexpr qint64 MaximumQueuedBytes = 512LL * 1024 * 1024;
    static constexpr qsizetype MaximumQueuedJobs = 2;

    struct SaveResult {
        bool success = false;
        QString error;
    };

    struct SaveMetadata {
        QString sourceScreenshotId;
        QString captureProfileId;
        QString tagId;
        QString source;
        QByteArray automaticFingerprint;
        bool inheritTags = false;
        bool automatic = false;
    };

    explicit ScreenshotSaveService(QObject *parent = nullptr);
    ~ScreenshotSaveService() override;

    bool canAccept(qint64 additionalBytes) const;
    quint64 reserveCapacity(qint64 bytes);
    void releaseCapacity(quint64 reservationId);
    QSet<QString> pendingPaths() const;

    void queueImageWrite(const QImage &image, const QString &path, const SaveMetadata &metadata);
    void registerJob(const QString &path, qint64 reservedBytes, const SaveMetadata &metadata,
                     std::function<SaveResult()> worker);
    void finishPendingSaves();

    static SaveResult writeImage(const QImage &image, const QString &path);

signals:
    void saveCompleted(const QString &path, const ScreenshotSaveService::SaveResult &result,
                       const ScreenshotSaveService::SaveMetadata &metadata);

private:
    void finishJob(const QString &path, const SaveResult &result);

    QSet<QString> m_pendingPaths;
    QHash<QString, qint64> m_pendingBytes;
    QHash<QString, QFuture<SaveResult>> m_jobs;
    QHash<QString, SaveMetadata> m_metadata;
    QHash<quint64, qint64> m_reservations;
    quint64 m_nextReservationId = 1;
};
