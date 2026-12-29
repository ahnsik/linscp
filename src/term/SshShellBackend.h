#pragma once

#include "core/SiteStore.h"
#include "term/TerminalBackend.h"

class Prompter;
class SshShellThread;

// Interactive shell on the remote host (own SSH connection, PTY "xterm-256color").
class SshShellBackend : public TerminalBackend {
    Q_OBJECT
public:
    SshShellBackend(const SessionConfig &cfg, Prompter *prompter, QObject *parent = nullptr);
    ~SshShellBackend() override;

    bool start(int cols, int rows, QString *error) override;
    void write(const QByteArray &data) override;
    void resize(int cols, int rows) override;

private:
    SessionConfig   m_cfg;
    Prompter       *m_prompter;
    SshShellThread *m_thread = nullptr;
};
