#include "fs/RemoteFileSource.h"

#include "core/PosixPath.h"
#include "ssh/RemoteWorker.h"

#include <QThread>

RemoteFileSource::RemoteFileSource(const SessionConfig &cfg, Prompter *prompter, QObject *parent)
    : FileSource(parent), m_cfg(cfg)
{
    m_thread = new QThread;
    m_thread->setObjectName(QStringLiteral("sftp-browse"));
    m_worker = new RemoteWorker(cfg, prompter);
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &RemoteWorker::connected, this,
            [this](const SessionConfig &resolved, const QString &home, const QString &info) {
                m_cfg = resolved;
                m_home = home;
                m_serverInfo = info;
                m_connected = true;
                Q_EMIT connected();
            });
    connect(m_worker, &RemoteWorker::connectFailed, this, [this](const QString &e) {
        m_connected = false;
        Q_EMIT connectFailed(e);
    });
    connect(m_worker, &RemoteWorker::connectionLost, this, [this](const QString &e) {
        m_connected = false;
        Q_EMIT connectionLost(e);
    });
    connect(m_worker, &RemoteWorker::listed, this,
            [this](const QString &path, const FileEntryList &entries, quint64) { Q_EMIT listed(path, entries); });
    connect(m_worker, &RemoteWorker::listFailed, this,
            [this](const QString &path, const QString &err, quint64) { Q_EMIT listFailed(path, err); });
    connect(m_worker, &RemoteWorker::opFinished, this, &FileSource::opFinished);
    connect(m_worker, &RemoteWorker::fileRead, this, &FileSource::fileRead);

    m_thread->start();
}

RemoteFileSource::~RemoteFileSource()
{
    m_thread->quit();
    if (!m_thread->wait(5000)) {
        // A blocking network call is still running; let the thread finish on its own.
        QThread *t = m_thread;
        QObject::connect(t, &QThread::finished, t, &QObject::deleteLater);
        return;
    }
    delete m_thread;
}

template <typename F>
void RemoteFileSource::post(F &&f)
{
    QMetaObject::invokeMethod(m_worker, std::forward<F>(f), Qt::QueuedConnection);
}

void RemoteFileSource::connectToHost()
{
    post([w = m_worker] { w->start(); });
}

QString RemoteFileSource::joinPath(const QString &dir, const QString &name) const
{
    return PosixPath::join(dir, name);
}

QString RemoteFileSource::parentPath(const QString &path) const
{
    return PosixPath::parent(path);
}

QString RemoteFileSource::normalizePath(const QString &path, const QString &base) const
{
    QString p = path.trimmed();
    if (p.startsWith(QLatin1Char('~')))
        p = m_home + p.mid(1);
    if (!p.startsWith(QLatin1Char('/')))
        p = PosixPath::join(base, p);
    return PosixPath::normalize(p);
}

void RemoteFileSource::list(const QString &path)
{
    const quint64 id = ++m_reqId;
    post([w = m_worker, path, id] { w->list(path, id); });
}

void RemoteFileSource::mkdir(const QString &path)
{
    post([w = m_worker, path] { w->mkdir(path); });
}

void RemoteFileSource::touch(const QString &path)
{
    post([w = m_worker, path] { w->touch(path); });
}

void RemoteFileSource::rename(const QString &from, const QString &to)
{
    post([w = m_worker, from, to] { w->rename(from, to); });
}

void RemoteFileSource::remove(const QStringList &paths, bool toTrash)
{
    if (toTrash)
        post([w = m_worker, paths] { w->trash(paths); });
    else
        post([w = m_worker, paths] { w->remove(paths); });
}

void RemoteFileSource::chmod(const QStringList &paths, quint32 mode, bool recursive)
{
    post([w = m_worker, paths, mode, recursive] { w->chmod(paths, mode, recursive); });
}

void RemoteFileSource::readFile(const QString &path, qint64 maxBytes, int purpose)
{
    post([w = m_worker, path, maxBytes, purpose] { w->readFile(path, maxBytes, purpose); });
}

void RemoteFileSource::writeFile(const QString &path, const QByteArray &data)
{
    post([w = m_worker, path, data] { w->writeFile(path, data); });
}
