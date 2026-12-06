#include "ClipboardHistoryPayloadStore.h"

#include <QByteArrayView>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>

namespace {
const QRegularExpression &managedPayloadName()
{
    static const QRegularExpression pattern(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\.png$"));
    return pattern;
}
}

bool ClipboardHistoryPayloadStore::owns(const ClipboardHistoryRecord &record,
                                         const QString &storageDirectory)
{
    if (QFileInfo(storageDirectory).isSymLink() || QFileInfo(storageDirectory).isJunction())
        return false;
    if (record.type != QStringLiteral("image") || record.id.isEmpty() || record.payloadPath.isEmpty())
        return false;
    const QFileInfo payload(record.payloadPath);
    if (!managedPayloadName().match(payload.fileName()).hasMatch() ||
        payload.fileName() != record.id + QStringLiteral(".png"))
        return false;
    const QString expectedDirectory = QDir::cleanPath(QFileInfo(storageDirectory).absoluteFilePath());
    const QString actualDirectory = QDir::cleanPath(payload.absolutePath());
    return actualDirectory.compare(expectedDirectory, Qt::CaseInsensitive) == 0 &&
           QDir::cleanPath(payload.absoluteFilePath()) == QDir(expectedDirectory).filePath(payload.fileName());
}

ClipboardHistoryRecord ClipboardHistoryPayloadStore::writeImage(const QString &id, const QImage &sourceImage,
                                                                  const QString &capturedAt,
                                                                  const QString &storageDirectory,
                                                                  QString *error)
{
    ClipboardHistoryRecord record;
    QImage image = sourceImage.convertToFormat(QImage::Format_RGBA8888);
    if (image.isNull() || qint64(image.width()) * image.height() > MaximumImagePixels ||
        image.sizeInBytes() > MaximumImageBytes) {
        if (error)
            *error = QStringLiteral("Clipboard image exceeds the 64 megapixel / 256 MiB history limit.");
        return record;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArrayLiteral("image:"));
    hash.addData(QByteArray::number(image.width()));
    hash.addData(QByteArrayLiteral("x"));
    hash.addData(QByteArray::number(image.height()));
    const qsizetype rowBytes = qsizetype(image.width()) * 4;
    for (int y = 0; y < image.height(); ++y)
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(image.constScanLine(y)), rowBytes));

    QDir().mkpath(storageDirectory);
    const QString path = QDir(storageDirectory).filePath(id + QStringLiteral(".png"));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return record;
    }
    QImageWriter writer(&file, QByteArrayLiteral("png"));
    if (!writer.write(image) || !file.commit()) {
        if (error)
            *error = writer.errorString().isEmpty() ? file.errorString() : writer.errorString();
        file.cancelWriting();
        return record;
    }
    record.id = id;
    record.type = QStringLiteral("image");
    record.capturedAt = capturedAt;
    record.fingerprint = QString::fromLatin1(hash.result().toHex());
    record.payloadPath = QFileInfo(path).absoluteFilePath();
    record.sizeBytes = QFileInfo(path).size();
    record.width = image.width();
    record.height = image.height();
    if (error)
        error->clear();
    return record;
}

QStringList ClipboardHistoryPayloadStore::deleteOwned(const QVector<ClipboardHistoryRecord> &records,
                                                       const QString &storageDirectory)
{
    QStringList failures;
    for (const ClipboardHistoryRecord &record : records)
        if (owns(record, storageDirectory) && QFileInfo::exists(record.payloadPath) &&
            !QFile::remove(record.payloadPath))
            failures.append(record.payloadPath);
    return failures;
}

QStringList ClipboardHistoryPayloadStore::retentionIds(const QVector<ClipboardHistoryRecord> &records,
                                                         int retentionDays, int maximumCount,
                                                         qint64 maximumBytes, const QDateTime &now)
{
    const QDateTime cutoff = now.addDays(-retentionDays);
    QStringList removeIds;
    QSet<QString> selected;
    qint64 bytes = 0;
    for (const ClipboardHistoryRecord &record : records) {
        const QDateTime captured = QDateTime::fromString(record.capturedAt, Qt::ISODateWithMs).toUTC();
        if (!record.pinned && captured.isValid() && captured < cutoff) {
            selected.insert(record.id);
            removeIds.append(record.id);
        } else if (record.type == QStringLiteral("image")) {
            bytes += record.sizeBytes;
        }
    }
    int count = records.size() - selected.size();
    QVector<ClipboardHistoryRecord> oldest = records;
    std::stable_sort(oldest.begin(), oldest.end(), [](const auto &a, const auto &b) {
        return a.capturedAt < b.capturedAt;
    });
    for (const ClipboardHistoryRecord &record : oldest) {
        if (record.pinned || selected.contains(record.id))
            continue;
        if (count <= maximumCount && bytes <= maximumBytes)
            break;
        selected.insert(record.id);
        removeIds.append(record.id);
        --count;
        if (record.type == QStringLiteral("image"))
            bytes -= record.sizeBytes;
    }
    return removeIds;
}

ClipboardHistoryPayloadStore::ReconciliationResult ClipboardHistoryPayloadStore::reconcile(
    const QString &directory, const QSet<QString> &keptIds, const QDateTime &cutoff)
{
    ReconciliationResult result;
    if (QFileInfo(directory).isSymLink() || QFileInfo(directory).isJunction()) {
        result.error = QStringLiteral("The history payload directory is a link; automatic cleanup was refused.");
        return result;
    }
    QDirIterator files(directory, QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (files.hasNext()) {
        files.next();
        const QFileInfo file = files.fileInfo();
        if (file.isSymLink() || !managedPayloadName().match(file.fileName()).hasMatch())
            continue;
        if (!keptIds.contains(file.completeBaseName()) && file.lastModified().toUTC() < cutoff) {
            if (QFile::remove(file.absoluteFilePath()))
                continue;
            result.failures.append(file.absoluteFilePath());
        }
        result.imageBytes += file.size();
    }
    return result;
}
