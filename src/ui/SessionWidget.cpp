#include "ui/SessionWidget.h"

#include "core/PosixPath.h"
#include "fs/LocalFileSource.h"
#include "fs/RemoteFileSource.h"
#include "term/LocalPty.h"
#include "term/SshShellBackend.h"
#include "term/TerminalPanel.h"
#include "transfer/TransferQueue.h"
#include "ui/FilePane.h"
#include "ui/GuiPrompter.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QSysInfo>
#include <QAbstractItemView>

namespace {

int nextSessionId()
{
    static int id = 0;
    return ++id;
}

QString localShellCd(const QString &path)
{
#ifdef Q_OS_WIN
    QString p = QDir::toNativeSeparators(path);
    p.replace(QLatin1Char('\''), QLatin1String("''"));
    return QStringLiteral("Set-Location -LiteralPath '%1'").arg(p);
#else
    return QStringLiteral("cd ") + PosixPath::shellQuote(path);
#endif
}

} // namespace

SessionWidget::SessionWidget(const SessionConfig &cfg, GuiPrompter *prompter, QWidget *parent)
    : QWidget(parent), m_cfg(cfg), m_prompter(prompter)
{
    const int id = nextSessionId();
    m_local = new LocalFileSource(this);
    m_localPane = new FilePane(m_local, QStringLiteral("local-%1").arg(id), this);
    m_localPane->setHeader(QStringLiteral("computer"), QStringLiteral("로컬"), QSysInfo::machineHostName(),
                           QSysInfo::prettyProductName());
    m_localPane->setBookmarkScope(QStringLiteral("local"));

    createRemote();
    m_remotePane = new FilePane(m_remote, QStringLiteral("remote-%1").arg(id), this);
    m_remotePane->setBookmarkScope(cfg.user + QLatin1Char('@') + cfg.host);

    // ---- terminals
    m_localTerm = new TerminalPanel(QStringLiteral("로컬 터미널"), QStringLiteral("LOCAL"), false, this);
#ifdef Q_OS_WIN
    m_localTerm->setHostText(QStringLiteral("%1 · PowerShell").arg(QSysInfo::machineHostName()));
#else
    m_localTerm->setHostText(QStringLiteral("%1@%2").arg(qEnvironmentVariable("USER"), QSysInfo::machineHostName()));
#endif
    m_localTerm->setFactory([this](QObject *parent) -> TerminalBackend * {
        QString dir = m_localPane->currentPath();
        if (dir.isEmpty() || dir == QLatin1String("/") || !QFileInfo(dir).isDir())
            dir = QDir::homePath();
        return new LocalPty(dir, parent);
    });
    m_localPane->setTerminal(m_localTerm);

    m_remoteTerm = new TerminalPanel(QStringLiteral("SSH 터미널"), QStringLiteral("SSH"), true, this);
    m_remoteTerm->setHostText(QStringLiteral("%1@%2").arg(cfg.user, cfg.host));
    m_remoteTerm->setFactory([this](QObject *parent) -> TerminalBackend * {
        return new SshShellBackend(m_remote->config(), m_prompter, parent);
    });
    m_remotePane->setTerminal(m_remoteTerm);

    connect(m_localTerm, &TerminalPanel::cdHereRequested, this, [this] { cdInTerminal(m_localTerm, m_localPane); });
    connect(m_remoteTerm, &TerminalPanel::cdHereRequested, this, [this] { cdInTerminal(m_remoteTerm, m_remotePane); });

    // ---- layout
    m_split = new QSplitter(Qt::Horizontal, this);
    m_split->addWidget(m_localPane);
    m_split->addWidget(m_remotePane);
    m_split->setChildrenCollapsible(false);
    m_split->setHandleWidth(5);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_split);

    // keep both terminal areas at the same height
    for (FilePane *p : {m_localPane, m_remotePane}) {
        connect(p->verticalSplitter(), &QSplitter::splitterMoved, this, [this, p] {
            if (m_syncingSplit)
                return;
            m_syncingSplit = true;
            FilePane *other = p == m_localPane ? m_remotePane : m_localPane;
            other->verticalSplitter()->setSizes(p->verticalSplitter()->sizes());
            m_syncingSplit = false;
        });
        connect(p, &FilePane::focusedIn, this, &SessionWidget::setActivePane);
    }

    // ---- transfers
    m_queue = new TransferQueue(cfg, prompter, this);
    connect(m_queue, &TransferQueue::jobFinished, this, &SessionWidget::onJobFinished);
    connect(m_queue, &TransferQueue::changed, this, &SessionWidget::stateChanged);

    connect(m_localPane, &FilePane::transferRequested, this, [this](FilePane *, const FileEntryList &e) { upload(e); });
    connect(m_remotePane, &FilePane::transferRequested, this, [this](FilePane *, const FileEntryList &e) { download(e); });
    connect(m_remotePane, &FilePane::dropFromPane, this, [this](const QString &src, const QStringList &names) {
        if (src != m_localPane->paneId())
            return;
        FileEntryList list;
        for (const QString &n : names) {
            bool ok = false;
            const FileEntry e = m_localPane->entryByName(n, &ok);
            if (ok)
                list << e;
        }
        upload(list);
    });
    connect(m_localPane, &FilePane::dropFromPane, this, [this](const QString &src, const QStringList &names) {
        if (src != m_remotePane->paneId())
            return;
        FileEntryList list;
        for (const QString &n : names) {
            bool ok = false;
            const FileEntry e = m_remotePane->entryByName(n, &ok);
            if (ok)
                list << e;
        }
        download(list);
    });
    connect(m_remotePane, &FilePane::localFilesDropped, this, &SessionWidget::uploadUrls);
    connect(m_remotePane, &FilePane::openRemoteRequested, this,
            [this](FilePane *, const FileEntry &e) { download({e}, true); });

    setActivePane(m_localPane);
    m_localPane->navigate(cfg.localDir.isEmpty() ? m_local->homePath() : cfg.localDir, false);
    m_localTerm->start();
}

