#include "ui/MainWindow.h"

#include "core/FileUtil.h"
#include "fs/RemoteFileSource.h"
#include "term/TerminalPanel.h"
#include "term/VTermWidget.h"
#include "transfer/TransferQueue.h"
#include "ui/FilePane.h"
#include "ui/GuiPrompter.h"
#include "ui/LoginDialog.h"
#include "ui/SessionWidget.h"
#include "ui/TransferStatusWidget.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <libssh2.h>

#ifndef LINSCP_VERSION
#  define LINSCP_VERSION "0.1.0"
#endif

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowIcon(FileUtil::icon(QStringLiteral("app")));
    m_prompter = new GuiPrompter(this, this);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setIconSize(QSize(14, 14));
    auto *plus = new QToolButton(m_tabs);
    plus->setIcon(FileUtil::icon(QStringLiteral("plus")));
    plus->setAutoRaise(true);
    plus->setToolTip(QStringLiteral("새 세션 (Ctrl+N)"));
    connect(plus, &QToolButton::clicked, this, &MainWindow::showLogin);
    m_tabs->setCornerWidget(plus, Qt::TopRightCorner);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        if (SessionWidget *s = current())
            m_transfer->setQueue(s->queue());
        else
            m_transfer->setQueue(nullptr);
        updateStatus();
        updateTitle();
    });

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(buildWelcome());
    m_stack->addWidget(m_tabs);
    setCentralWidget(m_stack);

    // ---- status bar
    m_transfer = new TransferStatusWidget(this);
    connect(m_transfer, &TransferStatusWidget::showQueueRequested, this, &MainWindow::showQueue);
    m_protocol = new QLabel(this);
    m_clock = new QLabel(this);
    m_clock->setMinimumWidth(130);
    statusBar()->addWidget(m_transfer, 1);
    statusBar()->addPermanentWidget(m_protocol);
    statusBar()->addPermanentWidget(m_clock);

    m_timer = new QTimer(this);
    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &MainWindow::updateStatus);
    m_timer->start();

    buildMenus();

    QSettings st;
    if (!restoreGeometry(st.value(QStringLiteral("window/geometry")).toByteArray()))
        resize(1360, 860);
    updateStatus();
    updateTitle();
}

MainWindow::~MainWindow() = default;

SessionWidget *MainWindow::current() const
{
    return qobject_cast<SessionWidget *>(m_tabs->currentWidget());
}

FilePane *MainWindow::pane() const
{
    SessionWidget *s = current();
    return s ? s->activePane() : nullptr;
}

template <typename F>
void MainWindow::onPane(F f)
{
    if (FilePane *p = pane())
        f(p);
}

// ------------------------------------------------------------------ menus

