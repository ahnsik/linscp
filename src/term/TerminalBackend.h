#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

// Byte stream behind a terminal widget: a local pseudo terminal or an SSH shell channel.
class TerminalBackend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~TerminalBackend() override = default;

    virtual bool start(int cols, int rows, QString *error) = 0;
    virtual void write(const QByteArray &data) = 0;
    virtual void resize(int cols, int rows) = 0;

Q_SIGNALS:
    void dataReceived(const QByteArray &data);
    void finished(const QString &message);
};
