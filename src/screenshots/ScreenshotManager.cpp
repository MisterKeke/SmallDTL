#include "ScreenshotManager.h"
#include "ScreenshotEditorImage.h"
#include "ScreenshotNaming.h"
#include "../app/AppDataPaths.h"

#include <QClipboard>
#include <QMimeData>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QDesktopServices>
#include <QUrl>
#include <QDebug>
#include <QTimer>
#include <QtMath>
#include <cmath>

ScreenshotManager::ScreenshotManager(ProfileManager *profiles, SettingsManager *settings, QObject *parent)
    : QObject(parent), m_profiles(profiles), m_settings(settings),
      m_clipboard(QGuiApplication::clipboard()), m_clipboardService(m_clipboard, this),
      m_database({}, nullptr), m_saveService(this),
      m_automaticScreenshotService(&m_clipboardService, &m_saveService, profiles, settings,
                                   &m_database, this),
      m_collectionService(&m_database), m_gallery(this)
{
    const QString legacyIndex = QDir(AppDataPaths::root()).filePath(QStringLiteral("screenshot-index.json"));
    m_databaseReady = m_database.initialize(legacyIndex);
    if (!m_databaseReady) {
        m_lastSaveError = m_database.lastError();
        qWarning().noquote() << m_lastSaveError;
        QTimer::singleShot(0, this, [this] {
            emit messageChanged(QStringLiteral("Screenshot database unavailable: %1").arg(m_database.lastError()), true);
        });
    }
    connect(&m_clipboardService, &ClipboardService::hasImageChanged, this, [this] {
        emit clipboardHasImageChanged();
    });
    connect(&m_automaticScreenshotService, &AutomaticScreenshotService::messageChanged,
            this, &ScreenshotManager::messageChanged);
    connect(&m_automaticScreenshotService, &AutomaticScreenshotService::pausedChanged,
            this, [this] { emit automaticClipboardSavingChanged(); });
    connect(&m_saveService, &ScreenshotSaveService::saveCompleted, this,
            [this](const QString &path, const SaveResult &result, const SaveMetadata &metadata) {
        completeSave(path, result, metadata);
    });
    connect(m_settings, &SettingsManager::preferencesChanged, this, [this] {
        emit automaticClipboardSavingChanged();
    });
    connect(m_profiles, &ProfileManager::activeProfileChanged, this, [this] {
        m_gallery.setDirectory(resolvedDestination());refreshGallery();
        emit destinationChanged();
    });
    connect(m_profiles, &ProfileManager::profileDataChanged, this, [this](const QString &id) {
        if (id == m_profiles->activeProfileId() && m_destinationOverride.isEmpty()) {
            m_gallery.setDirectory(resolvedDestination());refreshGallery();
            emit destinationChanged();
        }
    });
    connect(m_settings, &SettingsManager::generalScreenshotDirectoryChanged, this, [this] {
        if (m_destinationOverride.isEmpty() && m_profiles->activeScreenshotDirectory().isEmpty()) {
            m_gallery.setDirectory(resolvedDestination());refreshGallery();
            emit destinationChanged();
        }
    });
    m_gallery.setDirectory(resolvedDestination());
    refreshGallery();
}

ScreenshotManager::~ScreenshotManager()
{
    finishPendingSaves();
}

QString ScreenshotManager::destination() const { return resolvedDestination(); }
bool ScreenshotManager::destinationOverridden() const { return !m_destinationOverride.isEmpty(); }
bool ScreenshotManager::clipboardHasImage() const { return m_clipboardService.hasImage(); }
bool ScreenshotManager::automaticClipboardSavingEnabled() const { return m_automaticScreenshotService.enabled(); }

void ScreenshotManager::setAutomaticClipboardSavingPaused(bool paused)
{
    m_automaticScreenshotService.setPaused(paused);
}
ScreenshotGalleryModel *ScreenshotManager::gallery() { return &m_gallery; }

QVariantList ScreenshotManager::tags() const
{
    QVariantList result;
    for (const ScreenshotTag &tag : m_database.tags())
        result.append(QVariantMap{{QStringLiteral("tagId"), tag.id}, {QStringLiteral("name"), tag.name}});
    return result;
}