void MainWindow::buildMenus()
{
    QMenuBar *mb = menuBar();

    // A pane command in the menu: the real shortcut lives on the pane itself
    // (widget-with-children context), the menu only shows it as text.
    auto paneItem = [this](QMenu *m, const QString &icon, const QString &text, const QString &key, void (FilePane::*slot)()) {
        QAction *a = m->addAction(FileUtil::icon(icon), key.isEmpty() ? text : text + QLatin1Char('\t') + key);
        connect(a, &QAction::triggered, this, [this, slot] { onPane([slot](FilePane *p) { (p->*slot)(); }); });
        return a;
    };
    auto item = [this](QMenu *m, const QString &icon, const QString &text, const QKeySequence &key, auto fn) {
        QAction *a = m->addAction(icon.isEmpty() ? QIcon() : FileUtil::icon(icon), text);
        if (!key.isEmpty())
            a->setShortcut(key);
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
        return a;
    };

    // 접속서버
    QMenu *server = mb->addMenu(QStringLiteral("접속서버(&S)"));
    item(server, QStringLiteral("plug"), QStringLiteral("새 세션 / 로그인…"), QKeySequence(Qt::CTRL | Qt::Key_N), [this] { showLogin(); });
    item(server, QStringLiteral("refresh"), QStringLiteral("다시 연결"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), [this] {
        if (SessionWidget *s = current())
            s->reconnect();
    });
    item(server, QStringLiteral("delete"), QStringLiteral("연결 끊기 / 세션 닫기"), QKeySequence(Qt::CTRL | Qt::Key_W), [this] {
        closeTab(m_tabs->currentIndex());
    });
    server->addSeparator();
    item(server, QStringLiteral("info"), QStringLiteral("서버 / 프로토콜 정보…"), {}, [this] { showServerInfo(); });
    item(server, QStringLiteral("key"), QStringLiteral("known_hosts 폴더 열기"), {}, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QDir::homePath() + QStringLiteral("/.ssh")));
    });
    server->addSeparator();
    item(server, QString(), QStringLiteral("종료"), QKeySequence(Qt::CTRL | Qt::Key_Q), [this] { close(); });

    // 선택
    QMenu *sel = mb->addMenu(QStringLiteral("선택(&M)"));
    paneItem(sel, QStringLiteral("select"), QStringLiteral("파일 선택 (마스크)…"), QStringLiteral("Ctrl++"), &FilePane::selectByMask);
    paneItem(sel, QStringLiteral("select-all"), QStringLiteral("모두 선택"), QStringLiteral("Ctrl+A"), &FilePane::selectAllItems);
    paneItem(sel, QStringLiteral("invert"), QStringLiteral("선택 반전"), QStringLiteral("Ctrl+*"), &FilePane::invertSelection);
    paneItem(sel, QStringLiteral("deselect"), QStringLiteral("선택 해제"), QStringLiteral("Ctrl+-"), &FilePane::clearSelection);
    paneItem(sel, QStringLiteral("file"), QStringLiteral("같은 확장자 선택"), QString(), &FilePane::selectSameExtension);

    // 파일
    QMenu *file = mb->addMenu(QStringLiteral("파일(&F)"));
    paneItem(file, QStringLiteral("open"), QStringLiteral("열기"), QStringLiteral("Enter"), &FilePane::openSelected);
    paneItem(file, QStringLiteral("edit"), QStringLiteral("편집"), QStringLiteral("F4"), &FilePane::editSelected);
    file->addSeparator();
    paneItem(file, QStringLiteral("upload"), QStringLiteral("업로드 / 다운로드"), QStringLiteral("F5"), &FilePane::transferSelected);
    file->addSeparator();
    paneItem(file, QStringLiteral("folder-plus"), QStringLiteral("새 폴더…"), QStringLiteral("F7"), &FilePane::createFolder);
    paneItem(file, QStringLiteral("file-plus"), QStringLiteral("새 파일…"), QStringLiteral("Shift+F4"), &FilePane::createFile);
    paneItem(file, QStringLiteral("rename"), QStringLiteral("이름 바꾸기…"), QStringLiteral("F2"), &FilePane::renameSelected);
    paneItem(file, QStringLiteral("trash"), QStringLiteral("휴지통으로 이동"), QStringLiteral("Del"), &FilePane::trashSelected);
    paneItem(file, QStringLiteral("delete"), QStringLiteral("영구 삭제…"), QStringLiteral("Shift+Del"), &FilePane::deleteSelected);
    file->addSeparator();
    paneItem(file, QStringLiteral("info"), QStringLiteral("속성 / 권한…"), QStringLiteral("F9"), &FilePane::showProperties);

    // 명령
    QMenu *cmd = mb->addMenu(QStringLiteral("명령(&C)"));
    paneItem(cmd, QStringLiteral("refresh"), QStringLiteral("새로 고침"), QStringLiteral("Ctrl+R"), &FilePane::refresh);
    paneItem(cmd, QStringLiteral("search"), QStringLiteral("파일 찾기"), QStringLiteral("Ctrl+F"), &FilePane::toggleFind);
    paneItem(cmd, QStringLiteral("bookmark"), QStringLiteral("현재 위치 북마크"), QString(), &FilePane::addBookmark);
    cmd->addSeparator();
    paneItem(cmd, QStringLiteral("back"), QStringLiteral("뒤로"), QStringLiteral("Alt+Left"), &FilePane::goBack);
    paneItem(cmd, QStringLiteral("forward"), QStringLiteral("앞으로"), QStringLiteral("Alt+Right"), &FilePane::goForward);
    paneItem(cmd, QStringLiteral("up"), QStringLiteral("상위 폴더"), QStringLiteral("Backspace"), &FilePane::goUp);
    paneItem(cmd, QStringLiteral("home"), QStringLiteral("홈 디렉터리"), QString(), &FilePane::goHome);
    cmd->addSeparator();
    item(cmd, QStringLiteral("computer"), QStringLiteral("다른 패널로 전환"), QKeySequence(Qt::Key_F6), [this] {
        if (SessionWidget *s = current())
            s->switchPane();
    });
    item(cmd, QStringLiteral("terminal"), QStringLiteral("로컬 터미널로 이동"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), [this] {
        if (SessionWidget *s = current())
            s->localTerminal()->view()->setFocus();
    });
    item(cmd, QStringLiteral("terminal"), QStringLiteral("SSH 터미널로 이동"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T), [this] {
        if (SessionWidget *s = current())
            s->remoteTerminal()->view()->setFocus();
    });
    item(cmd, QStringLiteral("folder"), QStringLiteral("터미널에서 현재 폴더로 cd"), {}, [this] {
        SessionWidget *s = current();
        if (!s)
            return;
        TerminalPanel *t = s->activePane() == s->localPane() ? s->localTerminal() : s->remoteTerminal();
        Q_EMIT t->cdHereRequested();
    });

    // 탭
    QMenu *tabs = mb->addMenu(QStringLiteral("탭(&T)"));
    item(tabs, QStringLiteral("plus"), QStringLiteral("새 탭 (새 세션)"), {}, [this] { showLogin(); });
    item(tabs, QStringLiteral("server"), QStringLiteral("현재 세션 복제"), {}, [this] {
        if (SessionWidget *s = current())
            openSession(s->config());
    });
    item(tabs, QString(), QStringLiteral("다음 탭"), QKeySequence(Qt::CTRL | Qt::Key_Tab), [this] {
        if (m_tabs->count() > 1)
            m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % m_tabs->count());
    });
    item(tabs, QString(), QStringLiteral("이전 탭"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), [this] {
        if (m_tabs->count() > 1)
            m_tabs->setCurrentIndex((m_tabs->currentIndex() + m_tabs->count() - 1) % m_tabs->count());
    });
    item(tabs, QStringLiteral("delete"), QStringLiteral("탭 닫기\tCtrl+W"), {}, [this] { closeTab(m_tabs->currentIndex()); });

    // 보기
    QMenu *view = mb->addMenu(QStringLiteral("보기(&V)"));
    auto viewMode = [this, view](const QString &icon, const QString &text, FilePane::ViewMode mode) {
        QAction *a = view->addAction(FileUtil::icon(icon), text);
        connect(a, &QAction::triggered, this, [this, mode] { onPane([mode](FilePane *p) { p->setViewMode(mode); }); });
    };
    viewMode(QStringLiteral("view-details"), QStringLiteral("자세히"), FilePane::ViewMode::Details);
    viewMode(QStringLiteral("view-list"), QStringLiteral("목록"), FilePane::ViewMode::List);
    viewMode(QStringLiteral("view-small"), QStringLiteral("작은 아이콘"), FilePane::ViewMode::SmallIcons);
    viewMode(QStringLiteral("view-large"), QStringLiteral("큰 아이콘"), FilePane::ViewMode::LargeIcons);
    view->addSeparator();
    paneItem(view, QStringLiteral("view-preview"), QStringLiteral("미리보기 창"), QString(), &FilePane::togglePreview);
    paneItem(view, QStringLiteral("tree"), QStringLiteral("트리 보기 On/Off"), QString(), &FilePane::toggleTree);
    paneItem(view, QStringLiteral("eye"), QStringLiteral("숨김 파일 표시"), QStringLiteral("Ctrl+Alt+H"), &FilePane::toggleHidden);
    view->addSeparator();
    item(view, QStringLiteral("terminal"), QStringLiteral("터미널 영역 보이기 / 숨기기"), QKeySequence(Qt::CTRL | Qt::Key_QuoteLeft), [this] {
        if (SessionWidget *s = current())
            s->toggleTerminals();
    });
    item(view, QStringLiteral("queue"), QStringLiteral("전송 대기열…"), QKeySequence(Qt::CTRL | Qt::Key_J), [this] { showQueue(); });

    // 옵션
    QMenu *opt = mb->addMenu(QStringLiteral("옵션(&O)"));
    item(opt, QStringLiteral("settings"), QStringLiteral("설정 파일 위치 열기"), {}, [] {
        const QString f = QSettings().fileName();
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(f).absolutePath()));
    });
    item(opt, QStringLiteral("server"), QStringLiteral("사이트 관리자…"), {}, [this] { showLogin(); });

    // 도움말
    QMenu *help = mb->addMenu(QStringLiteral("도움말(&H)"));
    item(help, QStringLiteral("help"), QStringLiteral("단축키 목록"), QKeySequence(Qt::Key_F1), [this] { showShortcuts(); });
    item(help, QStringLiteral("app"), QStringLiteral("LinSCP 정보"), {}, [this] { showAbout(); });
    item(help, QString(), QStringLiteral("Qt 정보"), {}, [] { QApplication::aboutQt(); });
}

