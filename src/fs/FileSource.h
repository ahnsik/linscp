#pragma once

#include "core/FileEntry.h"

#include <QObject>
#include <QStringList>

// Abstract file system used by a FilePane. Operations are asynchronous:
// results arrive through the signals (local implementations may emit them
// synchronously from within the call).
class FileSource : public QObject {
    Q_OBJECT
public:
    enum Purpose { Preview = 0, Edit = 1 };

    using QObject::QObject;
    ~FileSource() override = default;

    virtual bool    isRemote() const = 0;
    virtual QString homePath() const = 0;
    virtual QString rootPath() const = 0;
    virtual QString joinPath(const QString &dir, const QString &name) const = 0;
    virtual QString parentPath(const QString &path) const = 0;
    virtual QString normalizePath(const QString &path, const QString &base) const = 0;
    virtual bool    isRoot(const QString &path) const { return path == rootPath(); }

    virtual void list(const QString &path) = 0;
    virtual void mkdir(const QString &path) = 0;
    virtual void touch(const QString &path) = 0;
    virtual void rename(const QString &from, const QString &to) = 0;
    virtual void remove(const QStringList &paths, bool toTrash) = 0;
    virtual void chmod(const QStringList &paths, quint32 mode, bool recursive) = 0;
    virtual void readFile(const QString &path, qint64 maxBytes, int purpose) = 0;
    virtual void writeFile(const QString &path, const QByteArray &data) = 0;

Q_SIGNALS:
    void listed(const QString &path, const FileEntryList &entries);
    void listFailed(const QString &path, const QString &error);
    void opFinished(const QString &dir, const QString &error);
    void fileRead(const QString &path, const QByteArray &data, int purpose, const QString &error);
};