SessionWidget::~SessionWidget()
{
    if (!m_tempDir.isEmpty())
        QDir(m_tempDir).removeRecursively();
}

void SessionWidget::createRemote()
{
    m_remote = new RemoteFileSource(m_cfg, m_prompter, this);
    connect(m_remote, &RemoteFileSource::connected, this, &SessionWidget::onConnected);
    connect(m_remote, &RemoteFileSource::connectFailed, this, &SessionWidget::onConnectFailed);
    connect(m_remote, &RemoteFileSource::connectionLost, this, &SessionWidget::onConnectionLost);
}

void SessionWidget::connectToHost()
{
    m_remotePane->setHeader(QStringLiteral("server"), m_cfg.displayName(),
                            QStringLiteral("%1@%2:%3").arg(m_cfg.user, m_cfg.host).arg(m_cfg.port), m_cfg.protocolName());
    m_remotePane->setConnecting(QStringLiteral("%1 에 연결하는 중…\n%2@%3:%4")
                                    .arg(m_cfg.displayName(), m_cfg.user, m_cfg.host).arg(m_cfg.port));
    m_remote->connectToHost();
    Q_EMIT stateChanged();
}

void SessionWidget::reconnect()
{
    // Keep the password the user typed (resolved config) for the new connection.
    if (m_remote && m_remote->config().host == m_cfg.host)
        m_cfg = m_remote->config();
    RemoteFileSource *old = m_remote;
    createRemote();
    m_remotePane->setSource(m_remote);
    if (old) {
        disconnect(old, nullptr, this, nullptr);
        old->deleteLater();
    }
    m_connectedAt = QDateTime();
    connectToHost();
}

void SessionWidget::onConnected()
{
    m_connectedAt = QDateTime::currentDateTime();
    const SessionConfig resolved = m_remote->config();
    m_queue->setConfig(resolved);
    m_remotePane->setHeader(QStringLiteral("server"), resolved.displayName(),
                            QStringLiteral("%1@%2:%3").arg(resolved.user, resolved.host).arg(resolved.port),
                            QStringLiteral("%1 · 연결됨").arg(resolved.protocolName()));
    m_remotePane->navigate(resolved.remoteDir.isEmpty() ? m_remote->homePath() : resolved.remoteDir, false);
    if (!m_everConnected || !m_remoteTerm->isStarted())
        m_remoteTerm->start();
    m_everConnected = true;
    Q_EMIT stateChanged();
}

void SessionWidget::onConnectFailed(const QString &error)
{
    m_remotePane->setConnecting(QStringLiteral("연결하지 못했습니다.\n\n%1\n\n[접속서버 → 다시 연결] (Ctrl+Shift+R) 로 재시도하세요.").arg(error));
    m_remotePane->setHeader(QStringLiteral("server"), m_cfg.displayName(),
                            QStringLiteral("%1@%2:%3").arg(m_cfg.user, m_cfg.host).arg(m_cfg.port), QStringLiteral("연결 실패"));
    Q_EMIT stateChanged();
}

void SessionWidget::onConnectionLost(const QString &error)
{
    m_connectedAt = QDateTime();
    m_remotePane->setConnecting(QStringLiteral("서버와의 연결이 끊어졌습니다.\n\n%1\n\n[접속서버 → 다시 연결] (Ctrl+Shift+R) 로 다시 연결하세요.").arg(error));
    m_remotePane->setHeader(QStringLiteral("server"), m_cfg.displayName(),
                            QStringLiteral("%1@%2:%3").arg(m_cfg.user, m_cfg.host).arg(m_cfg.port), QStringLiteral("연결 끊김"));
    Q_EMIT stateChanged();
}

bool SessionWidget::isConnected() const
{
    return m_remote && m_remote->isConnected();
}

QString SessionWidget::title() const
{
    return m_cfg.displayName();
}

QString SessionWidget::serverInfo() const
{
    return m_remote ? m_remote->serverInfo() : QString();
}

SessionConfig SessionWidget::config() const
{
    return m_remote ? m_remote->config() : m_cfg;
}

