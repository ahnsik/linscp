#pragma once

#include "term/TerminalBackend.h"

#include <memory>

// Local shell in a pseudo terminal:
//   Linux / macOS : forkpty() + $SHELL (login shell)
//   Windows       : ConPTY (Windows 10 1809+) + PowerShell (override with LINSCP_SHELL)
class LocalPty : public TerminalBackend {
    Q_OBJECT
public:
    explicit LocalPty(const QString &workDir, QObject *parent = nullptr);
    ~LocalPty() override;

    bool start(int cols, int rows, QString *error) override;
    void write(const QByteArray &data) override;
    void resize(int cols, int rows) override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    QString m_workDir;
};
