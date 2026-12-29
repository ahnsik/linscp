#pragma once

#include "core/FileEntry.h"
#include "ssh/SshConnection.h"

#include <libssh2_sftp.h>

#include <functional>

class QIODevice;

// File-system operations on a remote host over an open SshConnection.
// SFTP uses the SFTP subsystem; SCP uses exec'd shell commands for metadata
// and the SCP protocol for file contents. Same threading rules as SshConnection.
class RemoteOps {
public:
    explicit RemoteOps(SshConnection *conn);
    ~RemoteOps();

    RemoteOps(const RemoteOps &) = delete;
    RemoteOps &operator=(const RemoteOps &) = delete;

    bool init(QString *err);
    bool isScp() const { return m_scp; }

    QString homeDir(QString *err);
    bool list(const QString &path, FileEntryList *out, QString *err);
    bool stat(const QString &path, FileEntry *out, QString *err);
    bool mkdir(const QString &path, QString *err);
    bool mkdirs(const QString &path, QString *err);          // like mkdir -p
    bool touch(const QString &path, QString *err);
    bool rename(const QString &from, const QString &to, QString *err);
    bool removeRecursive(const QString &path, QString *err);
    bool chmod(const QString &path, quint32 mode, bool recursive, QString *err);
    bool setMTime(const QString &path, const QDateTime &mtime, QString *err);

    bool readFile(const QString &path, QByteArray *data, qint64 maxBytes, QString *err);
    bool writeFile(const QString &path, const QByteArray &data, quint32 mode, QString *err);

    // Streaming transfers. progress(delta) returns false to cancel.
    using Progress = std::function<bool(quint64 delta)>;
    bool download(const QString &remote, QIODevice *dst, const Progress &progress, QString *err);
    bool upload(QIODevice *src, quint64 size, const QString &remote, quint32 mode, const Progress &progress, QString *err);

    SshConnection *connection() const { return m_conn; }

private:
    QString sftpError(const QString &op, const QString &path) const;
    bool listScp(const QString &path, FileEntryList *out, QString *err);
    bool runChecked(const QString &cmd, QString *err, QByteArray *out = nullptr);

    SshConnection *m_conn;
    LIBSSH2_SFTP  *m_sftp = nullptr;
    bool           m_scp  = false;
};
