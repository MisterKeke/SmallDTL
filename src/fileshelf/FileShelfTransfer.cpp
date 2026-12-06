#include "FileShelfTransfer.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>
#include <QScopeGuard>
#include <QTemporaryFile>
#include <QUuid>
#include <QThread>
#include <QVector>
#include <QByteArray>
#include <QSet>
#include <memory>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace FileShelfTransfer {
struct ComparablePath {
    QString path;
    QString fileIdentity;
};

QString finalPathForExistingNode(const QString &path, QString *fileIdentity)
{
#ifdef Q_OS_WIN
    const HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), 0,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        const DWORD required = GetFinalPathNameByHandleW(handle, nullptr, 0,
                                                          FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        QString resolved;
        if (required > 0) {
            QVector<wchar_t> buffer(static_cast<qsizetype>(required) + 1);
            const DWORD written = GetFinalPathNameByHandleW(handle, buffer.data(),
                                                              static_cast<DWORD>(buffer.size()),
                                                              FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            if (written > 0 && written < buffer.size())
                resolved = QString::fromWCharArray(buffer.constData(), static_cast<qsizetype>(written));
        }
        if (fileIdentity) {
            FILE_ID_INFO info{};
            if (GetFileInformationByHandleEx(handle, FileIdInfo, &info, sizeof(info))) {
                QByteArray identity = QByteArray::number(info.VolumeSerialNumber, 16) + ':';
                identity.append(reinterpret_cast<const char *>(info.FileId.Identifier), sizeof(info.FileId.Identifier));
                *fileIdentity = QString::fromLatin1(identity.toHex());
            }
        }
        CloseHandle(handle);
        if (!resolved.isEmpty()) {
            if (resolved.startsWith(QStringLiteral("\\\\?\\UNC\\"), Qt::CaseInsensitive))
                resolved = QStringLiteral("\\\\") + resolved.mid(8);
            else if (resolved.startsWith(QStringLiteral("\\\\?\\")))
                resolved.remove(0, 4);
            return resolved;
        }
    }
#else
    Q_UNUSED(fileIdentity)
#endif
    return QFileInfo(path).canonicalFilePath();
}

