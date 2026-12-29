#include "term/TerminalPanel.h"

#include "core/FileUtil.h"
#include "term/TerminalBackend.h"
#include "term/VTermWidget.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

TerminalPanel::TerminalPanel(const QString &title, const QString &badge, bool remote, QWidget *parent)
    : QWidget(parent)
{
    m_header = new QWidget(this);
    m_header->setObjectName(QStringLiteral("termHeader"));
    m_header->setAttribute(Qt::WA_StyledBackground);
    m_header->setStyleSheet(QStringLiteral(
        "#termHeader{background:#2b2d30;border-top:1px solid #111;}"
        "#termHeader QLabel{color:#c9c9c9;}"
        "#termHeader QLabel#termTitle{color:#eeeeee;font-weight:bold;}"
        "#termHeader QLabel#termBadge{background:%1;color:%2;border-radius:7px;padding:0 6px;font-size:10px;font-weight:bold;}"
        "#termHeader QToolButton{border:0;border-radius:4px;padding:2px;color:#ddd;}"
        "#termHeader QToolButton:hover{background:#3d4044;}")
        .arg(remote ? QStringLiteral("#1d5e3a") : QStringLiteral("#3d4045"),
             remote ? QStringLiteral("#b8f5cd") : QStringLiteral("#dddddd")));

    auto *icon = new QLabel(m_header);
    icon->setPixmap(FileUtil::icon(QStringLiteral("terminal-light")).pixmap(16, 16));
    auto *titleLabel = new QLabel(title, m_header);
    titleLabel->setObjectName(QStringLiteral("termTitle"));
    auto *badgeLabel = new QLabel(badge, m_header);
    badgeLabel->setObjectName(QStringLiteral("termBadge"));
    m_host = new QLabel(m_header);
    m_host->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto button = [this](const QString &ic, const QString &tip) {
        auto *b = new QToolButton(m_header);
        b->setIcon(FileUtil::icon(ic));
        b->setIconSize(QSize(15, 15));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        return b;
    };
    QToolButton *cdBtn    = button(QStringLiteral("folder-light"), QStringLiteral("파일 패널의 현재 폴더로 이동 (cd)"));
    QToolButton *clearBtn = button(QStringLiteral("clear-light"), QStringLiteral("스크롤백 지우기"));
    QToolButton *copyBtn  = button(QStringLiteral("copy-light"), QStringLiteral("선택 영역 복사 (Ctrl+Shift+C)"));
    QToolButton *pasteBtn = button(QStringLiteral("paste-light"), QStringLiteral("붙여넣기 (Ctrl+Shift+V)"));
    m_collapse            = button(QStringLiteral("chevron-down-light"), QStringLiteral("터미널 접기 / 펴기"));

    auto *hl = new QHBoxLayout(m_header);
    hl->setContentsMargins(8, 3, 4, 3);
    hl->setSpacing(6);
    hl->addWidget(icon);
    hl->addWidget(titleLabel);
    hl->addWidget(badgeLabel);
    hl->addWidget(m_host, 1);
    hl->addWidget(cdBtn);
    hl->addWidget(clearBtn);
    hl->addWidget(copyBtn);
    hl->addWidget(pasteBtn);
    hl->addWidget(m_collapse);

    m_view = new VTermWidget(this);
    if (remote)
        m_view->setColors(QColor(0xd6, 0xd6, 0xd6), QColor(0x17, 0x19, 0x1f));

    auto *vl = new QVBoxLayout(this);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(0);
    vl->addWidget(m_header);
    vl->addWidget(m_view, 1);

    connect(cdBtn, &QToolButton::clicked, this, &TerminalPanel::cdHereRequested);
    connect(clearBtn, &QToolButton::clicked, m_view, &VTermWidget::clearScrollback);
    connect(copyBtn, &QToolButton::clicked, m_view, &VTermWidget::copySelection);
    connect(pasteBtn, &QToolButton::clicked, m_view, &VTermWidget::paste);
    connect(m_collapse, &QToolButton::clicked, this, [this] {
        m_view->setVisible(!m_view->isVisible());
        m_collapse->setIcon(FileUtil::icon(m_view->isVisible() ? QStringLiteral("chevron-down-light")
                                                                : QStringLiteral("chevron-up-light")));
        Q_EMIT collapseToggled(!m_view->isVisible());
    });
    connect(m_view, &VTermWidget::restartRequested, this, &TerminalPanel::start);
}

void TerminalPanel::setHostText(const QString &text)
{
    m_host->setText(text);
}

bool TerminalPanel::isCollapsed() const
{
    return !m_view->isVisible();
}

int TerminalPanel::headerHeight() const
{
    return m_header->sizeHint().height();
}

void TerminalPanel::start()
{
    if (!m_factory)
        return;
    if (m_backend) {
        m_view->setBackend(nullptr);
        m_backend->deleteLater();
        m_backend = nullptr;
    }
    m_backend = m_factory(this);
    m_view->setBackend(m_backend);
    connect(m_backend, &TerminalBackend::dataReceived, m_view, &VTermWidget::feed);
    connect(m_backend, &TerminalBackend::finished, this, [this](const QString &msg) {
        m_view->printNotice(msg + QStringLiteral("  [Enter: 다시 시작]"));
        m_view->setFinished(true);
    });
    QString err;
    if (!m_backend->start(m_view->columns(), m_view->rows(), &err)) {
        m_view->printNotice(err);
        m_view->setFinished(true);
    }
}

void TerminalPanel::sendCommand(const QString &line)
{
    if (m_view->isHidden())
        m_collapse->click();
    m_view->sendText(line + QLatin1Char('\r'));
    m_view->setFocus();
}
