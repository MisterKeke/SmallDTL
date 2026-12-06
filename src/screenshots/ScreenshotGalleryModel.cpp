#include "ScreenshotGalleryModel.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>

#include <algorithm>

ScreenshotGalleryModel::ScreenshotGalleryModel(QObject *parent)
    : QAbstractListModel(parent), m_recent(this)
{
    m_recent.setSourceModel(this);
}

int ScreenshotGalleryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_items.size();
}

QVariant ScreenshotGalleryModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const Item &item = m_items.at(index.row());
    switch (role) {
    case FileNameRole: return item.fileName;
    case PathRole: return item.path;
    case ImageUrlRole: return QUrl::fromLocalFile(item.path);
    case ModifiedRole: return item.modified.toString(QStringLiteral("yyyy-MM-dd  HH:mm"));
    case WidthRole: return item.dimensions.width();
    case HeightRole: return item.dimensions.height();
    case SizeBytesRole: return item.sizeBytes;
    case MissingRole: return item.missing;
    case ThumbnailUrlRole:
        return QUrl(QStringLiteral("image://thumbnail/")
                    + QString::fromLatin1(item.path.toUtf8().toBase64(
                        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals))
                    + QLatin1Char('/') + QString::number(item.modified.toMSecsSinceEpoch())
                    + QLatin1Char('-') + QString::number(item.sizeBytes));
    case IdRole: return item.id;
    case TagsRole: return item.tags;
    case SourceRole: return item.source;
    case SourceScreenshotIdRole: return item.sourceScreenshotId;
    default: return {};
    }
}

QHash<int, QByteArray> ScreenshotGalleryModel::roleNames() const
{
    return {{FileNameRole, "fileName"}, {PathRole, "path"}, {ImageUrlRole, "imageUrl"},
            {ModifiedRole, "modified"}, {WidthRole, "pixelWidth"}, {HeightRole, "pixelHeight"},
            {SizeBytesRole, "sizeBytes"}, {MissingRole, "missing"}, {ThumbnailUrlRole, "thumbnailUrl"},
            {IdRole, "screenshotId"}, {TagsRole, "tags"}, {SourceRole, "source"},
            {SourceScreenshotIdRole, "sourceScreenshotId"}};
}

void ScreenshotGalleryModel::setDirectory(const QString &directory)
{
    if (m_directory == directory)
        return;
    m_directory = directory;
    refresh();
}

void ScreenshotGalleryModel::setManagedPaths(const QStringList &paths)
{
    QVector<ScreenshotRecord> records;
    records.reserve(paths.size());
    for (const QString &path : paths) {
        ScreenshotRecord record;
        record.id = path;
        record.path = path;
        records.append(record);
    }
    setRecords(records);
}

void ScreenshotGalleryModel::setRecords(const QVector<ScreenshotRecord> &records)
{
    m_records = records;
    refresh();
}

void ScreenshotGalleryModel::refresh()
{
    ++m_generation;
    if (m_loading)
        return;
    const quint64 generation = m_generation;
    m_loading = true;
    emit loadingChanged();
    const QString directory = QDir(m_directory).absolutePath();
    const QVector<ScreenshotRecord> records = m_records;
    auto *watcher = new QFutureWatcher<QVector<Item>>(this);
    connect(watcher, &QFutureWatcher<QVector<Item>>::finished, this, [this, watcher, generation] {
        const auto items = watcher->result();
        watcher->deleteLater();
        if (generation != m_generation) {
            m_loading = false;
            refresh();
            return;
        }
        beginResetModel();
        m_items = items;
        endResetModel();
        m_loading = false;
        emit loadingChanged();
        emit countChanged();
    });
    watcher->setFuture(QtConcurrent::run([directory, records] {
        QVector<Item> fresh;
        for (const ScreenshotRecord &record : records) {
            const QString &path = record.path;
            const QFileInfo file(path);
            if (file.absolutePath().compare(directory, Qt::CaseInsensitive) != 0)
                continue;
            if (!file.exists() || !file.isFile()) {
                Item item;
                item.id = record.id;
                item.path = file.absoluteFilePath();
                item.fileName = file.fileName();
                item.modified = QDateTime::fromString(record.timestamp, Qt::ISODateWithMs);
                item.sizeBytes = record.sizeBytes;
                item.dimensions = QSize(record.width, record.height);
                item.missing = true;
                item.tags = record.tags;
                item.source = record.source;
                item.sourceScreenshotId = record.sourceScreenshotId;
                fresh.append(item);
                continue;
            }
            QImageReader reader(file.absoluteFilePath());
            Item item;
            item.id = record.id;
            item.path = file.absoluteFilePath();
            item.fileName = file.fileName();
            item.modified = file.lastModified();
            item.sizeBytes = file.size();
            item.dimensions = reader.size();
            item.tags = record.tags;
            item.source = record.source;
            item.sourceScreenshotId = record.sourceScreenshotId;
            fresh.append(item);
        }
        std::stable_sort(fresh.begin(), fresh.end(), [](const Item &a, const Item &b) {
            return a.modified > b.modified;
        });
        return fresh;
    }));
}

QString ScreenshotGalleryModel::pathAt(int row) const
{
    if (row < 0 || row >= m_items.size())
        return {};
    return m_items.at(row).path;
}

QString ScreenshotGalleryModel::idAt(int row) const
{
    if (row < 0 || row >= m_items.size())
        return {};
    return m_items.at(row).id;
}
