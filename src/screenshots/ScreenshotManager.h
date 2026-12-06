#pragma once

#include <QImage>
#include <QObject>
#include <QPointF>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "../profiles/ProfileManager.h"
#include "../storage/ApplicationDatabase.h"
#include "../clipboard/ClipboardService.h"
#include "AutomaticScreenshotService.h"
#include "ScreenshotCollectionService.h"
#include "ScreenshotGalleryModel.h"
#include "ScreenshotSaveService.h"

class SettingsManager;
class QClipboard;

class ScreenshotManager final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString destination READ destination NOTIFY destinationChanged)
    Q_PROPERTY(bool destinationOverridden READ destinationOverridden NOTIFY destinationChanged)
    Q_PROPERTY(bool clipboardHasImage READ clipboardHasImage NOTIFY clipboardHasImageChanged)
    Q_PROPERTY(ScreenshotGalleryModel *gallery READ gallery CONSTANT)
    Q_PROPERTY(QVariantList tags READ tags NOTIFY tagsChanged)
    Q_PROPERTY(QString galleryTagFilter READ galleryTagFilter NOTIFY galleryTagFilterChanged)
    Q_PROPERTY(bool automaticClipboardSavingEnabled READ automaticClipboardSavingEnabled NOTIFY automaticClipboardSavingChanged)
    Q_PROPERTY(bool automaticClipboardSavingPaused READ automaticClipboardSavingPaused NOTIFY automaticClipboardSavingChanged)

public:
    ScreenshotManager(ProfileManager *profiles, SettingsManager *settings, QObject *parent = nullptr);
    ~ScreenshotManager() override;

    QString destination() const;
    bool destinationOverridden() const;
    bool clipboardHasImage() const;
    ScreenshotGalleryModel *gallery();
    QVariantList tags() const;
    QString galleryTagFilter() const { return m_galleryTagFilter; }
    bool automaticClipboardSavingEnabled() const;
    bool automaticClipboardSavingPaused() const { return m_automaticScreenshotService.paused(); }
    bool databaseReady() const { return m_databaseReady; }
    QString databaseError() const { return m_database.lastError(); }
    ApplicationDatabase *database() { return &m_database; }
    ClipboardService *clipboardService() { return &m_clipboardService; }
    QString profileDestination(const QString &profileId) const;
    QString generalDestination() const;

    void setDestinationOverride(const QString &directory);
    void clearDestinationOverride();
    Q_INVOKABLE void selectDestination(const QString &directory);

    Q_INVOKABLE QString saveClipboardImage();
    Q_INVOKABLE QString saveGeneratedImage(const QImage &image, const QString &tagId = {});
    Q_INVOKABLE bool saveHistoryImage(const QString &payloadPath, const QString &tagId = {});
    Q_INVOKABLE bool openImage(const QString &path) const;
    Q_INVOKABLE bool openContainingFolder(const QString &path) const;
    Q_INVOKABLE bool copyImageToClipboard(const QString &path);
    Q_INVOKABLE void copyPath(const QString &path) const;
    Q_INVOKABLE QString renameScreenshot(const QString &path, const QString &newName);
    Q_INVOKABLE bool removeFromCollection(const QString &path);
    Q_INVOKABLE bool deleteScreenshotFile(const QString &path);
    Q_INVOKABLE QString createTag(const QString &name);
    Q_INVOKABLE bool renameTag(const QString &tagId, const QString &name);
    Q_INVOKABLE bool deleteTag(const QString &tagId);
    Q_INVOKABLE int tagAssignmentState(const QString &tagId, const QStringList &screenshotIds) const;
    Q_INVOKABLE bool setTagForScreenshots(const QStringList &screenshotIds, const QString &tagId, bool assigned);
    Q_INVOKABLE void setGalleryTagFilter(const QString &tagId);
    Q_INVOKABLE void setAutomaticClipboardSavingPaused(bool paused);
    Q_INVOKABLE QPointF editorPointToImage(qreal x, qreal y, qreal displayWidth, qreal displayHeight,
                                           int imageWidth, int imageHeight) const;
    Q_INVOKABLE QVariantMap editorCropFromDrag(qreal startX, qreal startY, qreal endX, qreal endY,
                                               int imageWidth, int imageHeight, qreal aspectRatio) const;
    Q_INVOKABLE QString saveEditedScreenshot(const QString &sourceScreenshotId, const QVariantMap &crop,
                                              const QVariantList &strokes, bool inheritTags);
    void finishPendingSaves();
    QString lastSaveError() const { return m_lastSaveError; }

signals:
    void tagAssignmentsChanged();
    void destinationChanged();
    void clipboardHasImageChanged();
    void tagsChanged();
    void galleryTagFilterChanged();
    void automaticClipboardSavingChanged();
    void messageChanged(const QString &message, bool isError);
    void saveFinished(const QString &path, bool success, const QString &message);

private:
    friend class UnitTests;
    using SaveResult = ScreenshotSaveService::SaveResult;
    using SaveMetadata = ScreenshotSaveService::SaveMetadata;

    QString resolvedDestination() const;
    QString nextFilePath(const QString &directory) const;
    static SaveResult writeImage(const QImage &image, const QString &path);
    void completeSave(const QString &path, const SaveResult &result, const SaveMetadata &metadata);
    void refreshGallery();
    bool addToCollection(const QString &path, const QString &sourceScreenshotId = {}, bool inheritTags = false,
                         const QString &captureProfileId = {}, const QString &tagId = {}, const QString &source = {});

    ProfileManager *m_profiles = nullptr;
    SettingsManager *m_settings = nullptr;
    QClipboard *m_clipboard = nullptr;
    ClipboardService m_clipboardService;
    ApplicationDatabase m_database;
    ScreenshotSaveService m_saveService;
    AutomaticScreenshotService m_automaticScreenshotService;
    ScreenshotCollectionService m_collectionService;
    ScreenshotGalleryModel m_gallery;
    QString m_destinationOverride;
    QString m_galleryTagFilter;
    bool m_databaseReady = false;
    QString m_lastSaveError;
};