QString ScreenshotManager::profileDestination(const QString &profileId) const
{
    return m_profiles->profileInfo(profileId).value(QStringLiteral("screenshotDirectory")).toString();
}

QString ScreenshotManager::generalDestination() const { return m_settings->generalScreenshotDirectory(); }

void ScreenshotManager::setDestinationOverride(const QString &directory)
{
    const QString normalized = QDir::cleanPath(QDir::fromNativeSeparators(directory.trimmed()));
    if (normalized.isEmpty() || normalized == m_destinationOverride)
        return;
    m_destinationOverride = normalized;
    m_automaticScreenshotService.setDestinationOverride(normalized);
    m_settings->addKnownScreenshotDirectory(normalized);
    m_gallery.setDirectory(resolvedDestination());
    refreshGallery();
    emit destinationChanged();
}

void ScreenshotManager::selectDestination(const QString &directory) {
    if(!QDir::isAbsolutePath(directory) || !QDir(directory).exists()) {emit messageChanged(QStringLiteral("That screenshot destination is unavailable."),true);return;}
    setDestinationOverride(directory);
}

void ScreenshotManager::clearDestinationOverride()
{
    if (m_destinationOverride.isEmpty())
        return;
    m_destinationOverride.clear();
    m_automaticScreenshotService.clearDestinationOverride();
    m_gallery.setDirectory(resolvedDestination());
    refreshGallery();
    emit destinationChanged();
}

QString ScreenshotManager::saveClipboardImage()
{
    m_lastSaveError.clear();
    if (!m_clipboard || !m_clipboard->mimeData() || !m_clipboard->mimeData()->hasImage()) {
        const QString message = QStringLiteral("The clipboard does not contain an image.");
        m_lastSaveError=message;
        emit messageChanged(message, true);
        return {};
    }
    const QImage image = qvariant_cast<QImage>(m_clipboard->mimeData()->imageData());
    if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
        const QString message = QStringLiteral("The clipboard image is empty or invalid.");
        m_lastSaveError=message;
        emit messageChanged(message, true);
        return {};
    }

    constexpr qint64 maximumBytes=256LL*1024*1024;
    if (image.sizeInBytes() > maximumBytes || qint64(image.width()) * image.height() > 64 * 1024 * 1024 ||
        !m_saveService.canAccept(image.sizeInBytes())) {
        m_lastSaveError=QStringLiteral("Image exceeds the 64 megapixel / 256 MiB limit, or two saves are already pending. Try again after saving finishes.");
        emit messageChanged(m_lastSaveError,true);return {};
    }
    const QString directoryPath = resolvedDestination();
    const QDir directory(directoryPath);
    if (!directory.exists() || !QFileInfo(directoryPath).isDir()) {
        const QString message = QStringLiteral("Screenshot destination is unavailable: %1").arg(directoryPath);
        m_lastSaveError=message;
        emit messageChanged(message, true);
        return {};
    }

    const QString path = nextFilePath(directoryPath);
    SaveMetadata metadata;
    metadata.source = QStringLiteral("clipboard");
    m_saveService.queueImageWrite(image, path, metadata);
    return path;
}

