#include "ui/GuiPrompter.h"

#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QThread>

GuiPrompter::GuiPrompter(QWidget *dialogParent, QObject *parent)
    : QObject(parent), m_parent(dialogParent)
{
}

template <typename F>
void GuiPrompter::runOnGui(F &&f)
{
    if (QThread::currentThread() == thread())
        f();
    else
        QMetaObject::invokeMethod(this, std::forward<F>(f), Qt::BlockingQueuedConnection);
}

Prompter::HostKeyDecision GuiPrompter::confirmHostKey(const HostKeyInfo &info)
{
    HostKeyDecision result = HostKeyDecision::Reject;
    runOnGui([&] {
        QMessageBox box(m_parent);
        box.setWindowTitle(QStringLiteral("호스트 키 확인"));
        const QString hostText = info.port == 22 ? info.host : QStringLiteral("%1:%2").arg(info.host).arg(info.port);
        if (info.mismatch) {
            box.setIcon(QMessageBox::Critical);
            box.setText(QStringLiteral("<b>경고: %1 의 호스트 키가 바뀌었습니다!</b>").arg(hostText.toHtmlEscaped()));
            box.setInformativeText(QStringLiteral(
                "known_hosts 에 저장된 키와 서버가 보낸 키가 다릅니다. 서버를 재설치했을 수도 있지만, "
                "중간자 공격(MITM)일 가능성도 있습니다.\n\n%1\n%2\n\n"
                "확실하지 않다면 연결하지 마세요. (키를 바꾸려면 known_hosts 에서 해당 항목을 직접 지우세요.)")
                                       .arg(info.keyType, info.fingerprint));
            QPushButton *once = box.addButton(QStringLiteral("이번만 연결"), QMessageBox::DestructiveRole);
            QPushButton *cancel = box.addButton(QStringLiteral("연결 취소"), QMessageBox::RejectRole);
            box.setDefaultButton(cancel);
            box.exec();
            result = box.clickedButton() == once ? HostKeyDecision::AcceptOnce : HostKeyDecision::Reject;
        } else {
            box.setIcon(QMessageBox::Question);
            box.setText(QStringLiteral("<b>처음 접속하는 서버입니다: %1</b>").arg(hostText.toHtmlEscaped()));
            box.setInformativeText(QStringLiteral(
                "서버의 호스트 키 지문을 확인하세요.\n\n%1\n%2\n\n이 서버를 신뢰하고 계속하시겠습니까?")
                                       .arg(info.keyType, info.fingerprint));
            QPushButton *save = box.addButton(QStringLiteral("신뢰하고 저장"), QMessageBox::AcceptRole);
            QPushButton *once = box.addButton(QStringLiteral("이번만 연결"), QMessageBox::ActionRole);
            box.addButton(QStringLiteral("취소"), QMessageBox::RejectRole);
            box.setDefaultButton(save);
            box.exec();
            if (box.clickedButton() == save)
                result = HostKeyDecision::AcceptAndSave;
            else if (box.clickedButton() == once)
                result = HostKeyDecision::AcceptOnce;
        }
    });
    return result;
}

bool GuiPrompter::askSecret(const QString &title, const QString &label, QString *out)
{
    bool ok = false;
    QString value;
    runOnGui([&] {
        value = QInputDialog::getText(m_parent, title, label, QLineEdit::Password, QString(), &ok);
    });
    if (ok && out)
        *out = value;
    return ok;
}
