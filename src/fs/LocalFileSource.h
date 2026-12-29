#pragma once

#include "fs/FileSource.h"

// The local machine. On Windows the pseudo path "/" lists the drives.
class LocalFileSource : public FileSource {
    Q_OBJECT
public:
    using FileSource::FileSource;

    bool    isRemote() const override { return false; }
    QString homePath() const override;
    QString rootPath() const override { return QStringLiteral("/"); }
    QString joinPath(const QString &dir, const QString &name) const override;
    QString parentPath(const QString &path) const override;
    QString normalizePath(const QString &path, const QString &base) const override;

    void list(const QString &path) override;
    void mkdir(const QString &path) override;
    void touch(const QString &path) override;
    void rename(const QString &from, const QString &to) override;
    void remove(const QStringList &paths, bool toTrash) override;
    void chmod(const QStringList &paths, quint32 mode, bool recursive) override;
    void readFile(const QString &path, qint64 maxBytes, int purpose) override;
    void writeFile(const QString &path, const QByteArray &data) override;

    static FileEntry entryFromPath(const QString &path);
};