QWidget *MainWindow::buildWelcome()
{
    auto *w = new QWidget(this);
    auto *v = new QVBoxLayout(w);
    v->addStretch(2);
    auto *icon = new QLabel(w);
    icon->setPixmap(FileUtil::icon(QStringLiteral("app")).pixmap(72, 72));
    icon->setAlignment(Qt::AlignCenter);
    auto *title = new QLabel(QStringLiteral("<span style='font-size:22px;font-weight:600'>LinSCP</span><br>"
                                            "<span style='color:#777'>SFTP / SCP 파일 전송 + SSH 터미널</span>"), w);
    title->setAlignment(Qt::AlignCenter);
    auto *btn = new QPushButton(FileUtil::icon(QStringLiteral("plug")), QStringLiteral("  새 세션 (Ctrl+N)"), w);
    btn->setMinimumHeight(36);
    btn->setFixedWidth(240);
    connect(btn, &QPushButton::clicked, this, &MainWindow::showLogin);

    auto *recent = new QListWidget(w);
    recent->setFixedWidth(360);
    recent->setMaximumHeight(220);
    recent->setIconSize(QSize(18, 18));
    auto fill = [recent] {
        recent->clear();
        const QVector<SessionConfig> sites = SiteStore::loadSites();
        for (int i = 0; i < sites.size(); ++i) {
            const SessionConfig &s = sites.at(i);
            auto *it = new QListWidgetItem(FileUtil::icon(QStringLiteral("server")),
                                           QStringLiteral("%1   (%2 · %3@%4)").arg(s.displayName(), s.protocolName(), s.user, s.host));
            it->setData(Qt::UserRole, i);
            recent->addItem(it);
        }
        recent->setVisible(recent->count() > 0);
    };
    fill();
    connect(recent, &QListWidget::itemActivated, this, [this](QListWidgetItem *it) {
        const QVector<SessionConfig> sites = SiteStore::loadSites();
        const int i = it->data(Qt::UserRole).toInt();
        if (i >= 0 && i < sites.size())
            openSession(sites.at(i));
    });
    connect(m_tabs, &QTabWidget::currentChanged, recent, fill);

    v->addWidget(icon);
    v->addWidget(title);
    v->addSpacing(16);
    v->addWidget(btn, 0, Qt::AlignHCenter);
    v->addSpacing(12);
    v->addWidget(recent, 0, Qt::AlignHCenter);
    v->addStretch(3);
    return w;
}

