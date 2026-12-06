#include "FileShelfManager.h"
#include "FileShelfTransfer.h"

#include "../clipboard/ClipboardService.h"
#include "../app/LocalFileUrl.h"

#include <QDesktopServices>
#include <QDir>
#include <QDrag>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QWindow>
#include <QtConcurrent/QtConcurrentRun>
#include <utility>

namespace {
QString normalized(const QString &path)
{
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}
}

FileShelfManager::FileShelfManager(ApplicationDatabase *database, ClipboardService *clipboard, QObject *parent)
    : QAbstractListModel(parent), m_database(database), m_clipboard(clipboard)
{
    m_progressTimer.setInterval(100);
    connect(&m_progressTimer, &QTimer::timeout, this, &FileShelfManager::progressChanged);
    connect(&m_metadataWatcher, &QFutureWatcher<MetadataResult>::finished, this, [this] {
        const auto result = m_metadataWatcher.result();
        m_metadataBusy = false;
        if (result.revision != m_metadataRevision) { refreshMetadata(); return; }
        m_availability = result.values;
        if (!m_visibleRows.isEmpty()) emit dataChanged(index(0), index(m_visibleRows.size()-1), {SizeBytesRole, AvailableRole});
    });
    connect(&m_transferWatcher, &QFutureWatcher<TransferSummary>::finished, this, [this] {
        if (!m_busy) return; // Shutdown may already have applied the result.
        TransferSummary result = m_transferWatcher.result();
        updateMovedReferences(result);
        m_progressTimer.stop();
        emit progressChanged();
        setBusy(false);
        QString summary = QStringLiteral("Completed: %1, skipped: %2, failed: %3.")
                              .arg(result.succeeded).arg(result.skipped).arg(result.failed);
        if (result.cancelled) summary.prepend(QStringLiteral("Cancelled. "));
        setMessage(summary, result.failed > 0);
        if (!result.details.isEmpty())
            summary += QLatin1Char('\n') + result.details.join(QLatin1Char('\n'));
        emit operationFinished(result.succeeded, result.skipped, result.failed, result.details);
        refresh();
    });
    refresh();
}

FileShelfManager::~FileShelfManager()
{
    finishTransfer();
    m_metadataWatcher.waitForFinished();
}

void FileShelfManager::cancelTransfer()
{
    if (m_transfer && busy()) {
        m_transfer->cancel.store(true);
        setMessage(QStringLiteral("Cancelling after the current filesystem operation; source files will be preserved where copying has not committed."));
        emit progressChanged();
    }
}

void FileShelfManager::finishTransfer()
{
    cancelTransfer();
    if (m_transferWatcher.isRunning()) m_transferWatcher.waitForFinished();
    if (m_busy && m_database) {
        TransferSummary result = m_transferWatcher.result();
        updateMovedReferences(result);
        m_progressTimer.stop();
        setBusy(false);
    }
}

void FileShelfManager::updateMovedReferences(TransferSummary &result)
{
    for (const auto &entry : std::as_const(result.movedPaths)) {
        if (m_database->updateFileShelfPath(entry.first, entry.second))
            continue;
        --result.succeeded;
        ++result.failed;
        result.details.append(QStringLiteral("%1: moved successfully but its shelf reference could not be updated: %2")
                                  .arg(entry.second, m_database->lastError()));
    }
}

void FileShelfManager::refreshMetadata()
{
    const auto records = m_records;
    const auto revision = m_metadataRevision;
    m_metadataBusy = true;
    m_metadataWatcher.setFuture(QtConcurrent::run([records, revision] {
        MetadataResult result;
        result.revision = revision;
        for (const auto &record : records) {
            const QFileInfo file(record.path);
            result.values.insert(record.id, {file.exists(), file.isFile() ? file.size() : record.sizeBytes});
        }
        return result;
    }));
}

int FileShelfManager::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_visibleRows.size();
}