bool comparablePath(const QString &path, ComparablePath *result)
{
    if (!result || path.trimmed().isEmpty())
        return false;
    QFileInfo node(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
    QStringList suffix;
    while (!node.exists()) {
        if (node.isSymLink())
            return false;
        const QString name = node.fileName();
        const QString parent = node.dir().absolutePath();
        if (name.isEmpty() || parent == node.absoluteFilePath())
            return false;
        suffix.prepend(name);
        node.setFile(parent);
    }
    QString identity;
    QString resolved = finalPathForExistingNode(node.absoluteFilePath(), &identity);
    if (resolved.isEmpty())
        return false;
    for (const QString &part : suffix)
        resolved = QDir(resolved).filePath(part);
    result->path = QDir::fromNativeSeparators(QDir::cleanPath(resolved)).toCaseFolded();
    result->fileIdentity = identity;
    return true;
}

bool sameLocation(const QString &left, const QString &right)
{
    ComparablePath a, b;
    if (!comparablePath(left, &a) || !comparablePath(right, &b))
        return false;
    return a.path == b.path || (!a.fileIdentity.isEmpty() && a.fileIdentity == b.fileIdentity);
}

bool rejectUnsafeFolderDestination(const QString &source, const QString &target, QString *error)
{
    ComparablePath resolvedSource, resolvedTarget;
    if (!comparablePath(source, &resolvedSource) || !comparablePath(target, &resolvedTarget)) {
        if (error) *error = QStringLiteral("Could not resolve the source or destination through filesystem aliases; the operation was rejected.");
        return true;
    }
    if (resolvedSource.path == resolvedTarget.path ||
        (!resolvedSource.fileIdentity.isEmpty() && resolvedSource.fileIdentity == resolvedTarget.fileIdentity)) {
        if (error) *error = QStringLiteral("Source and destination resolve to the same filesystem location; the operation was rejected.");
        return true;
    }
    if (resolvedTarget.path.startsWith(resolvedSource.path.endsWith(QLatin1Char('/'))
                                           ? resolvedSource.path
                                           : resolvedSource.path + QLatin1Char('/'))) {
        if (error) *error = QStringLiteral("Destination resolves inside the source folder; the operation was rejected.");
        return true;
    }
    return false;
}

// Hold the exact source objects through copy and deletion. Files deny writers
// and renames; directories deny renames. Delete only these objects, never a
// recursively re-enumerated tree that may contain newly created user data.
class MoveSource final : public QIODevice
{
public:
    QString path;
    bool directory = false;
    ~MoveSource() override { closeHandle(); }
    bool acquire(const QString &source, bool isDirectory, QString *error)
    {
        path = source; directory = isDirectory;
#ifdef Q_OS_WIN
        m_handle = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ | DELETE,
                              FILE_SHARE_READ | (directory ? FILE_SHARE_WRITE : 0), nullptr,
                              OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (m_handle == INVALID_HANDLE_VALUE) {
            const DWORD code = GetLastError();
            if (error) *error = QStringLiteral("Could not protect move source %1 (Win32 error %2). Close applications editing it and try again; source preserved.")
                                    .arg(path).arg(code);
            return false;
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(m_handle, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory) {
            if (error) *error = QStringLiteral("Linked or unreadable move source was rejected: %1").arg(path);
            return false;
        }
        return QIODevice::open(QIODevice::ReadOnly);
#else
        if (error) *error = QStringLiteral("Protected file moves require Windows; source preserved.");
        return false;
#endif
    }
    bool removeProtected(QString *error)
    {
#ifdef Q_OS_WIN
        FILE_DISPOSITION_INFO disposition{TRUE};
        if (!SetFileInformationByHandle(m_handle, FileDispositionInfo, &disposition, sizeof(disposition))) {
            const DWORD code = GetLastError();
            if (error) *error = QStringLiteral("Copied data is at the destination, but source %1 could not be removed (Win32 error %2). Remaining source data was preserved.")
                                    .arg(path).arg(code);
            return false;
        }
        closeHandle();
        return true;
#else
        Q_UNUSED(error)
        return false;
#endif
    }
    bool isSequential() const override { return true; }
protected:
    qint64 readData(char *data, qint64 maximum) override
    {
#ifdef Q_OS_WIN
        DWORD count = 0;
        if (!ReadFile(m_handle, data, DWORD(qMin<qint64>(maximum, 1024 * 1024)), &count, nullptr)) {
            setErrorString(QStringLiteral("Could not read protected source (Win32 error %1).").arg(GetLastError()));
            return -1;
        }
        return count;
#else
        Q_UNUSED(data) Q_UNUSED(maximum)
        return -1;
#endif
    }
    qint64 writeData(const char *, qint64) override { return -1; }
private:
    void closeHandle()
    {
#ifdef Q_OS_WIN
        if (m_handle != INVALID_HANDLE_VALUE) { CloseHandle(m_handle); m_handle = INVALID_HANDLE_VALUE; }
#endif
    }
#ifdef Q_OS_WIN
    HANDLE m_handle = INVALID_HANDLE_VALUE;
#endif
};

struct MoveSnapshot {
    QVector<std::shared_ptr<MoveSource>> entries;
    QString root;
    bool acquire(const QString &source, bool directory, QString *error, FileShelfManager::TransferControl *control)
    {
        root = source;
        auto add = [&](const QString &path, bool isDirectory) {
            auto entry = std::make_shared<MoveSource>();
            if (!entry->acquire(path, isDirectory, error)) return false;
            entries.append(entry);
            return true;
        };
        if (!add(source, directory)) return false;
        if (!directory) return true;
        QDirIterator it(source, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            if (control->cancel.load()) return false;
            const QString path = it.next();
            if (!add(path, it.fileInfo().isDir())) return false;
        }
        return true;
    }
    bool unchanged(QString *error) const
    {
        if (entries.isEmpty() || !entries.first()->directory) return true;
        QSet<QString> expected;
        for (const auto &entry : entries) if (entry->path != root) expected.insert(entry->path);
        QSet<QString> current;
        QDirIterator it(root, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) current.insert(it.next());
        if (current == expected) return true;
        if (error) *error = QStringLiteral("The source folder changed during the move. Source data was preserved; review the destination copy before retrying.");
        return false;
    }
    bool removeSources(QString *error, FileShelfManager::TransferControl *control)
    {
        if (!unchanged(error)) return false;
        for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
            if (control->cancel.load()) {
                if (error) *error = QStringLiteral("Move cancelled; the destination copy and remaining source data were preserved.");
                return false;
            }
            // Windows refuses to delete a nonempty directory. A file created
            // after the manifest check therefore survives this final phase.
            if (!(*it)->removeProtected(error)) return false;
        }
        return true;
    }
};

bool copyStream(QIODevice *input, QIODevice *output, QString *error, FileShelfManager::TransferControl *control)
{
    QByteArray buffer(1024 * 1024, Qt::Uninitialized);
    while (true) {
        if (control->cancel.load()) { if (error) *error = QStringLiteral("Cancelled; source preserved."); return false; }
        const qint64 count = input->read(buffer.data(), buffer.size());
        if (count < 0) {
            if (error) *error = input->errorString();
            return false;
        }
        if (count == 0)
            return true;
        if (output->write(buffer.constData(), count) != count) {
            if (error) *error = output->errorString();
            return false;
        }
        control->bytes.fetch_add(count);
#ifdef SMALLDTL_TESTING
        // Run once on the worker so regressions can inject a change mid-copy.
        if (auto afterChunk = std::exchange(control->afterFirstCopyChunkForTesting, nullptr))
            afterChunk();
#endif
    }
}

bool copyFileSafely(const QString &source, const QString &target, bool replace, QString *error, FileShelfManager::TransferControl *control, MoveSource *protectedInput = nullptr)
{
    if (sameLocation(source, target)) {
        if (error) *error = QStringLiteral("Source and destination resolve to the same filesystem location; the operation was rejected.");
        return false;
    }
    QFile fileInput(source);
    QIODevice *input = protectedInput ? static_cast<QIODevice *>(protectedInput) : &fileInput;
    if (!protectedInput && !fileInput.open(QIODevice::ReadOnly)) {
        if (error) *error = fileInput.errorString();
        return false;
    }
    if (QFileInfo::exists(target)) {
        if (!replace) {
            if (error) *error = QStringLiteral("A file with this name appeared after the conflict preview.");
            return false;
        }
        QSaveFile output(target);
        output.setDirectWriteFallback(false);
        if (!output.open(QIODevice::WriteOnly)) {
            if (error) *error = output.errorString();
            return false;
        }
        if (!copyStream(input, &output, error, control) || (control->cancel.load() || !output.commit())) {
            if (error && error->isEmpty()) *error = output.errorString();
            output.cancelWriting();
            return false;
        }
        return true;
    }

    const QString parent = QFileInfo(target).absolutePath();
    QString stagedPath;
    {
        QTemporaryFile output(QDir(parent).filePath(QStringLiteral(".smalldtl-copy-XXXXXX")));
        if (!output.open()) {
            if (error) *error = output.errorString();
            return false;
        }
        stagedPath = output.fileName();
        if (!copyStream(input, &output, error, control))
            return false;
        output.setAutoRemove(false);
        output.close();
    }
    if (control->cancel.load()) { QFile::remove(stagedPath); if (error) *error = QStringLiteral("Cancelled; source preserved."); return false; }
    if (QFileInfo::exists(target)) {
        QFile::remove(stagedPath);
        if (error) *error = QStringLiteral("The destination appeared after preview; no existing file was replaced.");
        return false;
    }
    QFile stagedFile(stagedPath);
    if (!stagedFile.rename(target)) {
        const QString detail = stagedFile.errorString();
        QFile::remove(stagedPath);
        if (error) *error = QStringLiteral("Could not commit the staged file to %1: %2").arg(target, detail);
        return false;
    }
    return true;
}

bool copyDirectoryContents(const QString &source, const QString &target, QString *error, FileShelfManager::TransferControl *control, const MoveSnapshot *snapshot = nullptr)
{
    if (!QDir().mkpath(target)) {
        if (error) *error = QStringLiteral("Could not create destination folder.");
        return false;
    }
    const QDir sourceDir(source);
    if (snapshot) {
        for (const auto &entry : snapshot->entries) {
            if (control->cancel.load()) return false;
            if (entry->path == source) continue;
            const QString to = QDir(target).filePath(sourceDir.relativeFilePath(entry->path));
            if (entry->directory) {
                if (!QDir().mkpath(to)) { if (error) *error = QStringLiteral("Could not create folder: %1").arg(to); return false; }
            } else if (!copyFileSafely(entry->path, to, false, error, control, entry.get())) return false;
        }
        return snapshot->unchanged(error);
    }
    QDirIterator it(source, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (control->cancel.load()) { if (error) *error = QStringLiteral("Cancelled; source preserved."); return false; }
        const QString from = it.next();
        const QFileInfo info = it.fileInfo();
        if (info.isSymLink() || info.isJunction()) {
            if (error) *error = QStringLiteral("Folder contains a symbolic link that cannot be copied safely: %1").arg(from);
            return false;
        }
        const QString relative = sourceDir.relativeFilePath(from);
        const QString to = QDir(target).filePath(relative);
        if (info.isDir()) {
            if (!QDir().mkpath(to)) {
                if (error) *error = QStringLiteral("Could not create folder: %1").arg(to);
                return false;
            }
        } else if (!copyFileSafely(from, to, false, error, control)) {
            return false;
        }
    }
    return true;
}

bool movePath(const QString &source, const QString &target, QString *error = nullptr)
{
#ifdef Q_OS_WIN
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (MoveFileExW(reinterpret_cast<LPCWSTR>(source.utf16()), reinterpret_cast<LPCWSTR>(target.utf16()), MOVEFILE_WRITE_THROUGH)) return true;
        const DWORD code = GetLastError();
        if (error) *error = QStringLiteral("Win32 error %1").arg(code);
        if (code != ERROR_SHARING_VIOLATION && code != ERROR_ACCESS_DENIED) return false;
        QThread::msleep(20);
    }
    return false;
#else
    Q_UNUSED(error)
    return QDir().rename(source, target);
#endif
}

