#include "ScreenshotSaveService.h"

#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageWriter>
#include <QTemporaryFile>
#include <QtConcurrent/QtConcurrentRun>
#include <QDir>
#include <QScopeGuard>

#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

ScreenshotSaveService::ScreenshotSaveService(QObject *parent)
    : QObject(parent)
{
}

ScreenshotSaveService::~ScreenshotSaveService()
{
    finishPendingSaves();
}

bool ScreenshotSaveService::canAccept(qint64 additionalBytes) const
{
    if (additionalBytes < 0 || m_pendingPaths.size() + m_reservations.size() >= MaximumQueuedJobs)
        return false;

    qint64 queuedBytes = additionalBytes;
    for (const qint64 bytes : m_pendingBytes)
        queuedBytes += bytes;
    for (const qint64 bytes : m_reservations)
        queuedBytes += bytes;
    return queuedBytes <= MaximumQueuedBytes;
}

quint64 ScreenshotSaveService::reserveCapacity(qint64 bytes)
{
    if (!canAccept(bytes))
        return 0;

    quint64 reservationId = m_nextReservationId++;
    while (reservationId == 0 || m_reservations.contains(reservationId))
        reservationId = m_nextReservationId++;
    m_reservations.insert(reservationId, bytes);
    return reservationId;
}

void ScreenshotSaveService::releaseCapacity(quint64 reservationId)
{
    if (reservationId != 0)
        m_reservations.remove(reservationId);
}

QSet<QString> ScreenshotSaveService::pendingPaths() const
{
    return m_pendingPaths;
}

void ScreenshotSaveService::queueImageWrite(const QImage &image, const QString &path,
                                            const SaveMetadata &metadata)
{
    registerJob(path, image.sizeInBytes(), metadata,
                [image, path] { return writeImage(image, path); });
}

void ScreenshotSaveService::registerJob(const QString &path, qint64 reservedBytes,
                                        const SaveMetadata &metadata,
                                        std::function<SaveResult()> worker)
{
    Q_ASSERT(!m_pendingPaths.contains(path));
    m_pendingPaths.insert(path);
    m_pendingBytes.insert(path, reservedBytes);
    m_metadata.insert(path, metadata);

    auto *watcher = new QFutureWatcher<SaveResult>(this);
    connect(watcher, &QFutureWatcher<SaveResult>::finished, this, [this, watcher, path] {
        const SaveResult result = watcher->result();
        watcher->deleteLater();
        finishJob(path, result);
    });
    const QFuture<SaveResult> future = QtConcurrent::run([worker = std::move(worker)] { return worker(); });
    m_jobs.insert(path, future);
    watcher->setFuture(future);
}

void ScreenshotSaveService::finishJob(const QString &path, const SaveResult &result)
{
    if (!m_pendingPaths.remove(path))
        return;
    m_jobs.remove(path);
    m_pendingBytes.remove(path);
    const SaveMetadata metadata = m_metadata.take(path);
    emit saveCompleted(path, result, metadata);
}

void ScreenshotSaveService::finishPendingSaves()
{
    while (!m_jobs.isEmpty()) {
        const QString path = m_jobs.constBegin().key();
        QFuture<SaveResult> future = m_jobs.value(path);
        future.waitForFinished();
        finishJob(path, future.result());
    }
}

ScreenshotSaveService::SaveResult ScreenshotSaveService::writeImage(const QImage &image,
                                                                    const QString &path)
{
    // Stage beside the destination, then commit with a no-replace rename.
    QString staging;
    {
        QTemporaryFile file(QDir(QFileInfo(path).absolutePath())
                                .filePath(QStringLiteral(".capture-XXXXXX.tmp")));
        if (!file.open())
            return {false, file.errorString()};
        QImageWriter writer(&file, QByteArrayLiteral("png"));
        if (!writer.write(image))
            return {false, writer.errorString()};
        if (!file.flush())
            return {false, file.errorString()};
        staging = file.fileName();
        file.setAutoRemove(false);
    }
    const auto cleanup = qScopeGuard([&] { QFile::remove(staging); });
#ifdef Q_OS_WIN
    if (!MoveFileExW(reinterpret_cast<LPCWSTR>(staging.utf16()),
                     reinterpret_cast<LPCWSTR>(path.utf16()), MOVEFILE_WRITE_THROUGH)) {
        return {false, QStringLiteral("Cannot commit screenshot without replacing an existing file (Windows error %1).")
                           .arg(GetLastError())};
    }
#else
    if (!QFile::rename(staging, path))
        return {false, QStringLiteral("Could not commit screenshot without overwriting another file.")};
#endif
    return {true, {}};
}