bool ScreenshotManager::saveHistoryImage(const QString &payloadPath, const QString &tagId)
{
    m_lastSaveError.clear();
    if (!m_databaseReady) {
        m_lastSaveError = m_database.lastError().isEmpty() ? QStringLiteral("Screenshot database is unavailable.") : m_database.lastError();
        emit messageChanged(m_lastSaveError, true);
        return false;
    }
    const QFileInfo payload(payloadPath);
    if (!payload.exists() || !payload.isFile()) {
        m_lastSaveError = QStringLiteral("The clipboard history image payload is missing.");
        emit messageChanged(m_lastSaveError, true);
        return false;
    }
    QImageReader reader(payload.absoluteFilePath());
    const QSize dimensions = reader.size();
    constexpr qint64 maximumBytes = 256LL * 1024 * 1024;
    if (!dimensions.isValid() || qint64(dimensions.width()) * dimensions.height() > 64LL * 1024 * 1024 ||
        qint64(dimensions.width()) * dimensions.height() * 4 > maximumBytes) {
        m_lastSaveError = QStringLiteral("Image exceeds the 64 megapixel / 256 MiB limit.");
        emit messageChanged(m_lastSaveError, true);
        return false;
    }
    if (!tagId.isEmpty()) {
        bool found = false;
        for (const ScreenshotTag &tag : m_database.tags())
            found = found || tag.id == tagId;
        if (!found) {
            m_lastSaveError = QStringLiteral("The selected screenshot tag is unavailable.");
            emit messageChanged(m_lastSaveError, true);
            return false;
        }
    }
    const QString directoryPath = resolvedDestination();
    if (!QFileInfo(directoryPath).isDir()) {
        m_lastSaveError = QStringLiteral("Screenshot destination is unavailable: %1").arg(directoryPath);
        emit messageChanged(m_lastSaveError, true);
        return false;
    }
    const qint64 reservedBytes = qint64(dimensions.width()) * dimensions.height() * 4;
    if (!m_saveService.canAccept(reservedBytes)) {
        m_lastSaveError = QStringLiteral("Two screenshot saves are already pending. Try again when a save finishes.");
        emit messageChanged(m_lastSaveError, true);
        return false;
    }
    const QString targetPath = nextFilePath(directoryPath);
    SaveMetadata metadata;
    metadata.source = QStringLiteral("clipboard-history");
    metadata.tagId = tagId;
    const QString sourcePath = payload.absoluteFilePath();
    m_saveService.registerJob(targetPath, reservedBytes, metadata, [sourcePath, targetPath] {
        QImageReader sourceReader(sourcePath);
        const QImage image = sourceReader.read();
        if (image.isNull())
            return SaveResult{false, sourceReader.errorString()};
        if (qint64(image.width()) * image.height() > 64LL * 1024 * 1024 || image.sizeInBytes() > 256LL * 1024 * 1024)
            return SaveResult{false, QStringLiteral("Image exceeds the 64 megapixel / 256 MiB limit.")};
        return ScreenshotSaveService::writeImage(image, targetPath);
    });
    return true;
}

QString ScreenshotManager::saveGeneratedImage(const QImage &image, const QString &tagId)
{
    m_lastSaveError.clear();
    auto fail = [this](const QString &message) {
        m_lastSaveError = message;
        emit messageChanged(message, true);
        return QString();
    };
    if (!m_databaseReady)
        return fail(m_database.lastError().isEmpty() ? QStringLiteral("Screenshot database is unavailable.")
                                                     : m_database.lastError());
    if (image.isNull() || image.width() <= 0 || image.height() <= 0 ||
        qint64(image.width()) * image.height() > 64LL * 1024 * 1024 ||
        image.sizeInBytes() <= 0 || image.sizeInBytes() > 256LL * 1024 * 1024)
        return fail(QStringLiteral("Image exceeds the 64 megapixel / 256 MiB limit."));
    if (!tagId.isEmpty()) {
        bool found = false;
        for (const ScreenshotTag &tag : m_database.tags())
            found = found || tag.id == tagId;
        if (!found)
            return fail(QStringLiteral("The selected screenshot tag is unavailable."));
    }
    if (!m_saveService.canAccept(image.sizeInBytes()))
        return fail(QStringLiteral("Two screenshot saves are already pending. Try again when a save finishes."));
    const QString directoryPath = resolvedDestination();
    if (!QFileInfo(directoryPath).isDir())
        return fail(QStringLiteral("Screenshot destination is unavailable: %1").arg(directoryPath));

    const QString path = nextFilePath(directoryPath);
    if (path.isEmpty())
        return fail(m_lastSaveError.isEmpty() ? QStringLiteral("Could not allocate a screenshot path.") : m_lastSaveError);
    SaveMetadata metadata;
    metadata.tagId = tagId;
    metadata.source = QStringLiteral("qr-generated");
    m_saveService.queueImageWrite(image, path, metadata);
    return path;
}