bool pathIsSame(const QString &left, const QString &right)
{
    return sameLocation(left, right);
}

QString availableRename(const QString &target)
{
    const QFileInfo info(target);
    const QString base = info.completeBaseName().isEmpty() ? info.fileName() : info.completeBaseName();
    const QString suffix = info.suffix();
    for (int index = 2; index < 1000000; ++index) {
        QString name = QStringLiteral("%1 (%2)").arg(base).arg(index);
        if (!suffix.isEmpty())
            name += QLatin1Char('.') + suffix;
        const QString candidate = QDir(info.absolutePath()).filePath(name);
        if (!QFileInfo::exists(candidate))
            return candidate;
    }
    return {};
}

bool copyDirectorySafely(const QString &source, const QString &target, bool replace, QString *error, FileShelfManager::TransferControl *control, const MoveSnapshot *snapshot = nullptr)
{
    if (rejectUnsafeFolderDestination(source, target, error))
        return false;
    const QString parent = QFileInfo(target).absolutePath();
    const QString stage = QDir(parent).filePath(QStringLiteral(".smalldtl-folder-%1")
                                                    .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    if (!copyDirectoryContents(source, stage, error, control, snapshot)) {
        QDir(stage).removeRecursively();
        return false;
    }
    if (control->cancel.load()) { QDir(stage).removeRecursively(); if (error) *error = QStringLiteral("Cancelled; source preserved."); return false; }
    QString backup;
    if (QFileInfo::exists(target)) {
        if (!replace) {
            QDir(stage).removeRecursively();
            if (error) *error = QStringLiteral("A folder with this name appeared after the conflict preview.");
            return false;
        }
        if (rejectUnsafeFolderDestination(source, target, error)) {
            QDir(stage).removeRecursively();
            return false;
        }
        backup = QDir(parent).filePath(QStringLiteral(".smalldtl-replaced-%1")
                                           .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        if (!movePath(target, backup)) {
            QDir(stage).removeRecursively();
            if (error) *error = QStringLiteral("Could not stage the existing destination folder for replacement.");
            return false;
        }
    }
    QString commitError;
    if (!movePath(stage, target, &commitError)) {
        QDir(stage).removeRecursively();
        const bool restored = backup.isEmpty() || movePath(backup, target);
        if (error) {
            if (!restored)
                *error = QStringLiteral("Could not commit the copied folder; the previous destination is preserved at %1 and needs manual recovery.").arg(backup);
            else
                *error = QStringLiteral("Could not commit the copied folder (%1); the previous destination was restored.").arg(commitError);
        }
        return false;
    }
    if (!backup.isEmpty() && !QDir(backup).removeRecursively()) {
        if (error) *error = QStringLiteral("The new folder was committed, but the replaced destination could not be cleaned up: %1").arg(backup);
        return false;
    }
    return true;
}

FileShelfManager::TransferSummary executeTransfers(const QVector<FileShelfManager::TransferItem> &items,
                                                   const QString &destination, bool move, const std::shared_ptr<FileShelfManager::TransferControl> &control)
{
    FileShelfManager::TransferSummary result;
    // Count on the worker; never walk a large folder on the GUI thread.
    for (const auto &item : items) {
        if (control->cancel.load()) break;
        if (!item.directory) control->total.fetch_add(QFileInfo(item.source).size());
        else {
            QDirIterator entries(item.source, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
            while (entries.hasNext() && !control->cancel.load()) {
                entries.next();
                if (!entries.fileInfo().isSymLink()) control->total.fetch_add(entries.fileInfo().size());
            }
        }
    }
    for (const auto &item : items) {
        if (control->cancel.load()) { result.cancelled = true; break; }
        const auto completed = qScopeGuard([&] { control->completed.fetch_add(1); });
        const QFileInfo sourceInfo(item.source);
        if (!sourceInfo.exists() || (item.directory ? !sourceInfo.isDir() : !sourceInfo.isFile())) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: the source is unavailable.").arg(item.source));
            continue;
        }
        if (item.targetName.isEmpty() || QFileInfo(item.targetName).fileName() != item.targetName) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: invalid destination name.").arg(item.source));
            continue;
        }
        QString target = QDir(destination).filePath(item.targetName);
        QString safetyError;
        if (item.directory && rejectUnsafeFolderDestination(item.source, target, &safetyError)) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: %2").arg(item.source, safetyError));
            continue;
        }
        ComparablePath resolvedSource, resolvedTarget;
        if (!comparablePath(item.source, &resolvedSource) || !comparablePath(target, &resolvedTarget)) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: source or destination could not be resolved safely through filesystem aliases; the operation was rejected.").arg(item.source));
            continue;
        }
        if (pathIsSame(target, item.source)) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: source and destination resolve to the same filesystem location; the operation was rejected.").arg(item.source));
            continue;
        }
        QString resolution = item.resolution;
        if (QFileInfo::exists(target)) {
            if (resolution == QStringLiteral("skip")) {
                ++result.skipped;
                continue;
            }
            if (resolution == QStringLiteral("rename")) {
                target = availableRename(target);
                if (target.isEmpty()) {
                    ++result.failed;
                    result.details.append(QStringLiteral("%1: could not find an unused destination name.").arg(item.source));
                    continue;
                }
            } else if (resolution != QStringLiteral("replace")) {
                ++result.failed;
                result.details.append(QStringLiteral("%1: an existing destination requires skip, rename, or explicit replacement.").arg(item.source));
                continue;
            }
        }
        const bool replace = resolution == QStringLiteral("replace");
        QString error;
        if (item.directory && rejectUnsafeFolderDestination(item.source, target, &error)) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: %2").arg(item.source, error));
            continue;
        }
        if (!comparablePath(item.source, &resolvedSource) || !comparablePath(target, &resolvedTarget)) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: source or destination could not be resolved safely before staging; the operation was rejected.").arg(item.source));
            continue;
        }
        MoveSnapshot snapshot;
        if (move && !snapshot.acquire(item.source, item.directory, &error, control.get())) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: %2").arg(item.source, error));
            continue;
        }
        const bool copied = item.directory
            ? copyDirectorySafely(item.source, target, replace, &error, control.get(), move ? &snapshot : nullptr)
            : copyFileSafely(item.source, target, replace, &error, control.get(), move ? snapshot.entries.first().get() : nullptr);
        if (!copied) {
            if (control->cancel.load()) { result.cancelled = true; result.details.append(QStringLiteral("Cancelled; uncommitted source files were preserved.")); break; }
            ++result.failed;
            result.details.append(QStringLiteral("%1: %2").arg(item.source, error));
            continue;
        }
        if (move && control->cancel.load()) {
            result.cancelled = true;
            result.details.append(QStringLiteral("%1: copy completed at %2; move cancelled and source preserved.").arg(item.source, target));
            break;
        }
        if (move && (item.directory ? rejectUnsafeFolderDestination(item.source, target, &error)
                                    : pathIsSame(item.source, target))) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: %2").arg(item.source,
                error.isEmpty() ? QStringLiteral("source and destination resolve to the same filesystem location; the source was preserved.") : error));
            continue;
        }
        if (move && !snapshot.removeSources(&error, control.get())) {
            ++result.failed;
            result.details.append(QStringLiteral("%1: destination copy at %2. %3").arg(item.source, target, error));
            continue;
        }
        if (move)
            result.movedPaths.append(qMakePair(item.id, target));
        ++result.succeeded;
    }
    result.cancelled |= control->cancel.load();
    return result;
}
}