// ------------------------------------------------------------------ sessions

void MainWindow::showLogin()
{
    LoginDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted)
        openSession(dlg.config());
}

void MainWindow::openSession(const SessionConfig &cfg)
{
    auto *s = new SessionWidget(cfg, m_prompter, m_tabs);
    const int idx = m_tabs->addTab(s, FileUtil::icon(QStringLiteral("server")), cfg.displayName());
    m_tabs->setTabToolTip(idx, QStringLiteral("%1 · %2@%3:%4").arg(cfg.protocolName(), cfg.user, cfg.host).arg(cfg.port));
    m_stack->setCurrentWidget(m_tabs);
    m_tabs->setCurrentIndex(idx);
    connect(s, &SessionWidget::stateChanged, this, [this, s] {
        const int i = m_tabs->indexOf(s);
        if (i >= 0)
            m_tabs->setTabIcon(i, FileUtil::icon(s->isConnected() ? QStringLiteral("lock") : QStringLiteral("server")));
        if (s == current())
            updateStatus();
    });
    s->connectToHost();
}

void MainWindow::closeTab(int index)
{
    auto *s = qobject_cast<SessionWidget *>(m_tabs->widget(index));
    if (!s)
        return;
    if (s->queue()->isActive()
        && QMessageBox::question(this, QStringLiteral("세션 닫기"),
                                 QStringLiteral("진행 중인 전송이 있습니다. 취소하고 세션을 닫을까요?")) != QMessageBox::Yes)
        return;
    m_tabs->removeTab(index);
    m_transfer->setQueue(current() ? current()->queue() : nullptr);
    s->deleteLater();
    if (m_tabs->count() == 0)
        m_stack->setCurrentIndex(0);
    updateStatus();
    updateTitle();
}

