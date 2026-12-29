#pragma once

#include "ssh/Prompter.h"

#include <QObject>
#include <QPointer>

class QWidget;

// Prompter that shows Qt dialogs on the GUI thread. Worker threads calling it
// block (Qt::BlockingQueuedConnection) until the user answers.
class GuiPrompter : public QObject, public Prompter {
    Q_OBJECT
public:
    explicit GuiPrompter(QWidget *dialogParent, QObject *parent = nullptr);

    HostKeyDecision confirmHostKey(const HostKeyInfo &info) override;
    bool askSecret(const QString &title, const QString &label, QString *out) override;

private:
    template <typename F> void runOnGui(F &&f);
    QPointer<QWidget> m_parent;
};
