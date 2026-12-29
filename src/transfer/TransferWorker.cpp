#include "transfer/TransferWorker.h"

#include "core/PosixPath.h"
#include "ssh/RemoteOps.h"
#include "ssh/SshConnection.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>

#include <algorithm>

namespace {

quint32 localMode(const QFileInfo &fi)
{
    quint32 m = 0;
    const auto p = fi.permissions();
    if (p & QFileDevice::ReadOwner)  m |= 0400;
    if (p & QFileDevice::WriteOwner) m |= 0200;
    if (p & QFileDevice::ExeOwner)   m |= 0100;
    if (p & QFileDevice::ReadGroup)  m |= 0040;
    if (p & QFileDevice::WriteGroup) m |= 0020;
    if (p & QFileDevice::ExeGroup)   m |= 0010;
    if (p & QFileDevice::ReadOther)  m |= 0004;
    if (p & QFileDevice::WriteOther) m |= 0002;
    if (p & QFileDevice::ExeOther)   m |= 0001;
#ifdef Q_OS_WIN
    m = fi.isDir() ? 0755 : 0644;     // Windows ACLs do not map to POSIX modes
#endif
    return m ? m : 0644;
}

} // namespace

TransferWorker::TransferWorker(const SessionConfig &cfg, Prompter *prompter)
    : m_cfg(cfg), m_prompter(prompter)
{
}

TransferWorker::~TransferWorker() = default;

void TransferWorker::shutdown()
{
    m_ops.reset();
    m_conn.reset();
}

bool TransferWorker::ensureConnected(QString *err)
{
    if (m_conn && m_conn->isOpen() && m_ops)
        return true;
    m_ops.reset();
    m_conn = std::make_unique<SshConnection>(m_cfg, m_prompter);
    if (!m_conn->open(err)) {
        m_conn.reset();
        return false;
    }
    m_cfg = m_conn->config();
    m_ops = std::make_unique<RemoteOps>(m_conn.get());
    if (!m_ops->init(err)) {
        m_ops.reset();
        m_conn.reset();
        return false;
    }
    return true;
}

bool TransferWorker::tick(quint64 delta)
{
    m_done += delta;
    while (m_paused && !m_cancel)
        QThread::msleep(100);
    if (m_cancel)
        return false;
    if (!m_emitTimer.isValid() || m_emitTimer.elapsed() >= 120) {
        m_emitTimer.restart();
        Q_EMIT progress(m_jobId, m_done, m_total, m_currentFile);
    }
    return true;
}

void TransferWorker::run(const TransferJob &job)
{
    m_jobId = job.id;
    m_cancel = false;
    m_done = 0;
    m_total = job.size;
    m_currentFile = job.name;
    m_emitTimer.invalidate();

    QString err;
    bool ok = ensureConnected(&err);
    if (ok) {
        Q_EMIT progress(job.id, 0, m_total, m_currentFile);
        if (job.upload)
            ok = job.isDir ? uploadDir(job.localPath, job.remotePath, &err)
                           : uploadOne(job.localPath, job.remotePath, &err);
        else
            ok = job.isDir ? downloadDir(job.remotePath, job.localPath, &err)
                           : downloadOne(job.remotePath, job.localPath, job.size, {}, &err);
    }
    if (!ok && m_cancel)
        err = QStringLiteral("취소되었습니다.");
    if (!ok && err.isEmpty())
        err = QStringLiteral("알 수 없는 오류");
    if (!ok && m_conn && m_conn->socketBroken())
        shutdown();   // reconnect on the next job
    Q_EMIT progress(job.id, m_done, std::max(m_total, m_done), m_currentFile);
    Q_EMIT finished(job.id, ok ? QString() : err);
}