QVariant FileShelfManager::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleRows.size())
        return {};
    const FileShelfRecord &record = m_records.at(m_visibleRows.at(index.row()));
    const auto metadata = m_availability.value(record.id, {false, record.sizeBytes});
    switch (role) {
    case IdRole: return record.id;
    case PathRole: return record.path;
    case DisplayNameRole: return record.displayName;
    case SourceFolderRole: return record.sourceFolder;
    case ItemTypeRole: return record.itemType;
    case FileTypeRole: {
        if (record.itemType == QStringLiteral("folder")) return QStringLiteral("Folder");
        const QString suffix = QFileInfo(record.path).suffix();
        return suffix.isEmpty() ? QStringLiteral("File") : suffix.toUpper() + QStringLiteral(" file");
    }
    case SizeBytesRole: return metadata.size;
    case AvailableRole: return metadata.available;
    case FavoriteRole: return record.favorite;
    case CollectionIdsRole: return record.collectionIds;
    case CollectionNamesRole: {
        QStringList names;
        for (const QVariant &value : m_collectionValues) {
            const QVariantMap collection = value.toMap();
            if (record.collectionIds.contains(collection.value(QStringLiteral("id")).toString()))
                names.append(collection.value(QStringLiteral("name")).toString());
        }
        return names.join(QStringLiteral(" · "));
    }
    default: return {};
    }
}

QHash<int, QByteArray> FileShelfManager::roleNames() const
{
    return {{IdRole, "entryId"}, {PathRole, "path"}, {DisplayNameRole, "displayName"},
            {SourceFolderRole, "sourceFolder"}, {ItemTypeRole, "itemType"},
            {FileTypeRole, "fileType"}, {SizeBytesRole, "sizeBytes"}, {AvailableRole, "available"},
            {FavoriteRole, "favorite"}, {CollectionIdsRole, "collectionIds"}, {CollectionNamesRole, "collectionNames"}};
}

void FileShelfManager::refresh()
{
    if (!m_database || !m_database->isReady())
        return;
    m_records = m_database->fileShelfEntries();
    QSet<QString> currentIds;
    for (const FileShelfRecord &record : m_records)
        currentIds.insert(record.id);
    for (auto it = m_selected.begin(); it != m_selected.end();) {
        if (!currentIds.contains(*it)) it = m_selected.erase(it); else ++it;
    }
    if (!currentIds.contains(m_anchorId))
        m_anchorId.clear();
    rebuildView();
    refreshCollections();
    emit selectionChanged();
    ++m_metadataRevision;
    if (!m_metadataBusy) refreshMetadata();
}

QVariantList FileShelfManager::collections() const
{
    return m_collectionValues;
}

void FileShelfManager::refreshCollections()
{
    m_collectionValues.clear();
    if (m_database && m_database->isReady()) {
        for (const FileShelfCollection &collection : m_database->fileShelfCollections()) {
            m_collectionValues.append(QVariantMap{{QStringLiteral("id"), collection.id},
                                                  {QStringLiteral("name"), collection.name},
                                                  {QStringLiteral("favorite"), collection.favorite},
                                                  {QStringLiteral("lastUsedAt"), collection.lastUsedAt}});
        }
    }
    emit collectionsChanged();
    if (!m_visibleRows.isEmpty())
        emit dataChanged(index(0), index(m_visibleRows.size() - 1), {CollectionNamesRole});
}

void FileShelfManager::rebuildView()
{
    beginResetModel();
    m_visibleRows.clear();
    const QString needle = m_searchText.trimmed().toCaseFolded();
    for (int row = 0; row < m_records.size(); ++row) {
        const FileShelfRecord &record = m_records.at(row);
        if (m_favoritesOnly && !record.favorite)
            continue;
        if (!m_collectionFilter.isEmpty() && !record.collectionIds.contains(m_collectionFilter))
            continue;
        if (!needle.isEmpty() && !record.displayName.toCaseFolded().contains(needle) &&
            !record.path.toCaseFolded().contains(needle))
            continue;
        m_visibleRows.append(row);
    }
    endResetModel();
    emit countChanged();
    emit viewChanged();
}

