#pragma once

#include "core/SiteStore.h"
#include "fs/FileSource.h"

class QThread;
class Prompter;
class RemoteWorker;

// Remote host accessed through a RemoteWorker running in a private thread.
class RemoteFileSource : public FileSource {
    Q_OBJECT
public:
    RemoteFileSource(const SessionConfig &cfg, Prompter *prompter, QObject *parent = nullptr);
    ~RemoteFileSource() override;

    void connectToHost();
    bool isConnected() const { return m_connected; }
    const SessionConfig &config() const { return m_cfg; }
    QString serverInfo() const { return m_serverInfo; }

    bool    isRemote() const override { return true; }
    QString homePath() const override { return m_home; }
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

Q_SIGNALS:
    void connected();
    void connectFailed(const QString &error);
    void connectionLost(const QString &error);

private:
    template <typename F> void post(F &&f);

    SessionConfig m_cfg;
    QThread      *m_thread = nullptr;
    RemoteWorker *m_worker = nullptr;
    QString       m_home = QStringLiteral("/");
    QString       m_serverInfo;
    bool          m_connected = false;
    quint64       m_reqId = 0;
};
