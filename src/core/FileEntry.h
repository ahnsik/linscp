#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVector>

// One item of a directory listing (local or remote).
struct FileEntry {
    QString   name;
    bool      isDir  = false;
    bool      isLink = false;
    quint64   size   = 0;
    QDateTime mtime;
    QDateTime atime;
    quint32   mode   = 0;      // POSIX permission bits (07777)
    QString   owner;
    QString   group;
    QString   linkTarget;

    bool isParent() const { return name == QLatin1String(".."); }
    bool isHidden() const { return name.startsWith(QLatin1Char('.')) && !isParent(); }
};

using FileEntryList = QVector<FileEntry>;

Q_DECLARE_METATYPE(FileEntry)
Q_DECLARE_METATYPE(FileEntryList)
