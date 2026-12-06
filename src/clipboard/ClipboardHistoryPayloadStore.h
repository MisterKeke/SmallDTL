#pragma once

#include "../storage/ApplicationDatabase.h"

#include <QDateTime>
#include <QImage>
#include <QSet>
#include <QStringList>
#include <QVector>

class ClipboardHistoryPayloadStore final
{
public:
    struct ReconciliationResult {
        qint64 imageBytes = 0;
        QStringList failures;
        QString error;
    };

    static constexpr qint64 MaximumImageBytes = 256LL * 1024 * 1024;
    static constexpr qint64 MaximumImagePixels = 64LL * 1024 * 1024;
    static bool owns(const ClipboardHistoryRecord &record, const QString &storageDirectory);
    static ClipboardHistoryRecord writeImage(const QString &id, const QImage &image,
                                             const QString &capturedAt,
                                             const QString &storageDirectory, QString *error);
    static QStringList deleteOwned(const QVector<ClipboardHistoryRecord> &records,
                                   const QString &storageDirectory);
    static QStringList retentionIds(const QVector<ClipboardHistoryRecord> &records,
                                    int retentionDays, int maximumCount, qint64 maximumBytes,
                                    const QDateTime &now);
    static ReconciliationResult reconcile(const QString &directory, const QSet<QString> &keptIds,
                                          const QDateTime &cutoff);
};
