#include "ui/LoginDialog.h"

#include "core/FileUtil.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

LoginDialog::LoginDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("로그인 — 사이트 관리자"));
    resize(720, 440);

    m_sites = SiteStore::loadSites();

    // ---- left: saved sites
    m_list = new QListWidget(this);
    m_list->setMinimumWidth(210);
    m_list->setIconSize(QSize(18, 18));
    for (const SessionConfig &s : m_sites)
        m_list->addItem(new QListWidgetItem(FileUtil::icon(QStringLiteral("server")), s.displayName()));
    auto *newBtn = new QPushButton(FileUtil::icon(QStringLiteral("plus")), QStringLiteral("새 사이트"), this);
    auto *delBtn = new QPushButton(FileUtil::icon(QStringLiteral("trash")), QStringLiteral("삭제"), this);
    auto *leftButtons = new QHBoxLayout;
    leftButtons->addWidget(newBtn);
    leftButtons->addWidget(delBtn);
    auto *left = new QVBoxLayout;
    left->addWidget(new QLabel(QStringLiteral("<b>저장된 사이트</b>"), this));
    left->addWidget(m_list, 1);
    left->addLayout(leftButtons);

    // ---- right: form
    m_name = new QLineEdit(this);
    m_name->setPlaceholderText(QStringLiteral("(비우면 사용자@호스트)"));
    m_protocol = new QComboBox(this);
    m_protocol->addItem(QStringLiteral("SFTP"));
    m_protocol->addItem(QStringLiteral("SCP"));
    m_host = new QLineEdit(this);
    m_host->setPlaceholderText(QStringLiteral("example.com 또는 192.168.0.10"));
    m_port = new QSpinBox(this);
    m_port->setRange(1, 65535);
    m_port->setValue(22);
    m_user = new QLineEdit(this);
    m_user->setText(qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME")));
    m_password = new QLineEdit(this);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(QStringLiteral("(비우면 키/에이전트 인증 후 필요 시 물어봄)"));
    m_keyFile = new QLineEdit(this);
    m_keyFile->setPlaceholderText(QStringLiteral("(선택) ~/.ssh/id_ed25519"));
    auto *browse = new QToolButton(this);
    browse->setText(QStringLiteral("…"));
    connect(browse, &QToolButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("개인 키 파일"), QDir::homePath() + QStringLiteral("/.ssh"));
        if (!f.isEmpty())
            m_keyFile->setText(QDir::toNativeSeparators(f));
    });
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(m_keyFile, 1);
    keyRow->addWidget(browse);
    m_remoteDir = new QLineEdit(this);
    m_remoteDir->setPlaceholderText(QStringLiteral("(비우면 홈 디렉터리)"));
    m_localDir = new QLineEdit(this);
    m_localDir->setPlaceholderText(QStringLiteral("(비우면 홈 디렉터리)"));

    auto *hostRow = new QHBoxLayout;
    hostRow->addWidget(m_host, 1);
    hostRow->addWidget(new QLabel(QStringLiteral("포트"), this));
    hostRow->addWidget(m_port);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("사이트 이름:"), m_name);
    form->addRow(QStringLiteral("파일 프로토콜:"), m_protocol);
    form->addRow(QStringLiteral("호스트 이름:"), hostRow);
    form->addRow(QStringLiteral("사용자 이름:"), m_user);
    form->addRow(QStringLiteral("비밀번호:"), m_password);
    form->addRow(QStringLiteral("개인 키 파일:"), keyRow);
    form->addRow(QStringLiteral("원격 시작 폴더:"), m_remoteDir);
    form->addRow(QStringLiteral("로컬 시작 폴더:"), m_localDir);
    auto *note = new QLabel(QStringLiteral("비밀번호는 저장되지 않습니다. 호스트 키는 ~/.ssh/known_hosts 로 확인합니다."), this);
    note->setStyleSheet(QStringLiteral("color:#777;"));
    note->setWordWrap(true);

    auto *buttons = new QDialogButtonBox(this);
    QPushButton *login = buttons->addButton(QStringLiteral("로그인"), QDialogButtonBox::AcceptRole);
    login->setIcon(FileUtil::icon(QStringLiteral("plug")));
    login->setDefault(true);
    QPushButton *save = buttons->addButton(QStringLiteral("저장"), QDialogButtonBox::ActionRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    connect(save, &QPushButton::clicked, this, &LoginDialog::saveSite);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (m_host->text().trimmed().isEmpty() || m_user->text().trimmed().isEmpty()) {
            QMessageBox::warning(this, windowTitle(), QStringLiteral("호스트 이름과 사용자 이름을 입력하세요."));
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *right = new QVBoxLayout;
    right->addLayout(form);
    right->addWidget(note);
    right->addStretch(1);
    right->addWidget(buttons);

    auto *main = new QHBoxLayout(this);
    main->addLayout(left);
    main->addLayout(right, 1);

    connect(m_list, &QListWidget::currentRowChanged, this, &LoginDialog::loadSite);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this] {
        if (!m_host->text().isEmpty())
            accept();
    });
    connect(newBtn, &QPushButton::clicked, this, &LoginDialog::newSite);
    connect(delBtn, &QPushButton::clicked, this, &LoginDialog::deleteSite);
    connect(m_protocol, &QComboBox::currentIndexChanged, this, [this](int) {
        if (m_port->value() == 22 || m_port->value() == 0)
            m_port->setValue(22);
    });
    if (!m_sites.isEmpty())
        m_list->setCurrentRow(0);
    m_host->setFocus();
}