bool TransferWorker::uploadOne(const QString &local, const QString &remote, QString *err)
{
    QFile f(local);
    if (!f.open(QIODevice::ReadOnly)) {
        *err = QStringLiteral("로컬 파일을 열 수 없습니다: %1 (%2)").arg(local, f.errorString());
        return false;
    }
    const QFileInfo fi(local);
    m_currentFile = fi.fileName();
    if (!m_ops->upload(&f, static_cast<quint64>(f.size()), remote, localMode(fi),
                       [this](quint64 d) { return tick(d); }, err))
        return false;
    m_ops->setMTime(remote, fi.lastModified(), nullptr);
    return true;
}

bool TransferWorker::downloadOne(const QString &remote, const QString &local, quint64 size, const QDateTime &mtime, QString *err)
{
    Q_UNUSED(size);
    m_currentFile = PosixPath::baseName(remote);
    QSaveFile f(local);
    f.setDirectWriteFallback(true);
    if (!f.open(QIODevice::WriteOnly)) {
        *err = QStringLiteral("로컬 파일을 만들 수 없습니다: %1 (%2)").arg(local, f.errorString());
        return false;
    }
    if (!m_ops->download(remote, &f, [this](quint64 d) { return tick(d); }, err)) {
        f.cancelWriting();
        return false;
    }
    if (!f.commit()) {
        *err = QStringLiteral("로컬 파일을 저장할 수 없습니다: %1 (%2)").arg(local, f.errorString());
        return false;
    }
    if (mtime.isValid()) {
        QFile t(local);
        if (t.open(QIODevice::ReadWrite))
            t.setFileTime(mtime, QFileDevice::FileModificationTime);
    }
    return true;
}

bool TransferWorker::uploadDir(const QString &local, const QString &remote, QString *err)
{
    // Scan first so the progress bar knows the total size.
    QStringList dirs, files;
    quint64 total = 0;
    QDirIterator it(local, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        const QFileInfo fi = it.fileInfo();
        const QString rel = QDir(local).relativeFilePath(p);
        if (fi.isDir()) {
            if (!fi.isSymLink())
                dirs << rel;
        } else {
            files << rel;
            total += static_cast<quint64>(fi.size());
        }
        if (m_cancel)
            return false;
    }
    m_total = total;
    if (!m_ops->mkdirs(remote, err))
        return false;
    std::sort(dirs.begin(), dirs.end());
    for (const QString &d : dirs)
        if (!m_ops->mkdirs(PosixPath::join(remote, d), err))
            return false;
    for (const QString &f : files) {
        if (!uploadOne(QDir(local).filePath(f), PosixPath::join(remote, f), err))
            return false;
    }
    return true;
}

bool TransferWorker::downloadDir(const QString &remote, const QString &local, QString *err)
{
    struct Item { QString rel; quint64 size; QDateTime mtime; };
    QVector<Item> files;
    QStringList dirs;
    quint64 total = 0;
    QStringList stack{QString()};
    while (!stack.isEmpty()) {
        const QString rel = stack.takeLast();
        FileEntryList entries;
        if (!m_ops->list(rel.isEmpty() ? remote : PosixPath::join(remote, rel), &entries, err))
            return false;
        for (const FileEntry &e : entries) {
            const QString r = rel.isEmpty() ? e.name : rel + QLatin1Char('/') + e.name;
            if (e.isDir) {
                if (e.isLink)
                    continue;      // do not follow directory links (loops)
                dirs << r;
                stack << r;
            } else {
                files.push_back({r, e.size, e.mtime});
                total += e.size;
            }
        }
        if (m_cancel)
            return false;
    }
    m_total = total;
    if (!QDir().mkpath(local)) {
        *err = QStringLiteral("로컬 폴더를 만들 수 없습니다: %1").arg(local);
        return false;
    }
    for (const QString &d : dirs)
        QDir(local).mkpath(d);
    for (const Item &f : files)
        if (!downloadOne(PosixPath::join(remote, f.rel), QDir(local).filePath(f.rel), f.size, f.mtime, err))
            return false;
    return true;
}
