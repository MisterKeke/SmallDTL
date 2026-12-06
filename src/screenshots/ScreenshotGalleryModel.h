#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QSize>
#include <QStringList>
#include <QVector>
#include <QSortFilterProxyModel>

#include "../storage/ApplicationDatabase.h"

class ScreenshotGalleryModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QAbstractItemModel *recent READ recent CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)

public:
    enum Role {
        FileNameRole = Qt::UserRole + 1,
        PathRole,
        ImageUrlRole,
        ModifiedRole,
        WidthRole,
        HeightRole,
        SizeBytesRole,
        MissingRole,
        ThumbnailUrlRole,
        IdRole,
        TagsRole,
        SourceRole,
        SourceScreenshotIdRole
    };
    Q_ENUM(Role)

    explicit ScreenshotGalleryModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setDirectory(const QString &directory);
    void setManagedPaths(const QStringList &paths);
    void setRecords(const QVector<ScreenshotRecord> &records);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE QString idAt(int row) const;
    QAbstractItemModel *recent() { return &m_recent; }
    bool loading() const { return m_loading; }

signals:
    void countChanged();
    void loadingChanged();

private:
    struct Item {
        QString id;
        QString path;
        QString fileName;
        QDateTime modified;
        qint64 sizeBytes = 0;
        QSize dimensions;
        bool missing = false;
        QStringList tags;
        QString source;
        QString sourceScreenshotId;
    };

    QString m_directory;
    QVector<ScreenshotRecord> m_records;
    QVector<Item> m_items;
    class RecentModel : public QSortFilterProxyModel {
    public:
        explicit RecentModel(QObject *parent) : QSortFilterProxyModel(parent) {}
    protected:
        bool filterAcceptsRow(int row, const QModelIndex &) const override { return row < 4; }
    } m_recent;
    quint64 m_generation = 0;
    bool m_loading = false;
};