void FileShelfManager::setCollectionFilter(const QString &collectionId)
{
    if (m_collectionFilter == collectionId && !m_favoritesOnly)
        return;
    if (!collectionId.isEmpty() && m_database && m_database->touchFileShelfCollection(collectionId))
        refreshCollections();
    m_collectionFilter = collectionId;
    m_favoritesOnly = false;
    rebuildView();
}

void FileShelfManager::setSearchText(const QString &text)
{
    if (m_searchText == text)
        return;
    m_searchText = text;
    rebuildView();
}

void FileShelfManager::setFavoritesOnly(bool favoritesOnly)
{
    if (m_favoritesOnly == favoritesOnly && (!favoritesOnly || m_collectionFilter.isEmpty()))
        return;
    m_favoritesOnly = favoritesOnly;
    if (favoritesOnly)
        m_collectionFilter.clear();
    rebuildView();
}

int FileShelfManager::viewRowForId(const QString &id) const
{
    const int recordRow = rowForId(id);
    return m_visibleRows.indexOf(recordRow);
}

bool FileShelfManager::addPaths(const QStringList &paths)
{
    return addPathsToCollection(paths, {});
}

bool FileShelfManager::addPathsToCollection(const QStringList &paths, const QString &collectionId)
{
    if (!m_database || !m_database->isReady()) {
        setMessage(QStringLiteral("The file shelf database is unavailable."), true);
        return false;
    }
    QVector<FileShelfRecord> records;
    QStringList failures;
    for (const QString &rawPath : paths) {
        const QString path = normalized(rawPath);
        if (rawPath.trimmed().isEmpty())
            continue;
        const QFileInfo info(path);
        if (!info.exists() || (!info.isFile() && !info.isDir())) {
            failures.append(QStringLiteral("%1: path is unavailable or unsupported.").arg(rawPath));
            continue;
        }
        FileShelfRecord record;
        record.path = path;
        record.displayName = info.fileName();
        if (record.displayName.isEmpty())
            record.displayName = path;
        record.sourceFolder = info.isDir() ? info.absolutePath() : info.absolutePath();
        record.itemType = info.isDir() ? QStringLiteral("folder") : QStringLiteral("file");
        record.sizeBytes = info.isFile() ? info.size() : 0;
        records.append(record);
    }
    int inserted = 0;
    int duplicates = 0;
    if (!m_database->addFileShelfEntries(records, &inserted, &duplicates, collectionId)) {
        setMessage(m_database->lastError(), true);
        return false;
    }
    refresh();
    QString message = QStringLiteral("Added %1 reference(s); %2 duplicate(s) skipped.").arg(inserted).arg(duplicates);
    if (!failures.isEmpty())
        message += QStringLiteral(" %1 path(s) failed: %2").arg(failures.size()).arg(failures.join(QStringLiteral("; ")));
    setMessage(message, !failures.isEmpty());
    return failures.isEmpty();
}

QString FileShelfManager::createCollection(const QString &name)
{
    const QString id = m_database ? m_database->createFileShelfCollection(name) : QString();
    if (id.isEmpty()) {
        setMessage(m_database ? m_database->lastError() : QStringLiteral("The file shelf database is unavailable."), true);
        return {};
    }
    refreshCollections();
    setMessage(QStringLiteral("Created collection “%1”.").arg(name.trimmed()));
    return id;
}

bool FileShelfManager::renameCollection(const QString &id, const QString &name)
{
    if (!m_database || !m_database->renameFileShelfCollection(id, name)) {
        setMessage(m_database ? m_database->lastError() : QStringLiteral("The file shelf database is unavailable."), true);
        return false;
    }
    refreshCollections();
    setMessage(QStringLiteral("Collection renamed."));
    return true;
}

