#pragma once

#include "core/SiteStore.h"
#include "ssh/Prompter.h"

#include <QByteArray>
#include <QString>

#include <libssh2.h>

// One TCP connection + authenticated libssh2 session.
// Not thread-safe: an instance must only be used by the thread that opened it.
class SshConnection {
public:
    SshConnection(const SessionConfig &cfg, Prompter *prompter);
    ~SshConnection();

    SshConnection(const SshConnection &) = delete;
    SshConnection &operator=(const SshConnection &) = delete;

    bool open(QString *error);
    void close();
    bool isOpen() const { return m_session != nullptr; }

    LIBSSH2_SESSION *session() const { return m_session; }
    const SessionConfig &config() const { return m_cfg; }   // password filled in if it was asked

    // Blocks until the socket is ready in the direction libssh2 is waiting for.
    bool waitSocket(int timeoutMs) const;

    // Runs a command through an exec channel (blocking mode). Returns exit status or -1.
    int exec(const QString &command, QByteArray *out, QByteArray *err = nullptr, QString *error = nullptr);

    QString lastError() const;
    bool socketBroken() const;      // true when the last error was a socket / timeout error

    QString serverBanner() const;
    QString cipher() const;
    QString kex() const;
    QString hostKeyType() const { return m_hostKeyType; }
    QString fingerprint() const { return m_fingerprint; }

    static void globalInit();
    static void globalCleanup();

private:
    bool verifyHostKey(QString *error);
    bool authenticate(QString *error);
    bool tryAgent(const QByteArray &user);
    bool tryKeyFile(const QByteArray &user, const QString &keyFile, bool explicitKey);

    SessionConfig    m_cfg;
    Prompter        *m_prompter = nullptr;
    LIBSSH2_SESSION *m_session  = nullptr;
    qintptr          m_socket   = -1;
    QString          m_hostKeyType;
    QString          m_fingerprint;
};