void MainWindow::updateTitle()
{
    SessionWidget *s = current();
    setWindowTitle(s ? QStringLiteral("%1 — LinSCP").arg(s->title()) : QStringLiteral("LinSCP"));
}

void MainWindow::updateStatus()
{
    SessionWidget *s = current();
    if (!s) {
        m_protocol->setText(QStringLiteral("연결 안 됨"));
        m_protocol->setToolTip(QString());
        m_clock->clear();
        return;
    }
    const SessionConfig cfg = s->config();
    if (s->isConnected()) {
        m_protocol->setText(QStringLiteral("🔒 %1 · %2@%3").arg(cfg.protocolName(), cfg.user, cfg.host));
        m_protocol->setToolTip(s->serverInfo());
        const qint64 secs = s->connectedSince().secsTo(QDateTime::currentDateTime());
        m_clock->setText(QStringLiteral("⏱ 연결 시간 %1").arg(FileUtil::formatDuration(secs)));
    } else {
        m_protocol->setText(QStringLiteral("%1 · 연결 안 됨").arg(cfg.protocolName()));
        m_protocol->setToolTip(QString());
        m_clock->setText(QStringLiteral("⏱ --:--:--"));
    }
}

// ------------------------------------------------------------------ dialogs

void MainWindow::showQueue()
{
    SessionWidget *s = current();
    if (!s)
        return;
    TransferQueue *q = s->queue();
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("전송 대기열 — %1").arg(s->title()));
    dlg.resize(560, 340);
    auto *list = new QListWidget(&dlg);
    auto fill = [list, q] {
        list->clear();
        if (q->isActive()) {
            const TransferJob &j = q->current();
            const int pct = q->total() ? static_cast<int>(q->done() * 100 / q->total()) : 0;
            list->addItem(new QListWidgetItem(FileUtil::icon(j.upload ? QStringLiteral("upload") : QStringLiteral("download")),
                                              QStringLiteral("▶ %1  (%2%)%3").arg(j.name).arg(pct)
                                                  .arg(q->isPaused() ? QStringLiteral(" — 일시 정지") : QString())));
        }
        for (const TransferJob &j : q->pending())
            list->addItem(new QListWidgetItem(FileUtil::icon(j.upload ? QStringLiteral("upload") : QStringLiteral("download")),
                                              QStringLiteral("   %1  →  %2").arg(j.name, j.upload ? j.remotePath : j.localPath)));
        if (list->count() == 0)
            list->addItem(QStringLiteral("대기 중인 전송이 없습니다."));
    };
    fill();
    connect(q, &TransferQueue::changed, &dlg, fill);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    QPushButton *pause = buttons->addButton(QStringLiteral("일시 정지 / 계속"), QDialogButtonBox::ActionRole);
    QPushButton *cancel = buttons->addButton(QStringLiteral("현재 전송 취소"), QDialogButtonBox::ActionRole);
    QPushButton *clear = buttons->addButton(QStringLiteral("대기열 비우기"), QDialogButtonBox::ActionRole);
    connect(pause, &QPushButton::clicked, q, [q] { q->setPaused(!q->isPaused()); });
    connect(cancel, &QPushButton::clicked, q, &TransferQueue::cancelCurrent);
    connect(clear, &QPushButton::clicked, q, &TransferQueue::clearPending);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto *l = new QVBoxLayout(&dlg);
    l->addWidget(list);
    l->addWidget(buttons);
    dlg.exec();
}

