#pragma once

#include <QDialog>

class QLabel;
class QPlainTextEdit;

// Built-in text editor for small files (local or remote). Saving emits saveRequested.
class TextEditorDialog : public QDialog {
    Q_OBJECT
public:
    TextEditorDialog(const QString &path, const QByteArray &data, bool remote, QWidget *parent = nullptr);

Q_SIGNALS:
    void saveRequested(const QByteArray &data);

protected:
    void closeEvent(QCloseEvent *e) override;
    void reject() override;

private:
    bool save();
    bool confirmDiscard();

    QPlainTextEdit *m_edit;
    QLabel         *m_status;
    QString         m_path;
    bool            m_crlf = false;
};
