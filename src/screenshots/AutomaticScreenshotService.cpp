#include "AutomaticScreenshotService.h"

#include "ScreenshotNaming.h"
#include "../clipboard/ClipboardService.h"
#include "../profiles/ProfileManager.h"
#include "../storage/ApplicationDatabase.h"
#include "../settings/SettingsManager.h"

#include <QByteArrayView>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QCryptographicHash>
#include <QtConcurrent/QtConcurrentRun>

AutomaticScreenshotService::AutomaticScreenshotService(ClipboardService *clipboard,
                                                       ScreenshotSaveService *saveService,
                                                       ProfileManager *profiles,
                                                       SettingsManager *settings,
                                                       ApplicationDatabase *database,
                                                       QObject *parent)
    : QObject(parent), m_clipboard(clipboard), m_saveService(saveService),
      m_profiles(profiles), m_settings(settings), m_database(database)
{
    if (m_clipboard)
        connect(m_clipboard, &ClipboardService::externalImageAvailable,
                this, &AutomaticScreenshotService::acceptClipboardImage);
}

AutomaticScreenshotService::~AutomaticScreenshotService()
{
    finishPendingFingerprints();
}

bool AutomaticScreenshotService::enabled() const
{
    return m_settings && m_settings->automaticClipboardSavingEnabled();
}

void AutomaticScreenshotService::setPaused(bool paused)
{
    if (m_paused == paused)
        return;
    m_paused = paused;
    emit pausedChanged();
}

void AutomaticScreenshotService::setDestinationOverride(const QString &directory)
{
    m_destinationOverride = directory;
}

void AutomaticScreenshotService::clearDestinationOverride()
{
    m_destinationOverride.clear();
}

void AutomaticScreenshotService::acceptClipboardImage(const QImage &image)
{
    if (!m_saveService || !m_profiles || !m_settings)
        return;
    if (!enabled() || m_paused)
        return;

    constexpr qint64 maximumBytes = 256LL * 1024 * 1024;
    const qint64 imageBytes = image.sizeInBytes();
    const qint64 hashWorkingBytes = imageBytes + qint64(image.width()) * 4;
    if (image.isNull() || image.width() <= 0 || image.height() <= 0 || imageBytes <= 0 ||
        imageBytes > maximumBytes || qint64(image.width()) * image.height() > 64LL * 1024 * 1024) {
        emit messageChanged(QStringLiteral("Automatic clipboard save skipped: image exceeds the 64 megapixel / 256 MiB limit."), true);
        return;
    }

    const quint64 reservationId = m_saveService->reserveCapacity(hashWorkingBytes);
    if (!reservationId) {
        emit messageChanged(QStringLiteral("Automatic clipboard save queue is full. The image was not saved; try copying it again after a save finishes."), true);
        return;
    }

    AutomaticEvent event;
    event.image = image;
    const QString profileDestination = m_profiles->activeScreenshotDirectory();
    event.destination = !m_destinationOverride.isEmpty()
                            ? m_destinationOverride
                            : (profileDestination.isEmpty() ? m_settings->generalScreenshotDirectory()
                                                            : profileDestination);
    event.profileId = m_profiles->activeProfileId();
    event.tagId = m_settings->automaticClipboardSaveTagId();
    event.reservedBytes = hashWorkingBytes;
    event.reservationId = reservationId;

    if (!m_database || !m_database->isReady()) {
        m_saveService->releaseCapacity(reservationId);
        const QString error = !m_database || m_database->lastError().isEmpty()
                                  ? QStringLiteral("screenshot database is unavailable")
                                  : m_database->lastError();
        emit messageChanged(QStringLiteral("Automatic clipboard save is unavailable: %1").arg(error), true);
        return;
    }
    if (!QDir(event.destination).exists() || !QFileInfo(event.destination).isDir()) {
        m_saveService->releaseCapacity(reservationId);
        emit messageChanged(QStringLiteral("Automatic clipboard save destination is unavailable: %1. No other folder was used.")
                                .arg(event.destination), true);
        return;
    }
    const quint64 eventId = m_nextEventId++;
    m_events.insert(eventId, event);
    auto *watcher = new QFutureWatcher<QByteArray>(this);
    connect(watcher, &QFutureWatcher<QByteArray>::finished, this, [this, watcher, eventId] {
        const QByteArray fingerprint = watcher->result();
        watcher->deleteLater();
        finishFingerprint(eventId, fingerprint);
    });
    const QFuture<QByteArray> future = QtConcurrent::run([image] { return imageFingerprint(image); });
    m_fingerprintJobs.insert(eventId, future);
    watcher->setFuture(future);
}