bool FileShelfManager::deleteCollection(const QString &id)
{
    if (!m_database || !m_database->deleteFileShelfCollection(id)) {
        setMessage(m_database ? m_database->lastError() : QStringLiteral("The file shelf database is unavailable."), true);
        return false;
    }
    if (m_collectionFilter == id)
        m_collectionFilter.clear();
    refreshCollections();
    rebuildView();
    setMessage(QStringLiteral("Collection deleted. Shelf items and source files were left in place."));
    return true;
}

bool FileShelfManager::setCollectionFavorite(const QString &id, bool favorite)
{
    if (!m_database || !m_database->setFileShelfCollectionFavorite(id, favorite)) {
        setMessage(m_database ? m_database->lastError() : QStringLiteral("The file shelf database is unavailable."), true);
        return false;
    }
    refreshCollections();
    return true;
}

bool FileShelfManager::setEntryFavorite(const QString &id, bool favorite)
{
    if (!m_database || !m_database->setFileShelfFavorite(id, favorite)) {
        setMessage(m_database ? m_database->lastError() : QStringLiteral("The file shelf database is unavailable."), true);
        return false;
    }
    refresh();
    return true;
}

bool FileShelfManager::setSelectedCollectionMembership(const QString &collectionId, bool assigned)
{
    if (collectionId.isEmpty()) {
        setMessage(QStringLiteral("Choose a collection first."), true);
        return false;
    }
    if (!m_database || !m_database->setFileShelfCollectionMembership(selectedIds(), collectionId, assigned)) {
        setMessage(m_database ? m_database->lastError() : QStringLiteral("The file shelf database is unavailable."), true);
        return false;
    }
    m_database->touchFileShelfCollection(collectionId);
    refresh();
    refreshCollections();
    setMessage(assigned ? QStringLiteral("Added selected references to the collection.")
                        : QStringLiteral("Removed selected references from the collection."));
    return true;
}

void FileShelfManager::locateEntryReplacement(const QString &id)
{
    const int row = rowForId(id);
    if (row < 0)
        return;
    const FileShelfRecord &record = m_records.at(row);
    const QString path = record.itemType == QStringLiteral("folder")
        ? QFileDialog::getExistingDirectory(nullptr, QStringLiteral("Locate moved folder"), record.sourceFolder,
                                            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks)
        : QFileDialog::getOpenFileName(nullptr, QStringLiteral("Locate moved file"), record.sourceFolder);
    if (!path.isEmpty())
        repairEntry(id, path);
}

bool FileShelfManager::repairEntry(const QString &id, const QString &replacementPath)
{
    const int row = rowForId(id);
    if (row < 0) {
        setMessage(QStringLiteral("The shelf item no longer exists."), true);
        return false;
    }
    const QFileInfo replacement(replacementPath);
    const FileShelfRecord &record = m_records.at(row);
    if (!replacement.exists() || (!replacement.isFile() && !replacement.isDir()) ||
        (record.itemType == QStringLiteral("folder")) != replacement.isDir()) {
        setMessage(QStringLiteral("Choose an available %1 as the replacement.")
                       .arg(record.itemType == QStringLiteral("folder") ? QStringLiteral("folder") : QStringLiteral("file")), true);
        return false;
    }
    if (!m_database || !m_database->updateFileShelfPath(id, replacementPath)) {
        setMessage(m_database ? m_database->lastError() : QStringLiteral("The file shelf database is unavailable."), true);
        return false;
    }
    refresh();
    setMessage(QStringLiteral("Shelf reference repaired. Its ID, favorites, and collection memberships were preserved."));
    return true;
}

