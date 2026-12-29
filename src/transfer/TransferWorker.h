#pragma once

#include "core/SiteStore.h"
#include "ssh/Prompter.h"
#include "transfer/TransferTypes.h"

#include <QElapsedTimer>
#include <QObject>

#include <atomic>
#include <memory>

class SshConnection;
class RemoteOps;

// Runs transfer jobs one at a time on a dedicated connection, in its own thread,
// so browsing the remote side stays responsive during large transfers.
class TransferWorker : public QObject {
    Q_OBJECT
public:
    TransferWorker(const SessionConfig &cfg, Prompter *prompter);
    ~TransferWorker() override;

    void run(const TransferJob &job);        // worker thread
    void shutdown();                          // worker thread

    // Thread-safe controls.
    void setPaused(bool p) { m_paused = p; }
    void cancelCurrent() { m_cancel = true; }

Q_SIGNALS:
    void progress(int id, quint64 done, quint64 total, const QString &currentFile);
    void finished(int id, const QString &error);

private:
    bool ensureConnected(QString *err);
    bool tick(quint64 delta);                       // progress callback: pause / cancel / emit
    bool uploadOne(const QString &local, const QString &remote, QString *err);
    bool downloadOne(const QString &remote, const QString &local, quint64 size, const QDateTime &mtime, QString *err);
    bool uploadDir(const QString &local, const QString &remote, QString *err);
    bool downloadDir(const QString &remote, const QString &local, QString *err);

    SessionConfig                  m_cfg;
    Prompter                      *m_prompter;
    std::unique_ptr<SshConnection> m_conn;
    std::unique_ptr<RemoteOps>     m_ops;

    std::atomic<bool> m_paused{false};
    std::atomic<bool> m_cancel{false};
    int               m_jobId = 0;
    quint64           m_done = 0;
    quint64           m_total = 0;
    QString           m_currentFile;
    QElapsedTimer     m_emitTimer;
};