void ScreenshotManager::completeSave(const QString &path, const SaveResult &result,
                                    const SaveMetadata &metadata)
{
    const bool isEdited = !metadata.sourceScreenshotId.isEmpty();
    if (!result.success) {
        if (metadata.automatic)
            m_automaticScreenshotService.saveCompleted(metadata.automaticFingerprint, false);
        const QString message = QStringLiteral("Could not save screenshot: %1").arg(result.error);
        emit messageChanged(message, true);
        emit saveFinished(path, false, message);
        return;
    }
    if (!addToCollection(path, metadata.sourceScreenshotId, metadata.inheritTags,
                         metadata.captureProfileId, metadata.tagId, metadata.source)) {
        if (isEdited || metadata.source == QStringLiteral("clipboard-history") ||
            metadata.source == QStringLiteral("qr-generated"))
            QFile::remove(path);
        if (metadata.automatic)
            m_automaticScreenshotService.saveCompleted(metadata.automaticFingerprint, false);
        const QString message = QStringLiteral("Screenshot was saved, but could not be added to the gallery: %1")
                                    .arg(m_lastSaveError);
        emit messageChanged(message, true);
        emit saveFinished(path, false, message);
        return;
    }
    if (metadata.automatic)
        m_automaticScreenshotService.saveCompleted(metadata.automaticFingerprint, true);
    const QString message = QStringLiteral("%1 saved to %2")
                                .arg(isEdited ? QStringLiteral("Edited copy") : QStringLiteral("Screenshot"),
                                     QFileInfo(path).fileName());
    emit messageChanged(message, false);
    emit saveFinished(path, true, message);
}

void ScreenshotManager::finishPendingSaves()
{
    m_automaticScreenshotService.finishPendingFingerprints();
    m_saveService.finishPendingSaves();
}

bool ScreenshotManager::openImage(const QString &path) const
{
    const QFileInfo file(path);
    if (!file.exists() || !file.isFile()) {
        emit const_cast<ScreenshotManager *>(this)->messageChanged(
            QStringLiteral("That screenshot is no longer available."), true);
        return false;
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(file.absoluteFilePath()));
}

bool ScreenshotManager::openContainingFolder(const QString &path) const
{
    const QFileInfo file(path);
    if (!file.exists()) {
        emit const_cast<ScreenshotManager *>(this)->messageChanged(
            QStringLiteral("That screenshot is no longer available."), true);
        return false;
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(file.absolutePath()));
}

bool ScreenshotManager::copyImageToClipboard(const QString &path)
{
    QImageReader reader(path);
    const QSize dimensions=reader.size();
    QImage image;
    if(dimensions.isValid() && qint64(dimensions.width())*dimensions.height()<=64*1024*1024)image=reader.read();
    if (image.isNull()) {
        emit const_cast<ScreenshotManager *>(this)->messageChanged(
            QStringLiteral("Could not read that screenshot."), true);
        return false;
    }
    m_clipboardService.writeImage(image);
    emit const_cast<ScreenshotManager *>(this)->messageChanged(
        QStringLiteral("Screenshot copied to the clipboard."), false);
    return true;
}

void ScreenshotManager::copyPath(const QString &path) const
{
    QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(path));
    emit const_cast<ScreenshotManager *>(this)->messageChanged(
        QStringLiteral("Screenshot path copied."), false);
}

QString ScreenshotManager::renameScreenshot(const QString &path, const QString &newName)
{
    QString error;
    bool changed = false;
    const QString renamedPath = m_collectionService.renameScreenshot(path, newName, &error, &changed);
    if (!error.isEmpty()) {
        emit messageChanged(error, true);
    } else if (changed) {
        refreshGallery();
        emit messageChanged(QStringLiteral("Screenshot renamed."), false);
    }
    return renamedPath;
}

bool ScreenshotManager::removeFromCollection(const QString &path)
{
    QString error;
    if (!m_collectionService.removeFromCollection(path, &error)) {
        if (!error.isEmpty())
            emit messageChanged(error, true);
        return false;
    }
    refreshGallery();
    emit messageChanged(QStringLiteral("Removed from the gallery. The screenshot file was kept."), false);
    return true;
}

bool ScreenshotManager::deleteScreenshotFile(const QString &path)
{
    QString error;
    if (!m_collectionService.deleteScreenshotFile(path, &error)) {
        emit messageChanged(error, true);
        return false;
    }
    refreshGallery();
    emit messageChanged(QStringLiteral("Screenshot file deleted."), false);
    return true;
}