void MainWindow::showServerInfo()
{
    SessionWidget *s = current();
    if (!s)
        return;
    const SessionConfig c = s->config();
    QString text = QStringLiteral("<b>%1</b><br>%2@%3:%4<br>프로토콜: %5<br>")
                       .arg(c.displayName().toHtmlEscaped(), c.user.toHtmlEscaped(), c.host.toHtmlEscaped())
                       .arg(c.port).arg(c.protocolName());
    if (s->isConnected())
        text += QStringLiteral("연결 시각: %1<br><br><pre>%2</pre>")
                    .arg(s->connectedSince().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), s->serverInfo().toHtmlEscaped());
    else
        text += QStringLiteral("<br>현재 연결되어 있지 않습니다.");
    QMessageBox box(QMessageBox::Information, QStringLiteral("서버 / 프로토콜 정보"), text, QMessageBox::Ok, this);
    box.setTextFormat(Qt::RichText);
    box.exec();
}

void MainWindow::showShortcuts()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("단축키"));
    dlg.resize(520, 560);
    auto *b = new QTextBrowser(&dlg);
    const char *const rows[][2] = {
        {"Ctrl+N", "새 세션 / 로그인"},        {"Ctrl+Shift+R", "다시 연결"},
        {"Ctrl+W", "세션 닫기"},               {"Ctrl+Tab / Ctrl+Shift+Tab", "다음 / 이전 탭"},
        {"F6", "다른 패널로 전환"},            {"Ctrl+Shift+L / Ctrl+Shift+T", "로컬 / SSH 터미널로 이동"},
        {"Ctrl+`", "터미널 영역 보이기/숨기기"}, {"Ctrl+J", "전송 대기열"},
        {"Enter", "열기 (폴더 이동 / 파일 열기)"}, {"Backspace", "상위 폴더"},
        {"Alt+← / Alt+→", "뒤로 / 앞으로"},     {"Ctrl+R", "새로 고침"},
        {"Ctrl+F", "파일 찾기"},               {"F2", "이름 바꾸기"},
        {"F4 / Shift+F4", "편집 / 새 파일"},    {"F5", "업로드 / 다운로드"},
        {"F7", "새 폴더"},                     {"F9", "속성 / 권한"},
        {"Del / Shift+Del", "휴지통 / 영구 삭제"}, {"Ctrl+A", "모두 선택"},
        {"Ctrl++ / Ctrl+- / Ctrl+*", "마스크 선택 / 해제 / 반전"}, {"Ctrl+Alt+H", "숨김 파일 표시"},
        {"Ctrl+Shift+C / V", "터미널 복사 / 붙여넣기"}, {"Shift+PgUp / PgDn", "터미널 스크롤백"},
    };
    QString html = QStringLiteral("<table cellpadding='4' width='100%'>");
    for (const auto &r : rows)
        html += QStringLiteral("<tr><td><b><tt>%1</tt></b></td><td>%2</td></tr>").arg(QString::fromUtf8(r[0]), QString::fromUtf8(r[1]));
    html += QStringLiteral("</table>");
#ifdef Q_OS_MACOS
    html += QStringLiteral("<p style='color:#777'>macOS 에서는 Ctrl 대신 ⌘ 키를 사용합니다. 터미널에서는 ⌘C / ⌘V 로 복사·붙여넣기합니다.</p>");
#endif
    b->setHtml(html);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto *l = new QVBoxLayout(&dlg);
    l->addWidget(b);
    l->addWidget(buttons);
    dlg.exec();
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, QStringLiteral("LinSCP 정보"),
                       QStringLiteral("<h3>LinSCP %1</h3>"
                                      "<p>SFTP / SCP 파일 전송 클라이언트 + 로컬 / SSH 터미널</p>"
                                      "<p>Qt %2 · libssh2 %3 · libvterm</p>")
                           .arg(QStringLiteral(LINSCP_VERSION), QString::fromLatin1(qVersion()),
                                QString::fromLatin1(libssh2_version(0))));
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    bool busy = false;
    for (int i = 0; i < m_tabs->count(); ++i)
        if (auto *s = qobject_cast<SessionWidget *>(m_tabs->widget(i)))
            busy |= s->queue()->isActive();
    if (busy && QMessageBox::question(this, QStringLiteral("종료"),
                                      QStringLiteral("진행 중인 전송이 있습니다. 취소하고 종료할까요?")) != QMessageBox::Yes) {
        e->ignore();
        return;
    }
    QSettings().setValue(QStringLiteral("window/geometry"), saveGeometry());
    e->accept();
}