bool FileShelfManager::beginQuickAdd()
{
    const ClipboardSnapshot snapshot = m_clipboard ? m_clipboard->currentSnapshot() : ClipboardSnapshot();
    if (snapshot.type != QStringLiteral("files") || snapshot.urls.isEmpty()) {
        setMessage(QStringLiteral("The current clipboard contains no file or folder references."), true);
        return false;
    }
    m_pendingQuickUrls = snapshot.urls;
    bool localReference = false;
    QStringList unsupported;
    for (const QUrl &url : m_pendingQuickUrls) {
        QString path, error;
        if (LocalFileUrl::toPath(QVariant::fromValue(url), &path, &error))
            localReference = true;
        else
            unsupported.append(url.toString());
    }
    emit quickAddChanged();
    if (!localReference) {
        m_pendingQuickUrls.clear();
        emit quickAddChanged();
        setMessage(QStringLiteral("Clipboard items are not local file or folder URLs: %1")
                       .arg(unsupported.join(QStringLiteral("; "))), true);
        return false;
    }
    if (!unsupported.isEmpty())
        setMessage(QStringLiteral("Some clipboard items are unsupported and will be reported when added: %1")
                       .arg(unsupported.join(QStringLiteral("; "))), true);
    else
        setMessage(QStringLiteral("Choose a collection for %1 clipboard reference(s).")
                       .arg(m_pendingQuickUrls.size()));
    return true;
}

bool FileShelfManager::quickAddToCollection(const QString &collectionId)
{
    if (m_pendingQuickUrls.isEmpty()) {
        setMessage(QStringLiteral("There are no clipboard file references waiting to add."), true);
        return false;
    }
    QStringList paths;
    QStringList unsupported;
    for (const QUrl &url : m_pendingQuickUrls) {
        QString path, error;
        if (LocalFileUrl::toPath(QVariant::fromValue(url), &path, &error))
            paths.append(path);
        else
            unsupported.append(QStringLiteral("%1: %2").arg(url.toString(), error));
    }
    const bool pathsAdded = addPathsToCollection(paths, collectionId);
    if (!unsupported.isEmpty()) {
        QString message = m_message;
        if (!message.isEmpty()) message += QLatin1Char('\n');
        message += QStringLiteral("Unsupported clipboard item(s): %1").arg(unsupported.join(QStringLiteral("; ")));
        setMessage(message, true);
        return false;
    }
    if (pathsAdded) {
        m_pendingQuickUrls.clear();
        emit quickAddChanged();
    }
    return pathsAdded;
}

void FileShelfManager::cancelQuickAdd()
{
    if (m_pendingQuickUrls.isEmpty())
        return;
    m_pendingQuickUrls.clear();
    emit quickAddChanged();
}

bool FileShelfManager::addFileUrls(const QVariantList &urls)
{
    if (urls.isEmpty()) {
        setMessage(QStringLiteral("No file URLs were dropped."), true);
        return false;
    }
    QStringList paths;
    paths.reserve(urls.size());
    for (const QVariant &value : urls) {
        QString path, error;
        if (!LocalFileUrl::toPath(value, &path, &error)) {
            setMessage(error, true);
            return false;
        }
        paths.append(path);
    }
    return addPaths(paths);
}

void FileShelfManager::addFilesDialog()
{
    const QStringList paths = QFileDialog::getOpenFileNames(nullptr, QStringLiteral("Add files to shelf"));
    if (!paths.isEmpty())
        addPaths(paths);
}

void FileShelfManager::addFolderDialog()
{
    const QString path = QFileDialog::getExistingDirectory(nullptr, QStringLiteral("Add folder to shelf"), {},
                                                            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!path.isEmpty())
        addPaths({path});
}

int FileShelfManager::rowForId(const QString &id) const
{
    for (int row = 0; row < m_records.size(); ++row)
        if (m_records.at(row).id == id)
            return row;
    return -1;
}

void FileShelfManager::toggleSelection(const QString &id)
{
    if (rowForId(id) < 0)
        return;
    if (m_selected.contains(id)) m_selected.remove(id); else m_selected.insert(id);
    m_anchorId = id;
    emit selectionChanged();
}

void FileShelfManager::clickItem(const QString &id, bool control, bool shift)
{
    const int row = viewRowForId(id);
    if (row < 0)
        return;
    if (shift && !m_anchorId.isEmpty() && viewRowForId(m_anchorId) >= 0) {
        const int anchor = viewRowForId(m_anchorId);
        if (!control)
            m_selected.clear();
        for (int current = qMin(anchor, row); current <= qMax(anchor, row); ++current)
            m_selected.insert(m_records.at(m_visibleRows.at(current)).id);
    } else if (control) {
        if (m_selected.contains(id)) m_selected.remove(id); else m_selected.insert(id);
        m_anchorId = id;
    } else {
        m_selected = {id};
        m_anchorId = id;
    }
    emit selectionChanged();
}