QString ScreenshotManager::createTag(const QString &name)
{
    QString error;
    const QString id = m_collectionService.createTag(name, &error);
    if (id.isEmpty()) {
        emit messageChanged(error, true);
        return {};
    }
    emit tagsChanged();
    refreshGallery();
    return id;
}

bool ScreenshotManager::renameTag(const QString &tagId, const QString &name)
{
    QString error;
    if (!m_collectionService.renameTag(tagId, name, &error)) {
        emit messageChanged(error, true);
        return false;
    }
    emit tagsChanged();
    refreshGallery();
    return true;
}

bool ScreenshotManager::deleteTag(const QString &tagId)
{
    QString error;
    if (!m_collectionService.deleteTag(tagId, &error)) {
        emit messageChanged(error, true);
        return false;
    }
    if (m_galleryTagFilter == tagId) {
        m_galleryTagFilter.clear();
        emit galleryTagFilterChanged();
    }
    if (m_settings->automaticClipboardSaveTagId() == tagId)
        m_settings->setAutomaticClipboardSaveTagId({});
    emit tagsChanged();
    refreshGallery();
    return true;
}

int ScreenshotManager::tagAssignmentState(const QString &tagId, const QStringList &screenshotIds) const
{
    return m_collectionService.tagAssignmentState(tagId, screenshotIds);
}

bool ScreenshotManager::setTagForScreenshots(const QStringList &screenshotIds, const QString &tagId, bool assigned)
{
    QString error;
    if (!m_collectionService.setTagForScreenshots(screenshotIds, tagId, assigned, &error)) {
        emit messageChanged(error, true);
        return false;
    }
    emit tagAssignmentsChanged();
    refreshGallery();
    return true;
}

void ScreenshotManager::setGalleryTagFilter(const QString &tagId)
{
    if (m_galleryTagFilter == tagId)
        return;
    m_galleryTagFilter = tagId;
    emit galleryTagFilterChanged();
    refreshGallery();
}

QPointF ScreenshotManager::editorPointToImage(qreal x, qreal y, qreal displayWidth, qreal displayHeight,
                                               int imageWidth, int imageHeight) const
{
    return ScreenshotEditorImage::displayToImagePoint(QPointF(x, y), QSizeF(displayWidth, displayHeight),
                                                       QSize(imageWidth, imageHeight));
}

QVariantMap ScreenshotManager::editorCropFromDrag(qreal startX, qreal startY, qreal endX, qreal endY,
                                                   int imageWidth, int imageHeight, qreal aspectRatio) const
{
    const QRectF crop = ScreenshotEditorImage::cropFromDrag(QPointF(startX, startY), QPointF(endX, endY),
                                                            QSize(imageWidth, imageHeight), aspectRatio);
    return {{QStringLiteral("x"), crop.x()}, {QStringLiteral("y"), crop.y()},
            {QStringLiteral("width"), crop.width()}, {QStringLiteral("height"), crop.height()}};
}

