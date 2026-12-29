#include "fs/FileListModel.h"

#include "core/FileUtil.h"

#include <QBrush>
#include <QDir>
#include <QMimeData>
#include <QPalette>
#include <QSet>

FileListModel::FileListModel(QString paneId, QObject *parent)
    : QAbstractTableModel(parent), m_paneId(std::move(paneId))
{
}

void FileListModel::setEntries(const QString &path, const FileEntryList &entries, bool withParent, bool localUrls)
{
    beginResetModel();
    m_path = path;
    m_localUrls = localUrls;
    m_entries.clear();
    m_entries.reserve(entries.size() + 1);
    if (withParent) {
        FileEntry up;
        up.name = QStringLiteral("..");
        up.isDir = true;
        m_entries << up;
    }
    m_entries += entries;
    endResetModel();
}

int FileListModel::rowOfName(const QString &name) const
{
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries.at(i).name == name)
            return i;
    return -1;
}

int FileListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

int FileListModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant FileListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return {};
    const FileEntry &e = m_entries.at(index.row());
    const int col = index.column();

    switch (role) {
    case Qt::DisplayRole:
        if (e.isParent())
            return col == Name ? e.name : QString();
        switch (col) {
        case Name:        return e.name;
        case Size:        return e.isDir ? QString() : FileUtil::humanSize(e.size);
        case Type:        return FileUtil::typeName(e);
        case Modified:    return FileUtil::formatTime(e.mtime);
        case Accessed:    return FileUtil::formatTime(e.atime);
        case Permissions: return FileUtil::permString(e.mode, e.isDir, e.isLink);
        case Owner:       return e.group.isEmpty() || e.group == e.owner ? e.owner : e.owner + QLatin1Char(':') + e.group;
        }
        break;
    case Qt::DecorationRole:
        if (col == Name)
            return FileUtil::fileIcon(e);
        break;
    case Qt::TextAlignmentRole:
        if (col == Size)
            return int(Qt::AlignRight | Qt::AlignVCenter);
        break;
    case Qt::ForegroundRole:
        if (e.isHidden())
            return QBrush(QPalette().color(QPalette::Disabled, QPalette::Text));
        break;
    case Qt::ToolTipRole:
        if (e.isParent())
            return QStringLiteral("상위 디렉터리");
        return QStringLiteral("%1\n%2%3\n수정: %4\n권한: %5 (%6)\n소유자: %7%8")
            .arg(e.name, FileUtil::typeName(e),
                 e.isDir ? QString() : QStringLiteral(" · ") + FileUtil::humanSize(e.size),
                 FileUtil::formatTime(e.mtime), FileUtil::permString(e.mode, e.isDir, e.isLink),
                 FileUtil::octalString(e.mode), e.owner,
                 e.linkTarget.isEmpty() ? QString() : QStringLiteral("\n링크 대상: ") + e.linkTarget);
    case SortRole:
        switch (col) {
        case Name:        return e.name.toLower();
        case Size:        return e.size;
        case Type:        return FileUtil::typeName(e);
        case Modified:    return e.mtime;
        case Accessed:    return e.atime;
        case Permissions: return e.mode;
        case Owner:       return e.owner;
        }
        break;
    case EntryNameRole:
        return e.name;
    }
    return {};
}

QVariant FileListModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal || role != Qt::DisplayRole)
        return QAbstractTableModel::headerData(section, o, role);
    switch (section) {
    case Name:        return QStringLiteral("이름");
    case Size:        return QStringLiteral("크기");
    case Type:        return QStringLiteral("유형");
    case Modified:    return QStringLiteral("수정 시간");
    case Accessed:    return QStringLiteral("액세스 시간");
    case Permissions: return QStringLiteral("권한");
    case Owner:       return QStringLiteral("소유자");
    }
    return {};
}

Qt::ItemFlags FileListModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::ItemIsDropEnabled;
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    const FileEntry &e = m_entries.at(index.row());
    if (!e.isParent())
        f |= Qt::ItemIsDragEnabled;
    if (e.isDir)
        f |= Qt::ItemIsDropEnabled;
    return f;
}

QStringList FileListModel::mimeTypes() const
{
    return {QString::fromLatin1(kMimeType), QStringLiteral("text/uri-list")};
}

