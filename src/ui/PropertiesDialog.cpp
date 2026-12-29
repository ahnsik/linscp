#include "ui/PropertiesDialog.h"

#include "core/FileUtil.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

PropertiesDialog::PropertiesDialog(const FileEntryList &entries, const QString &dir, bool remote, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("속성"));
    auto *layout = new QVBoxLayout(this);

    const bool single = entries.size() == 1;
    bool anyDir = false;
    quint64 total = 0;
    for (const FileEntry &e : entries) {
        anyDir |= e.isDir;
        total += e.size;
    }
    m_initial = entries.isEmpty() ? 0644 : (entries.first().mode & 0777);
    for (const FileEntry &e : entries)
        if ((e.mode & 0777) != m_initial)
            m_mixed = true;

    auto *head = new QHBoxLayout;
    auto *icon = new QLabel(this);
    icon->setPixmap((single ? FileUtil::fileIcon(entries.first()) : FileUtil::icon(QStringLiteral("file"))).pixmap(40, 40));
    auto *name = new QLabel(single ? QStringLiteral("<b>%1</b>").arg(entries.first().name.toHtmlEscaped())
                                   : QStringLiteral("<b>%1개 항목</b>").arg(entries.size()), this);
    name->setTextInteractionFlags(Qt::TextSelectableByMouse);
    head->addWidget(icon);
    head->addWidget(name, 1);
    layout->addLayout(head);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("위치:"), new QLabel(dir, this));
    if (single) {
        const FileEntry &e = entries.first();
        form->addRow(QStringLiteral("종류:"), new QLabel(FileUtil::typeName(e), this));
        if (!e.isDir)
            form->addRow(QStringLiteral("크기:"), new QLabel(QStringLiteral("%1 (%2 바이트)")
                                                               .arg(FileUtil::humanSize(e.size), QLocale().toString(e.size)), this));
        if (e.isLink)
            form->addRow(QStringLiteral("링크 대상:"), new QLabel(e.linkTarget, this));
        form->addRow(QStringLiteral("수정한 날짜:"), new QLabel(FileUtil::formatTime(e.mtime), this));
        form->addRow(QStringLiteral("액세스한 날짜:"), new QLabel(FileUtil::formatTime(e.atime), this));
        form->addRow(QStringLiteral("소유자 / 그룹:"), new QLabel(QStringLiteral("%1 / %2").arg(e.owner, e.group), this));
    } else {
        form->addRow(QStringLiteral("파일 크기 합계:"), new QLabel(FileUtil::humanSize(total), this));
    }
    layout->addLayout(form);

    auto *perm = new QGroupBox(QStringLiteral("권한"), this);
    auto *grid = new QGridLayout(perm);
    const QString rows[3] = {QStringLiteral("소유자"), QStringLiteral("그룹"), QStringLiteral("기타")};
    const QString cols[3] = {QStringLiteral("읽기"), QStringLiteral("쓰기"), QStringLiteral("실행")};
    for (int c = 0; c < 3; ++c)
        grid->addWidget(new QLabel(cols[c], perm), 0, c + 1, Qt::AlignCenter);
    for (int r = 0; r < 3; ++r) {
        grid->addWidget(new QLabel(rows[r], perm), r + 1, 0);
        for (int c = 0; c < 3; ++c) {
            auto *cb = new QCheckBox(perm);
            m_bits[r * 3 + c] = cb;
            grid->addWidget(cb, r + 1, c + 1, Qt::AlignCenter);
            connect(cb, &QCheckBox::toggled, this, &PropertiesDialog::syncOctal);
        }
    }
    m_octal = new QLineEdit(perm);
    m_octal->setMaxLength(4);
    m_octal->setFixedWidth(70);
    m_octal->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-7]{3,4}")), m_octal));
    grid->addWidget(new QLabel(QStringLiteral("8진수:"), perm), 4, 0);
    grid->addWidget(m_octal, 4, 1, 1, 3);
    connect(m_octal, &QLineEdit::textEdited, this, &PropertiesDialog::syncChecks);
    m_recursive = new QCheckBox(QStringLiteral("하위 폴더와 파일에도 적용"), perm);
    m_recursive->setVisible(anyDir);
    grid->addWidget(m_recursive, 5, 0, 1, 4);
    if (!remote) {
#ifdef Q_OS_WIN
        perm->setEnabled(false);
        perm->setTitle(QStringLiteral("권한 (Windows 에서는 변경할 수 없음)"));
#endif
    }
    if (m_mixed) {
        auto *note = new QLabel(QStringLiteral("선택한 항목들의 권한이 서로 다릅니다. 첫 항목 기준으로 표시합니다."), perm);
        note->setStyleSheet(QStringLiteral("color:#9a6700;"));
        note->setWordWrap(true);
        grid->addWidget(note, 6, 0, 1, 4);
    }
    layout->addWidget(perm);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    m_updating = true;
    for (int i = 0; i < 9; ++i)
        m_bits[i]->setChecked(m_initial & (0400u >> i));
    m_updating = false;
    syncOctal();
}

quint32 PropertiesDialog::mode() const
{
    quint32 m = 0;
    for (int i = 0; i < 9; ++i)
        if (m_bits[i]->isChecked())
            m |= 0400u >> i;
    bool ok = false;
    const quint32 full = m_octal->text().toUInt(&ok, 8);
    if (ok)
        m |= full & 07000;      // keep setuid / setgid / sticky typed in octal
    return m;
}

bool PropertiesDialog::recursive() const
{
    return m_recursive->isVisible() && m_recursive->isChecked();
}

bool PropertiesDialog::modeChanged() const
{
    return m_mixed || recursive() || mode() != m_initial;
}

void PropertiesDialog::syncOctal()
{
    if (m_updating)
        return;
    quint32 m = 0;
    for (int i = 0; i < 9; ++i)
        if (m_bits[i]->isChecked())
            m |= 0400u >> i;
    m_octal->setText(QString::number(m, 8).rightJustified(3, QLatin1Char('0')));
}

void PropertiesDialog::syncChecks()
{
    bool ok = false;
    const quint32 m = m_octal->text().toUInt(&ok, 8);
    if (!ok || m_octal->text().size() < 3)
        return;
    m_updating = true;
    for (int i = 0; i < 9; ++i)
        m_bits[i]->setChecked(m & (0400u >> i));
    m_updating = false;
}
