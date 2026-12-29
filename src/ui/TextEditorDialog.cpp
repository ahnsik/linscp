#include "ui/TextEditorDialog.h"

#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QTextBlock>
#include <QVBoxLayout>

TextEditorDialog::TextEditorDialog(const QString &path, const QByteArray &data, bool remote, QWidget *parent)
    : QDialog(parent), m_path(path)
{
    setWindowTitle(QStringLiteral("%1 — %2").arg(path.section(QLatin1Char('/'), -1),
                                                 remote ? QStringLiteral("원격 편집") : QStringLiteral("편집")));
    setWindowFlag(Qt::WindowMaximizeButtonHint);
    resize(820, 600);

    m_crlf = data.contains("\r\n");
    QString text = QString::fromUtf8(data);
    if (m_crlf)
        text.replace(QLatin1String("\r\n"), QLatin1String("\n"));

    m_edit = new QPlainTextEdit(this);
    m_edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_edit->setTabStopDistance(m_edit->fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    m_edit->setPlainText(text);
    m_edit->document()->setModified(false);

    m_status = new QLabel(this);
    m_status->setStyleSheet(QStringLiteral("color:#666;"));
    auto updateStatus = [this] {
        const QTextCursor c = m_edit->textCursor();
        m_status->setText(QStringLiteral("%1   ·   줄 %2, 열 %3   ·   UTF-8 %4%5")
                              .arg(m_path).arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1)
                              .arg(m_crlf ? QStringLiteral("CRLF") : QStringLiteral("LF"),
                                   m_edit->document()->isModified() ? QStringLiteral("   ·   수정됨") : QString()));
    };
    connect(m_edit, &QPlainTextEdit::cursorPositionChanged, this, updateStatus);
    connect(m_edit->document(), &QTextDocument::modificationChanged, this, updateStatus);
    updateStatus();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Close, this);
    connect(buttons->button(QDialogButtonBox::Save), &QPushButton::clicked, this, [this] { save(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &TextEditorDialog::reject);
    auto *saveKey = new QShortcut(QKeySequence::Save, this);
    connect(saveKey, &QShortcut::activated, this, [this] { save(); });

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_edit, 1);
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(m_status, 1);
    bottom->addWidget(buttons);
    layout->addLayout(bottom);
}

bool TextEditorDialog::save()
{
    QString text = m_edit->toPlainText();
    if (m_crlf)
        text.replace(QLatin1Char('\n'), QLatin1String("\r\n"));
    Q_EMIT saveRequested(text.toUtf8());
    m_edit->document()->setModified(false);
    return true;
}

bool TextEditorDialog::confirmDiscard()
{
    if (!m_edit->document()->isModified())
        return true;
    const auto r = QMessageBox::question(this, QStringLiteral("저장하지 않은 변경"),
                                         QStringLiteral("변경 내용을 저장하시겠습니까?"),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (r == QMessageBox::Cancel)
        return false;
    if (r == QMessageBox::Save)
        save();
    return true;
}

void TextEditorDialog::reject()
{
    if (confirmDiscard())
        QDialog::reject();
}

void TextEditorDialog::closeEvent(QCloseEvent *e)
{
    if (confirmDiscard())
        e->accept();
    else
        e->ignore();
}