void FileShelfManager::selectAll()
{
    m_selected.clear();
    for (int row : m_visibleRows)
        m_selected.insert(m_records.at(row).id);
    if (!m_visibleRows.isEmpty())
        m_anchorId = m_records.at(m_visibleRows.first()).id;
    emit selectionChanged();
}

void FileShelfManager::clearSelection()
{
    if (m_selected.isEmpty())
        return;
    m_selected.clear();
    m_anchorId.clear();
    emit selectionChanged();
}

bool FileShelfManager::removeSelected()
{
    const QStringList ids = selectedIds();
    if (!m_database->removeFileShelfEntries(ids)) {
        setMessage(m_database->lastError(), true);
        return false;
    }
    clearSelection();
    refresh();
    setMessage(QStringLiteral("Removed %1 shelf reference(s). Source files were left in place.").arg(ids.size()));
    return true;
}

bool FileShelfManager::removeEntry(const QString &id)
{
    int removed = 0;
    if (!m_database->removeFileShelfEntries({id}, &removed)) {
        setMessage(m_database->lastError(), true);
        return false;
    }
    refresh();
    setMessage(QStringLiteral("Removed %1 shelf reference(s). Source files were left in place.").arg(removed));
    return true;
}

bool FileShelfManager::clearShelf()
{
    int removed = 0;
    if (!m_database->clearFileShelf(&removed)) {
        setMessage(m_database->lastError(), true);
        return false;
    }
    clearSelection();
    refresh();
    setMessage(QStringLiteral("Cleared %1 shelf reference(s). Source files were left in place.").arg(removed));
    return true;
}

bool FileShelfManager::openEntry(const QString &id)
{
    const int row = rowForId(id);
    if (row < 0) return false;
    const QString path = m_records.at(row).path;
    if (!QFileInfo::exists(path)) {
        setMessage(QStringLiteral("This shelf item is missing: %1").arg(path), true);
        return false;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        setMessage(QStringLiteral("Windows could not open: %1").arg(path), true);
        return false;
    }
    return true;
}

bool FileShelfManager::openLocation(const QString &id)
{
    const int row = rowForId(id);
    if (row < 0) return false;
    const QString path = m_records.at(row).sourceFolder;
    if (!QFileInfo::exists(path)) {
        setMessage(QStringLiteral("This shelf location is missing: %1").arg(path), true);
        return false;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        setMessage(QStringLiteral("Windows could not open this location: %1").arg(path), true);
        return false;
    }
    return true;
}

bool FileShelfManager::copyPath(const QString &id)
{
    const int row = rowForId(id);
    if (row < 0) return false;
    m_clipboard->writeText(m_records.at(row).path);
    setMessage(QStringLiteral("Copied the path to the clipboard."));
    return true;
}

bool FileShelfManager::copySelectedPaths()
{
    QStringList paths;
    for (const FileShelfRecord &record : m_records)
        if (m_selected.contains(record.id))
            paths.append(record.path);
    if (paths.isEmpty()) return false;
    m_clipboard->writeText(paths.join(QLatin1Char('\n')));
    setMessage(QStringLiteral("Copied %1 path(s) to the clipboard.").arg(paths.size()));
    return true;
}

bool FileShelfManager::beginExternalDrag(const QStringList &ids)
{
    const QList<QUrl> urls = localFileUrlsForIds(ids);
    if (urls.isEmpty()) {
        setMessage(QStringLiteral("No available shelf items are selected for dragging."), true);
        return false;
    }
    QWindow *sourceWindow = QGuiApplication::focusWindow();
    if (!sourceWindow) {
        setMessage(QStringLiteral("The file shelf window is not active, so a native drag cannot start."), true);
        return false;
    }
    QDrag drag(sourceWindow);
    auto *mimeData = new QMimeData;
    mimeData->setUrls(urls);
    drag.setMimeData(mimeData);
    drag.exec(Qt::CopyAction, Qt::CopyAction);
    return true;
}

