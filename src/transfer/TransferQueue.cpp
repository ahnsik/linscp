#include "transfer/TransferQueue.h"

#include "transfer/TransferWorker.h"

#include <QThread>

TransferQueue::TransferQueue(const SessionConfig &cfg, Prompter *prompter, QObject *parent)
    : QObject(parent), m_cfg(cfg), m_prompter(prompter)
{
}

TransferQueue::~TransferQueue()
{
    if (!m_thread)
        return;
    if (m_worker)
        m_worker->cancelCurrent();
    m_thread->quit();
    if (!m_thread->wait(5000)) {
        QThread *t = m_thread;
        QObject::connect(t, &QThread::finished, t, &QObject::deleteLater);
        return;
    }
    delete m_thread;
}

void TransferQueue::ensureWorker()
{
    if (m_worker)
        return;
    m_thread = new QThread;
    m_thread->setObjectName(QStringLiteral("sftp-transfer"));
    m_worker = new TransferWorker(m_cfg, m_prompter);
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &TransferWorker::progress, this,
            [this](int id, quint64 done, quint64 total, const QString &file) {
                if (!m_active || id != m_current.id)
                    return;
                m_done = done;
                m_total = total;
                m_currentFile = file;
                const qint64 ms = m_speedTimer.isValid() ? m_speedTimer.elapsed() : 0;
                if (ms >= 400) {
                    const double inst = (done >= m_lastDone ? double(done - m_lastDone) : 0.0) * 1000.0 / double(ms);
                    m_speed = m_speed <= 0 ? inst : m_speed * 0.6 + inst * 0.4;
                    m_lastDone = done;
                    m_speedTimer.restart();
                }
                Q_EMIT changed();
            });
    connect(m_worker, &TransferWorker::finished, this, [this](int id, const QString &error) {
        if (!m_active || id != m_current.id)
            return;
        const TransferJob job = m_current;
        m_active = false;
        if (!error.isEmpty())
            m_lastError = QStringLiteral("%1: %2").arg(job.name, error);
        Q_EMIT jobFinished(job, error);
        startNext();
        Q_EMIT changed();
    });
    m_thread->start();
}

int TransferQueue::enqueue(TransferJob job)
{
    job.id = m_nextId++;
    m_pending << job;
    if (!m_active)
        startNext();
    Q_EMIT changed();
    return job.id;
}

void TransferQueue::startNext()
{
    if (m_active || m_pending.isEmpty())
        return;
    ensureWorker();
    m_current = m_pending.takeFirst();
    m_active = true;
    m_done = 0;
    m_total = m_current.size;
    m_lastDone = 0;
    m_speed = 0;
    m_currentFile = m_current.name;
    m_speedTimer.restart();
    m_worker->setPaused(m_paused);
    const TransferJob job = m_current;
    TransferWorker *w = m_worker;
    QMetaObject::invokeMethod(w, [w, job] { w->run(job); }, Qt::QueuedConnection);
}

void TransferQueue::setPaused(bool paused)
{
    m_paused = paused;
    if (m_worker)
        m_worker->setPaused(paused);
    if (!paused)
        m_speedTimer.restart();
    Q_EMIT changed();
}

void TransferQueue::cancelCurrent()
{
    if (m_active && m_worker)
        m_worker->cancelCurrent();
}

void TransferQueue::clearPending()
{
    m_pending.clear();
    Q_EMIT changed();
}