void AutomaticScreenshotService::finishFingerprint(quint64 eventId, const QByteArray &fingerprint)
{
    if (!m_events.contains(eventId))
        return;
    m_readyFingerprints.insert(eventId, fingerprint);
    while (m_readyFingerprints.contains(m_nextFingerprintToProcess)) {
        const QByteArray nextFingerprint = m_readyFingerprints.take(m_nextFingerprintToProcess);
        processFingerprint(m_nextFingerprintToProcess, nextFingerprint);
        ++m_nextFingerprintToProcess;
    }
}

void AutomaticScreenshotService::processFingerprint(quint64 eventId, const QByteArray &fingerprint)
{
    const auto eventIt = m_events.find(eventId);
    if (eventIt == m_events.end())
        return;
    AutomaticEvent event = eventIt.value();
    m_events.erase(eventIt);
    m_fingerprintJobs.remove(eventId);
    m_saveService->releaseCapacity(event.reservationId);

    if (fingerprint.isEmpty()) {
        emit messageChanged(QStringLiteral("Automatic clipboard save could not fingerprint the image."), true);
        return;
    }
    if (m_savedFingerprints.contains(fingerprint) || m_inFlightFingerprints.contains(fingerprint))
        return;

    if (!m_saveService->canAccept(event.image.sizeInBytes())) {
        emit messageChanged(QStringLiteral("Automatic clipboard save queue is full. The image was not saved; try copying it again after a save finishes."), true);
        return;
    }
    if (!QDir(event.destination).exists() || !QFileInfo(event.destination).isDir()) {
        emit messageChanged(QStringLiteral("Automatic clipboard save destination is unavailable: %1. No other folder was used.")
                                .arg(event.destination), true);
        return;
    }

    const QString path = ScreenshotNaming::uniqueFilePath(
        event.destination, QDateTime::currentDateTime(), m_saveService->pendingPaths(),
        m_settings->filenamePattern());
    ScreenshotSaveService::SaveMetadata metadata;
    metadata.source = QStringLiteral("clipboard-auto");
    metadata.captureProfileId = event.profileId;
    metadata.tagId = event.tagId;
    metadata.automatic = true;
    metadata.automaticFingerprint = fingerprint;
    m_inFlightFingerprints.insert(fingerprint);
    m_saveService->queueImageWrite(event.image, path, metadata);
}

void AutomaticScreenshotService::finishPendingFingerprints()
{
    while (!m_fingerprintJobs.isEmpty()) {
        const quint64 eventId = m_nextFingerprintToProcess;
        QFuture<QByteArray> future = m_fingerprintJobs.value(eventId);
        if (future.isStarted())
            future.waitForFinished();
        finishFingerprint(eventId, future.result());
    }
}

void AutomaticScreenshotService::saveCompleted(const QByteArray &fingerprint, bool collected)
{
    if (fingerprint.isEmpty())
        return;
    m_inFlightFingerprints.remove(fingerprint);
    if (!collected)
        return;
    if (m_savedFingerprints.size() >= 4096)
        m_savedFingerprints.clear();
    m_savedFingerprints.insert(fingerprint);
}

QByteArray AutomaticScreenshotService::imageFingerprint(const QImage &image)
{
    if (image.isNull())
        return {};
    // Hash canonical RGBA bytes row by row to bound temporary memory.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray header;
    header.reserve(8);
    for (int i = 0; i < 4; ++i) {
        header.append(char((quint32(image.width()) >> (i * 8)) & 0xff));
        header.append(char((quint32(image.height()) >> (i * 8)) & 0xff));
    }
    hash.addData(header);
    QByteArray row(qsizetype(image.width()) * 4, Qt::Uninitialized);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor color = image.pixelColor(x, y);
            const qsizetype offset = qsizetype(x) * 4;
            row[offset] = char(color.red());
            row[offset + 1] = char(color.green());
            row[offset + 2] = char(color.blue());
            row[offset + 3] = char(color.alpha());
        }
        hash.addData(QByteArrayView(row.constData(), row.size()));
    }
    return hash.result();
}