QMimeData *FileListModel::mimeData(const QModelIndexList &indexes) const
{
    QSet<int> rows;
    QStringList names;
    QList<QUrl> urls;
    for (const QModelIndex &i : indexes) {
        if (rows.contains(i.row()))
            continue;
        rows.insert(i.row());
        const FileEntry &e = m_entries.at(i.row());
        if (e.isParent())
            continue;
        names << e.name;
        if (m_localUrls)
            urls << QUrl::fromLocalFile(QDir::cleanPath(m_path + QLatin1Char('/') + e.name));
    }
    auto *md = new QMimeData;
    md->setData(QString::fromLatin1(kMimeType), (m_paneId + QLatin1Char('\n') + names.join(QLatin1Char('\n'))).toUtf8());
    if (!urls.isEmpty())
        md->setUrls(urls);
    return md;
}

Qt::DropActions FileListModel::supportedDropActions() const
{
    return Qt::CopyAction;
}

Qt::DropActions FileListModel::supportedDragActions() const
{
    return Qt::CopyAction;
}

bool FileListModel::canDropMimeData(const QMimeData *data, Qt::DropAction, int, int, const QModelIndex &) const
{
    if (data->hasFormat(QString::fromLatin1(kMimeType))) {
        const QString src = QString::fromUtf8(data->data(QString::fromLatin1(kMimeType))).section(QLatin1Char('\n'), 0, 0);
        return src != m_paneId;
    }
    return data->hasUrls();
}

bool FileListModel::dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column, const QModelIndex &parent)
{
    if (!canDropMimeData(data, action, row, column, parent))
        return false;
    if (data->hasFormat(QString::fromLatin1(kMimeType))) {
        QStringList lines = QString::fromUtf8(data->data(QString::fromLatin1(kMimeType))).split(QLatin1Char('\n'));
        const QString src = lines.takeFirst();
        lines.removeAll(QString());
        Q_EMIT itemsDropped(src, lines, {});
        return true;
    }
    QList<QUrl> local;
    for (const QUrl &u : data->urls())
        if (u.isLocalFile())
            local << u;
    if (local.isEmpty())
        return false;
    Q_EMIT itemsDropped(QString(), {}, local);
    return true;
}

// ---------------------------------------------------------------------------

void FileSortProxy::setShowHidden(bool on)
{
    m_showHidden = on;
    invalidateFilter();
}

void FileSortProxy::setNameFilter(const QString &pattern)
{
    m_filter = pattern.trimmed();
    if (m_filter.contains(QLatin1Char('*')) || m_filter.contains(QLatin1Char('?')))
        m_regex = QRegularExpression(QRegularExpression::wildcardToRegularExpression(m_filter),
                                     QRegularExpression::CaseInsensitiveOption);
    else
        m_regex = QRegularExpression();
    invalidateFilter();
}

bool FileSortProxy::lessThan(const QModelIndex &l, const QModelIndex &r) const
{
    auto *m = static_cast<FileListModel *>(sourceModel());
    const FileEntry &a = m->entry(l.row());
    const FileEntry &b = m->entry(r.row());
    const bool asc = sortOrder() == Qt::AscendingOrder;
    // ".." and folders stay on top regardless of the sort direction.
    if (a.isParent() != b.isParent())
        return a.isParent() == asc;
    if (a.isDir != b.isDir)
        return a.isDir == asc;
    const QVariant va = l.data(FileListModel::SortRole), vb = r.data(FileListModel::SortRole);
    if (va == vb)
        return QString::localeAwareCompare(a.name, b.name) < 0;
    switch (l.column()) {
    case FileListModel::Size:
    case FileListModel::Permissions:
        return va.toULongLong() < vb.toULongLong();
    case FileListModel::Modified:
    case FileListModel::Accessed:
        return va.toDateTime() < vb.toDateTime();
    default:
        return QString::localeAwareCompare(va.toString(), vb.toString()) < 0;
    }
}

bool FileSortProxy::filterAcceptsRow(int row, const QModelIndex &) const
{
    auto *m = static_cast<FileListModel *>(sourceModel());
    const FileEntry &e = m->entry(row);
    if (e.isParent())
        return m_filter.isEmpty();
    if (!m_showHidden && e.isHidden())
        return false;
    if (m_filter.isEmpty())
        return true;
    if (m_regex.isValid() && !m_regex.pattern().isEmpty())
        return m_regex.match(e.name).hasMatch();
    return e.name.contains(m_filter, Qt::CaseInsensitive);
}
