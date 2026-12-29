#pragma once

#include "core/FileEntry.h"
#include "core/SiteStore.h"
#include "ssh/Prompter.h"

#include <QObject>
#include <QStringList>

#include <memory>

class QTimer;
class SshConnection;
class RemoteOps;

// Lives in its own QThread and owns the "browse" connection of a session.
// All public methods must run in the worker thread: call them through
// QMetaObject::invokeMethod(worker, [=]{ ... }, Qt::QueuedConnection).
class RemoteWorker : public QObject {
    Q_OBJECT
public:
    RemoteWorker(const SessionConfig &cfg, Prompter *prompter);
    ~RemoteWorker() override;

    void start();
    void shutdown();
    void list(const QString &path, quint64 reqId);
    void mkdir(const QString &path);
    void touch(const QString &path);
    void rename(const QString &from, const QString &to);
    void remove(const QStringList &paths);
    void trash(const QStringList &paths);
    void chmod(const QStringList &paths, quint32 mode, bool recursive);
    void readFile(const QString &path, qint64 maxBytes, int purpose);
    void writeFile(const QString &path, const QByteArray &data);

Q_SIGNALS:
    void connected(const SessionConfig &resolved, const QString &home, const QString &serverInfo);
    void connectFailed(const QString &error);
    void connectionLost(const QString &error);
    void listed(const QString &path, const FileEntryList &entries, quint64 reqId);
    void listFailed(const QString &path, const QString &error, quint64 reqId);
    void opFinished(const QString &dirToRefresh, const QString &error);
    void fileRead(const QString &path, const QByteArray &data, int purpose, const QString &error);

private:
    bool ready(QString *err);
    void checkBroken();

    SessionConfig                  m_cfg;
    Prompter                      *m_prompter;
    std::unique_ptr<SshConnection> m_conn;
    std::unique_ptr<RemoteOps>     m_ops;
    QTimer                        *m_keepalive = nullptr;
    QString                        m_home;
};
