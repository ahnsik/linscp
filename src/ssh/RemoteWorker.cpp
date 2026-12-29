#include "ssh/RemoteWorker.h"

#include "core/PosixPath.h"
#include "ssh/RemoteOps.h"
#include "ssh/SshConnection.h"

#include <QDateTime>
#include <QTimer>

RemoteWorker::RemoteWorker(const SessionConfig &cfg, Prompter *prompter)
    : m_cfg(cfg), m_prompter(prompter)
{
}

RemoteWorker::~RemoteWorker() = default;

void RemoteWorker::start()
{
    m_conn = std::make_unique<SshConnection>(m_cfg, m_prompter);
    QString err;
    if (!m_conn->open(&err)) {
        m_conn.reset();
        Q_EMIT connectFailed(err);
        return;
    }
    m_ops = std::make_unique<RemoteOps>(m_conn.get());
    if (!m_ops->init(&err)) {
        m_ops.reset();
        m_conn.reset();
        Q_EMIT connectFailed(err);
        return;
    }
    m_cfg = m_conn->config();   // carries the password / passphrase the user typed
    m_home = m_ops->homeDir(nullptr);

    if (!m_keepalive) {
        m_keepalive = new QTimer(this);
        m_keepalive->setInterval(20000);
        connect(m_keepalive, &QTimer::timeout, this, [this] {
            if (m_conn && m_conn->isOpen()) {
                int next = 0;
                if (libssh2_keepalive_send(m_conn->session(), &next) != 0)
                    checkBroken();
            }
        });
    }
    m_keepalive->start();

    const QString info = QStringLiteral("%1 · %2 · %3 · 호스트 키 %4 %5")
                             .arg(m_cfg.protocolName() == QLatin1String("SCP") ? QStringLiteral("SCP") : QStringLiteral("SFTP-3"),
                                  m_conn->serverBanner(), m_conn->cipher(), m_conn->hostKeyType(), m_conn->fingerprint());
    Q_EMIT connected(m_cfg, m_home, info);
}

void RemoteWorker::shutdown()
{
    if (m_keepalive)
        m_keepalive->stop();
    m_ops.reset();
    m_conn.reset();
}

bool RemoteWorker::ready(QString *err)
{
    if (m_conn && m_conn->isOpen() && m_ops)
        return true;
    if (err) *err = QStringLiteral("서버에 연결되어 있지 않습니다.");
    return false;
}

void RemoteWorker::checkBroken()
{
    if (m_conn && m_conn->socketBroken()) {
        const QString e = m_conn->lastError();
        shutdown();
        Q_EMIT connectionLost(e);
    }
}

void RemoteWorker::list(const QString &path, quint64 reqId)
{
    QString err;
    FileEntryList entries;
    if (ready(&err) && m_ops->list(path, &entries, &err)) {
        Q_EMIT listed(path, entries, reqId);
        return;
    }
    Q_EMIT listFailed(path, err, reqId);
    checkBroken();
}

void RemoteWorker::mkdir(const QString &path)
{
    QString err;
    if (ready(&err))
        m_ops->mkdir(path, &err);
    Q_EMIT opFinished(PosixPath::parent(path), err);
    checkBroken();
}

void RemoteWorker::touch(const QString &path)
{
    QString err;
    if (ready(&err))
        m_ops->touch(path, &err);
    Q_EMIT opFinished(PosixPath::parent(path), err);
    checkBroken();
}

void RemoteWorker::rename(const QString &from, const QString &to)
{
    QString err;
    if (ready(&err))
        m_ops->rename(from, to, &err);
    Q_EMIT opFinished(PosixPath::parent(from), err);
    checkBroken();
}

void RemoteWorker::remove(const QStringList &paths)
{
    QString err;
    if (ready(&err)) {
        for (const QString &p : paths)
            if (!m_ops->removeRecursive(p, &err))
                break;
    }
    Q_EMIT opFinished(paths.isEmpty() ? QString() : PosixPath::parent(paths.first()), err);
    checkBroken();
}

// Moves files into the FreeDesktop trash of the remote user (~/.local/share/Trash).
void RemoteWorker::trash(const QStringList &paths)
{
    QString err;
    if (ready(&err)) {
        const QString base  = PosixPath::join(m_home, QStringLiteral(".local/share/Trash"));
        const QString files = PosixPath::join(base, QStringLiteral("files"));
        const QString info  = PosixPath::join(base, QStringLiteral("info"));
        if (m_ops->mkdirs(files, &err) && m_ops->mkdirs(info, &err)) {
            for (const QString &p : paths) {
                QString name = PosixPath::baseName(p);
                FileEntry probe;
                if (m_ops->stat(PosixPath::join(files, name), &probe, nullptr))
                    name += QStringLiteral(".%1").arg(QDateTime::currentSecsSinceEpoch());
                if (!m_ops->rename(p, PosixPath::join(files, name), &err))
                    break;
                const QByteArray meta = QStringLiteral("[Trash Info]\nPath=%1\nDeletionDate=%2\n")
                                            .arg(p, QDateTime::currentDateTime().toString(Qt::ISODate)).toUtf8();
                m_ops->writeFile(PosixPath::join(info, name + QStringLiteral(".trashinfo")), meta, 0600, nullptr);
            }
        }
    }
    Q_EMIT opFinished(paths.isEmpty() ? QString() : PosixPath::parent(paths.first()), err);
    checkBroken();
}

void RemoteWorker::chmod(const QStringList &paths, quint32 mode, bool recursive)
{
    QString err;
    if (ready(&err)) {
        for (const QString &p : paths)
            if (!m_ops->chmod(p, mode, recursive, &err))
                break;
    }
    Q_EMIT opFinished(paths.isEmpty() ? QString() : PosixPath::parent(paths.first()), err);
    checkBroken();
}

void RemoteWorker::readFile(const QString &path, qint64 maxBytes, int purpose)
{
    QString err;
    QByteArray data;
    if (ready(&err))
        m_ops->readFile(path, &data, maxBytes, &err);
    Q_EMIT fileRead(path, data, purpose, err);
    checkBroken();
}

void RemoteWorker::writeFile(const QString &path, const QByteArray &data)
{
    QString err;
    if (ready(&err)) {
        quint32 mode = 0644;
        FileEntry e;
        if (m_ops->stat(path, &e, nullptr) && e.mode)
            mode = e.mode;
        m_ops->writeFile(path, data, mode, &err);
    }
    Q_EMIT opFinished(PosixPath::parent(path), err);
    checkBroken();
}