void SessionWidget::setActivePane(FilePane *pane)
{
    if (m_active == pane)
        return;
    m_active = pane;
    m_localPane->setActive(pane == m_localPane);
    m_remotePane->setActive(pane == m_remotePane);
    Q_EMIT activePaneChanged(pane);
}

void SessionWidget::switchPane()
{
    FilePane *next = m_active == m_localPane ? m_remotePane : m_localPane;
    setActivePane(next);
    next->setFocus();
    if (QWidget *w = next->findChild<QAbstractItemView *>())
        w->setFocus();
}

void SessionWidget::toggleTerminals()
{
    for (FilePane *p : {m_localPane, m_remotePane}) {
        QSplitter *s = p->verticalSplitter();
        const QList<int> sizes = s->sizes();
        if (sizes.size() < 2)
            continue;
        const int total = sizes[0] + sizes[1];
        const bool hidden = sizes[1] <= p->terminal()->headerHeight() + 4;
        s->setSizes(hidden ? QList<int>{total * 2 / 3, total / 3} : QList<int>{total, 0});
    }
}

void SessionWidget::cdInTerminal(TerminalPanel *term, FilePane *pane)
{
    const QString path = pane->currentPath();
    if (path.isEmpty())
        return;
    if (term == m_localTerm) {
        if (path == QLatin1String("/") && !QFileInfo(path).isDir())
            return;
        term->sendCommand(localShellCd(path));
    } else {
        term->sendCommand(QStringLiteral("cd ") + PosixPath::shellQuote(path));
    }
}

// ------------------------------------------------------------------ transfers

void SessionWidget::upload(const FileEntryList &entries)
{
    if (!isConnected()) {
        QMessageBox::information(this, QStringLiteral("업로드"), QStringLiteral("서버에 연결되어 있지 않습니다."));
        return;
    }
    const QString localDir = m_localPane->currentPath();
    const QString remoteDir = m_remotePane->currentPath();
    for (const FileEntry &e : entries) {
        TransferJob job;
        job.upload = true;
        job.name = e.name;
        job.localPath = m_local->joinPath(localDir, e.name);
        job.remotePath = PosixPath::join(remoteDir, e.name);
        job.isDir = e.isDir;
        job.size = e.isDir ? 0 : e.size;
        m_queue->enqueue(job);
    }
}

void SessionWidget::uploadUrls(const QList<QUrl> &urls)
{
    if (!isConnected())
        return;
    const QString remoteDir = m_remotePane->currentPath();
    for (const QUrl &u : urls) {
        if (!u.isLocalFile())
            continue;
        const QFileInfo fi(u.toLocalFile());
        if (!fi.exists())
            continue;
        TransferJob job;
        job.upload = true;
        job.name = fi.fileName();
        job.localPath = fi.absoluteFilePath();
        job.remotePath = PosixPath::join(remoteDir, fi.fileName());
        job.isDir = fi.isDir();
        job.size = fi.isDir() ? 0 : static_cast<quint64>(fi.size());
        m_queue->enqueue(job);
    }
}

void SessionWidget::download(const FileEntryList &entries, bool open)
{
    if (!isConnected())
        return;
    QString localDir = m_localPane->currentPath();
    if (open) {
        if (m_tempDir.isEmpty()) {
            m_tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                        + QStringLiteral("/linscp-%1-%2").arg(QCoreApplication::applicationPid()).arg(reinterpret_cast<quintptr>(this), 0, 16);
            QDir().mkpath(m_tempDir);
        }
        localDir = m_tempDir;
    } else if (localDir.isEmpty() || !QFileInfo(localDir).isDir()) {
        QMessageBox::information(this, QStringLiteral("다운로드"), QStringLiteral("왼쪽 패널에서 내려받을 로컬 폴더를 먼저 여세요."));
        return;
    }
    const QString remoteDir = m_remotePane->currentPath();
    for (const FileEntry &e : entries) {
        TransferJob job;
        job.upload = false;
        job.name = e.name;
        job.localPath = QDir(localDir).filePath(e.name);
        job.remotePath = PosixPath::join(remoteDir, e.name);
        job.isDir = e.isDir;
        job.size = e.isDir ? 0 : e.size;
        job.openWhenDone = open && !e.isDir;
        m_queue->enqueue(job);
    }
}

void SessionWidget::onJobFinished(const TransferJob &job, const QString &error)
{
    if (!error.isEmpty()) {
        if (!error.startsWith(QStringLiteral("취소")))
            QMessageBox::warning(this, job.upload ? QStringLiteral("업로드 실패") : QStringLiteral("다운로드 실패"),
                                 QStringLiteral("%1\n\n%2").arg(job.name, error));
    }
    if (job.upload) {
        if (PosixPath::parent(job.remotePath) == m_remotePane->currentPath())
            m_remotePane->refresh();
    } else {
        if (QFileInfo(job.localPath).absolutePath() == QFileInfo(m_localPane->currentPath()).absoluteFilePath())
            m_localPane->refresh();
        if (job.openWhenDone && error.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(job.localPath));
    }
    Q_EMIT stateChanged();
}