void LoginDialog::loadSite(int row)
{
    if (row < 0 || row >= m_sites.size())
        return;
    const SessionConfig &s = m_sites.at(row);
    m_name->setText(s.name);
    m_protocol->setCurrentIndex(s.protocol == Protocol::SCP ? 1 : 0);
    m_host->setText(s.host);
    m_port->setValue(s.port);
    m_user->setText(s.user);
    m_password->clear();
    m_keyFile->setText(s.keyFile);
    m_remoteDir->setText(s.remoteDir);
    m_localDir->setText(s.localDir);
    m_password->setFocus();
}

SessionConfig LoginDialog::config() const
{
    SessionConfig c;
    c.name = m_name->text().trimmed();
    c.protocol = m_protocol->currentIndex() == 1 ? Protocol::SCP : Protocol::SFTP;
    c.host = m_host->text().trimmed();
    c.port = m_port->value();
    c.user = m_user->text().trimmed();
    c.password = m_password->text();
    c.keyFile = m_keyFile->text().trimmed();
    c.remoteDir = m_remoteDir->text().trimmed();
    c.localDir = m_localDir->text().trimmed();
    return c;
}

void LoginDialog::saveSite()
{
    SessionConfig c = config();
    if (c.host.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("호스트 이름을 입력하세요."));
        return;
    }
    c.password.clear();
    int row = -1;
    for (int i = 0; i < m_sites.size(); ++i)
        if (m_sites[i].displayName() == c.displayName())
            row = i;
    if (row < 0) {
        m_sites << c;
        m_list->addItem(new QListWidgetItem(FileUtil::icon(QStringLiteral("server")), c.displayName()));
        row = m_sites.size() - 1;
    } else {
        m_sites[row] = c;
    }
    SiteStore::saveSites(m_sites);
    QSignalBlocker block(m_list);
    m_list->setCurrentRow(row);
}

void LoginDialog::deleteSite()
{
    const int row = m_list->currentRow();
    if (row < 0 || row >= m_sites.size())
        return;
    if (QMessageBox::question(this, windowTitle(), QStringLiteral("'%1' 사이트를 삭제할까요?").arg(m_sites[row].displayName()))
        != QMessageBox::Yes)
        return;
    m_sites.removeAt(row);
    delete m_list->takeItem(row);
    SiteStore::saveSites(m_sites);
}

void LoginDialog::newSite()
{
    QSignalBlocker block(m_list);
    m_list->clearSelection();
    m_list->setCurrentRow(-1);
    for (QLineEdit *e : {m_name, m_host, m_password, m_keyFile, m_remoteDir, m_localDir})
        e->clear();
    m_protocol->setCurrentIndex(0);
    m_port->setValue(22);
    m_host->setFocus();
}