QList<QUrl> FileShelfManager::localFileUrlsForIds(const QStringList &ids) const
{
    QList<QUrl> urls;
    for (const FileShelfRecord &record : m_records)
        if (ids.contains(record.id) && QFileInfo::exists(record.path))
            urls.append(QUrl::fromLocalFile(record.path));
    return urls;
}

QString FileShelfManager::chooseTransferDestination()
{
    return QFileDialog::getExistingDirectory(nullptr, QStringLiteral("Choose destination folder"), {},
                                             QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
}

QVariantList FileShelfManager::previewTransfer(const QString &destination, bool move)
{
    Q_UNUSED(move)
    QVariantList plan;
    const QFileInfo destinationInfo(destination);
    if (!destinationInfo.exists() || !destinationInfo.isDir()) {
        setMessage(QStringLiteral("Choose an existing destination folder."), true);
        return plan;
    }
    QSet<QString> plannedNames;
    for (const FileShelfRecord &record : m_records) {
        if (!m_selected.contains(record.id)) continue;
        const QString target = QDir(normalized(destination)).filePath(record.displayName);
        const QString nameKey = record.displayName.toCaseFolded();
        const bool collision = QFileInfo::exists(target) || plannedNames.contains(nameKey);
        plannedNames.insert(nameKey);
        QVariantMap item;
        item.insert(QStringLiteral("id"), record.id);
        item.insert(QStringLiteral("source"), record.path);
        item.insert(QStringLiteral("name"), record.displayName);
        item.insert(QStringLiteral("directory"), record.itemType == QStringLiteral("folder"));
        item.insert(QStringLiteral("conflict"), collision);
        item.insert(QStringLiteral("resolution"), collision ? QStringLiteral("skip") : QString());
        plan.append(item);
    }
    return plan;
}

bool FileShelfManager::startTransfer(const QVariantList &plan, const QString &destination, bool move)
{
    if (m_busy) {
        setMessage(QStringLiteral("A file operation is already running."), true);
        return false;
    }
    const QString destinationPath = normalized(destination);
    if (!QFileInfo(destinationPath).isDir() || plan.isEmpty()) {
        setMessage(QStringLiteral("Choose a destination folder and at least one available shelf item."), true);
        return false;
    }
    QVector<TransferItem> items;
    for (const QVariant &value : plan) {
        const QVariantMap map = value.toMap();
        const QString id = map.value(QStringLiteral("id")).toString();
        const int row = rowForId(id);
        if (row < 0) continue;
        TransferItem item;
        item.id = id;
        item.source = m_records.at(row).path;
        item.targetName = map.value(QStringLiteral("name")).toString();
        item.resolution = map.value(QStringLiteral("resolution")).toString();
        item.directory = m_records.at(row).itemType == QStringLiteral("folder");
        items.append(item);
    }
    if (items.isEmpty()) {
        setMessage(QStringLiteral("The selected shelf items are no longer available."), true);
        return false;
    }
    m_transfer = std::make_shared<TransferControl>();
    m_transfer->itemCount = items.size();
    m_progressTimer.start();
    emit progressChanged();
    setBusy(true);
    setMessage(move ? QStringLiteral("Moving selected items…") : QStringLiteral("Copying selected items…"));
    m_transferWatcher.setFuture(QtConcurrent::run([items, destinationPath, move, control = m_transfer] {
        return FileShelfTransfer::executeTransfers(items, destinationPath, move, control);
    }));
    return true;
}

void FileShelfManager::setMessage(const QString &message, bool isError)
{
    m_message = message;
    m_messageIsError = isError;
    emit messageChanged();
}

void FileShelfManager::setBusy(bool busy)
{
    if (m_busy == busy) return;
    m_busy = busy;
    emit busyChanged();
}