QString ScreenshotManager::saveEditedScreenshot(const QString &sourceScreenshotId, const QVariantMap &cropMap,
                                                 const QVariantList &strokes, bool inheritTags)
{
    m_lastSaveError.clear();
    auto fail = [this](const QString &message) {
        m_lastSaveError = message;
        emit messageChanged(message, true);
        return QString();
    };
    if (!m_databaseReady)
        return fail(m_database.lastError().isEmpty() ? QStringLiteral("Screenshot database is unavailable.") : m_database.lastError());
    const ScreenshotRecord source = m_database.screenshotById(sourceScreenshotId);
    if (source.id.isEmpty() || !QFileInfo(source.path).isFile())
        return fail(QStringLiteral("The source screenshot is no longer available."));
    if (source.width <= 0 || source.height <= 0 ||
        qint64(source.width) * source.height > 64LL * 1024 * 1024 ||
        qint64(source.width) * source.height * 4 > 256LL * 1024 * 1024)
        return fail(QStringLiteral("The source image exceeds the 64 megapixel / 256 MiB editing limit."));

    QRect crop(0, 0, source.width, source.height);
    if (cropMap.contains(QStringLiteral("width")) || cropMap.contains(QStringLiteral("height"))) {
        const qreal x = cropMap.value(QStringLiteral("x")).toDouble();
        const qreal y = cropMap.value(QStringLiteral("y")).toDouble();
        const qreal width = cropMap.value(QStringLiteral("width")).toDouble();
        const qreal height = cropMap.value(QStringLiteral("height")).toDouble();
        const qreal right = x + width;
        const qreal bottom = y + height;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || !std::isfinite(height) ||
            !std::isfinite(right) || !std::isfinite(bottom))
            return fail(QStringLiteral("The crop area is invalid."));
        if (width <= 0.0 || height <= 0.0)
            return fail(QStringLiteral("The crop area is empty."));
        if (x < 0.0 || y < 0.0 || right > source.width || bottom > source.height)
            return fail(QStringLiteral("The crop area is outside the source image."));
        crop = QRect(qFloor(x), qFloor(y), qCeil(right) - qFloor(x), qCeil(bottom) - qFloor(y))
                   .intersected(QRect(0, 0, source.width, source.height));
    }
    if (crop.width() <= 0 || crop.height() <= 0)
        return fail(QStringLiteral("The crop area is empty."));
    const qint64 outputBytes = qint64(crop.width()) * crop.height() * 4;
    const qint64 sourceWorkingBytes = qint64(source.width) * source.height * 4;
    const qint64 processingBytes = sourceWorkingBytes + outputBytes;
    if (outputBytes > 256LL * 1024 * 1024 ||
        processingBytes > ScreenshotSaveService::MaximumQueuedBytes ||
        !m_saveService.canAccept(processingBytes))
        return fail(QStringLiteral("The edited image exceeds the 64 megapixel / 256 MiB limit, or two saves are already pending."));

    const QString directoryPath = resolvedDestination();
    if (!QDir(directoryPath).exists() || !QFileInfo(directoryPath).isDir())
        return fail(QStringLiteral("Screenshot destination is unavailable: %1").arg(directoryPath));
    const QString targetPath = nextFilePath(directoryPath);
    SaveMetadata metadata;
    metadata.sourceScreenshotId = sourceScreenshotId;
    metadata.inheritTags = inheritTags;
    metadata.source = QStringLiteral("edited-copy");
    m_saveService.registerJob(targetPath, processingBytes, metadata,
                    [sourcePath = source.path, targetPath, crop, strokes] {
        QImage output;
        QString error;
        if (!ScreenshotEditorImage::render(sourcePath, crop, strokes, &output, &error))
            return SaveResult{false, error};
        return ScreenshotSaveService::writeImage(output, targetPath);
    });
    return targetPath;
}

QString ScreenshotManager::resolvedDestination() const
{
    if (!m_destinationOverride.isEmpty())
        return m_destinationOverride;
    const QString profileDirectory = m_profiles->activeScreenshotDirectory();
    return profileDirectory.isEmpty() ? m_settings->generalScreenshotDirectory() : profileDirectory;
}

QString ScreenshotManager::nextFilePath(const QString &directory) const
{
    return ScreenshotNaming::uniqueFilePath(directory, QDateTime::currentDateTime(),
                                            m_saveService.pendingPaths(), m_settings->filenamePattern());
}

bool ScreenshotManager::addToCollection(const QString &path, const QString &sourceScreenshotId, bool inheritTags,
                                        const QString &captureProfileId, const QString &tagId, const QString &source)
{
    if (!m_databaseReady) {
        m_lastSaveError = m_database.lastError().isEmpty()
                              ? QStringLiteral("Screenshot database is unavailable.")
                              : m_database.lastError();
        return false;
    }
    QString error;
    if (!m_collectionService.addScreenshot(path, sourceScreenshotId, inheritTags, captureProfileId,
                                           tagId, source, &error)) {
        m_lastSaveError = error;
        return false;
    }
    refreshGallery();
    return true;
}

void ScreenshotManager::refreshGallery()
{
    if (!m_databaseReady)
        return;
    m_gallery.setDirectory(resolvedDestination());
    m_gallery.setRecords(m_database.screenshots(resolvedDestination(), m_galleryTagFilter));
}

ScreenshotManager::SaveResult ScreenshotManager::writeImage(const QImage &image, const QString &path)
{
    return ScreenshotSaveService::writeImage(image, path);
}
