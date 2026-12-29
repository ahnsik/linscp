#pragma once

#include "core/FileEntry.h"

#include <QAbstractTableModel>
#include <QRegularExpression>
#include <QSortFilterProxyModel>
#include <QUrl>

// Table of directory entries shown by the details / icon views of a pane.
class FileListModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Size, Type, Modified, Accessed, Permissions, Owner, ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1, EntryNameRole };

    static constexpr const char *kMimeType = "application/x-linscp-items";

    explicit FileListModel(QString paneId, QObject *parent = nullptr);

    void setEntries(const QString &path, const FileEntryList &entries, bool withParent, bool localUrls);
    const FileEntry &entry(int row) const { return m_entries.at(row); }
    const FileEntryList &entries() const { return m_entries; }
    QString path() const { return m_path; }
    int rowOfName(const QString &name) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    Qt::DropActions supportedDropActions() const override;
    Qt::DropActions supportedDragActions() const override;
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column, const QModelIndex &parent) const override;
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column, const QModelIndex &parent) override;

Q_SIGNALS:
    // Items dragged from the other pane (sourcePaneId + names) or local files from the OS (urls).
    void itemsDropped(const QString &sourcePaneId, const QStringList &names, const QList<QUrl> &urls);

private:
    QString       m_paneId;
    QString       m_path;
    FileEntryList m_entries;
    bool          m_localUrls = false;
};

// Sorting (".." first, folders before files) and name / hidden filtering.
class FileSortProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    void setShowHidden(bool on);
    bool showHidden() const { return m_showHidden; }
    void setNameFilter(const QString &pattern);   // substring, or wildcard when it contains * or ?

protected:
    bool lessThan(const QModelIndex &l, const QModelIndex &r) const override;
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;

private:
    bool               m_showHidden = true;
    QString            m_filter;
    QRegularExpression m_regex;
};
