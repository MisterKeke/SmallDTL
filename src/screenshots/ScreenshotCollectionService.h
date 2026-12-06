#pragma once

#include <QString>
#include <QStringList>

class ApplicationDatabase;

class ScreenshotCollectionService final
{
public:
    explicit ScreenshotCollectionService(ApplicationDatabase *database);

    bool addScreenshot(const QString &path, const QString &sourceScreenshotId, bool inheritTags,
                       const QString &captureProfileId, const QString &tagId, const QString &source,
                       QString *error) const;
    QString renameScreenshot(const QString &path, const QString &newName, QString *error,
                             bool *changed) const;
    bool removeFromCollection(const QString &path, QString *error) const;
    bool deleteScreenshotFile(const QString &path, QString *error) const;

    QString createTag(const QString &name, QString *error) const;
    bool renameTag(const QString &tagId, const QString &name, QString *error) const;
    bool deleteTag(const QString &tagId, QString *error) const;
    int tagAssignmentState(const QString &tagId, const QStringList &screenshotIds) const;
    bool setTagForScreenshots(const QStringList &screenshotIds, const QString &tagId, bool assigned,
                              QString *error) const;

private:
    ApplicationDatabase *m_database = nullptr;
};
