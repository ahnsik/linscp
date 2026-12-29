#pragma once

#include "core/SiteStore.h"
#include "transfer/TransferTypes.h"

#include <QElapsedTimer>
#include <QList>
#include <QObject>

class QThread;
class Prompter;
class TransferWorker;

// Per-session transfer queue (GUI thread). Jobs run sequentially in a TransferWorker.
class TransferQueue : public QObject {
    Q_OBJECT
public:
    TransferQueue(const SessionConfig &cfg, Prompter *prompter, QObject *parent = nullptr);
    ~TransferQueue() override;

    void setConfig(const SessionConfig &cfg) { m_cfg = cfg; }
    int  enqueue(TransferJob job);

    void setPaused(bool paused);
    bool isPaused() const { return m_paused; }
    void cancelCurrent();
    void clearPending();

    bool               isActive() const { return m_active; }
    const TransferJob &current() const { return m_current; }
    QList<TransferJob> pending() const { return m_pending; }
    quint64            done() const { return m_done; }
    quint64            total() const { return m_total; }
    double             speed() const { return m_speed; }      // bytes per second (smoothed)
    QString            currentFile() const { return m_currentFile; }
    QString            lastError() const { return m_lastError; }

Q_SIGNALS:
    void changed();
    void jobFinished(const TransferJob &job, const QString &error);

private:
    void startNext();
    void ensureWorker();

    SessionConfig      m_cfg;
    Prompter          *m_prompter;
    QThread           *m_thread = nullptr;
    TransferWorker    *m_worker = nullptr;
    QList<TransferJob> m_pending;
    TransferJob        m_current;
    bool               m_active = false;
    bool               m_paused = false;
    int                m_nextId = 1;
    quint64            m_done = 0;
    quint64            m_total = 0;
    double             m_speed = 0;
    quint64            m_lastDone = 0;
    QElapsedTimer      m_speedTimer;
    QString            m_currentFile;
    QString            m_lastError;
};
