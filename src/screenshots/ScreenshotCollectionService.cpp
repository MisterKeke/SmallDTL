#include "ScreenshotCollectionService.h"

#include "../storage/ApplicationDatabase.h"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QRegularExpression>
#include <QDir>

ScreenshotCollectionService::ScreenshotCollectionService(ApplicationDatabase *database)
    : m_database(database)
{
}

bool ScreenshotCollectionService::addScreenshot(const QString &path, const QString &sourceScreenshotId,
                                                  bool inheritTags, const QString &captureProfileId,
                                                  const QString &tagId, const QString &source,
                                                  QString *error) const
{
    if (error)
        error->clear();
    if (!m_database || !m_database->isReady()) {
        if (error)
            *error = m_database && !m_database->lastError().isEmpty()
                         ? m_database->lastError()
                         : QStringLiteral("Screenshot database is unavailable.");
        return false;
    }
    const QFileInfo file(path);
    QImageReader reader(path);
    const QString recordSource = source.isEmpty()
        ? (sourceScreenshotId.isEmpty() ? QStringLiteral("clipboard") : QStringLiteral("edited-copy"))
        : source;
    if (!m_database->addScreenshot(file.absoluteFilePath(), reader.size(), file.size(), recordSource,
                                   nullptr, sourceScreenshotId, inheritTags, captureProfileId, tagId)) {
        if (error)
            *error = m_database->lastError();
        return false;
    }
    return true;
}

QString ScreenshotCollectionService::renameScreenshot(const QString &path, const QString &newName,
                                                        QString *error, bool *changed) const
{
    if (error)
        error->clear();
    if (changed)
        *changed = false;
    const QString oldPath = QFileInfo(path).absoluteFilePath();
    const QString screenshotId = m_database->screenshotIdForPath(oldPath);
    if (screenshotId.isEmpty() || !QFileInfo::exists(oldPath)) {
        if (error)
            *error = QStringLiteral("That screenshot is no longer available.");
        return {};
    }

    QString baseName = newName.trimmed();
    if (baseName.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
        baseName.chop(4);
    static const QRegularExpression invalidName(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1F]"));
    while (baseName.endsWith(QLatin1Char('.')) || baseName.endsWith(QLatin1Char(' ')))
        baseName.chop(1);
    if (baseName.isEmpty() || baseName.contains(invalidName)) {
        if (error)
            *error = QStringLiteral("Choose a filename without Windows-reserved characters.");
        return {};
    }

    const QString newPath = QFileInfo(QDir(QFileInfo(oldPath).absolutePath())
                                          .filePath(baseName + QStringLiteral(".png")))
                                .absoluteFilePath();
    if (newPath.compare(oldPath, Qt::CaseInsensitive) == 0)
        return oldPath;
    if (QFileInfo::exists(newPath)) {
        if (error)
            *error = QStringLiteral("A file with that name already exists.");
        return {};
    }
    if (!QFile::rename(oldPath, newPath)) {
        if (error)
            *error = QStringLiteral("Could not rename the screenshot.");
        return {};
    }
    if (!m_database->updateScreenshotPath(screenshotId, newPath)) {
        QFile::rename(newPath, oldPath);
        if (error)
            *error = QStringLiteral("Could not update the screenshot database: %1").arg(m_database->lastError());
        return {};
    }
    if (changed)
        *changed = true;
    return newPath;
}

bool ScreenshotCollectionService::removeFromCollection(const QString &path, QString *error) const
{
    if (error)
        error->clear();
    const QString screenshotId = m_database->screenshotIdForPath(QFileInfo(path).absoluteFilePath());
    if (screenshotId.isEmpty())
        return false;
    if (!m_database->removeScreenshot(screenshotId)) {
        if (error)
            *error = QStringLiteral("Could not remove screenshot from the gallery: %1").arg(m_database->lastError());
        return false;
    }
    return true;
}

bool ScreenshotCollectionService::deleteScreenshotFile(const QString &path, QString *error) const
{
    if (error)
        error->clear();
    const QString normalized = QFileInfo(path).absoluteFilePath();
    const QString screenshotId = m_database->screenshotIdForPath(normalized);
    if (screenshotId.isEmpty() || !QFileInfo::exists(normalized)) {
        if (error)
            *error = QStringLiteral("That screenshot file is no longer available.");
        return false;
    }
    ScreenshotRecord removed;
    if (!m_database->removeScreenshot(screenshotId, &removed)) {
        if (error)
            *error = QStringLiteral("Could not remove screenshot from the database: %1").arg(m_database->lastError());
        return false;
    }
    if (!QFile::remove(normalized)) {
        if (!m_database->restoreScreenshot(removed)) {
            if (error)
                *error = QStringLiteral("Could not delete the screenshot file or restore its gallery record: %1")
                             .arg(m_database->lastError());
        } else if (error) {
            *error = QStringLiteral("Could not delete the screenshot file.");
        }
        return false;
    }
    return true;
}

QString ScreenshotCollectionService::createTag(const QString &name, QString *error) const
{
    if (error)
        error->clear();
    const QString id = m_database->createTag(name);
    if (id.isEmpty() && error)
        *error = QStringLiteral("Could not create tag: %1").arg(m_database->lastError());
    return id;
}

bool ScreenshotCollectionService::renameTag(const QString &tagId, const QString &name, QString *error) const
{
    if (error)
        error->clear();
    if (m_database->renameTag(tagId, name))
        return true;
    if (error)
        *error = QStringLiteral("Could not rename tag: %1").arg(m_database->lastError());
    return false;
}

bool ScreenshotCollectionService::deleteTag(const QString &tagId, QString *error) const
{
    if (error)
        error->clear();
    if (m_database->deleteTag(tagId))
        return true;
    if (error)
        *error = QStringLiteral("Could not delete tag: %1").arg(m_database->lastError());
    return false;
}

int ScreenshotCollectionService::tagAssignmentState(const QString &tagId,
                                                       const QStringList &screenshotIds) const
{
    return m_database->tagAssignmentState(tagId, screenshotIds);
}

bool ScreenshotCollectionService::setTagForScreenshots(const QStringList &screenshotIds,
                                                         const QString &tagId, bool assigned,
                                                         QString *error) const
{
    if (error)
        error->clear();
    if (m_database->setTagForScreenshots(screenshotIds, tagId, assigned))
        return true;
    if (error)
        *error = QStringLiteral("Could not update screenshot tags: %1").arg(m_database->lastError());
    return false;
}
