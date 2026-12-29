#include "term/SshShellBackend.h"

#include "ssh/SshConnection.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QThread>

// Worker thread that owns the SSH connection of the terminal. libssh2 runs in
// non-blocking mode here so reads, writes and window-size changes interleave.
class SshShellThread : public QThread {
public:
    SshShellThread(const SessionConfig &cfg, Prompter *prompter, SshShellBackend *owner, int cols, int rows)
        : m_cfg(cfg), m_prompter(prompter), m_owner(owner), m_cols(cols), m_rows(rows) {}

    void write(const QByteArray &data)
    {
        QMutexLocker lock(&m_mutex);
        m_pending += data;
    }

    void resize(int cols, int rows)
    {
        QMutexLocker lock(&m_mutex);
        m_cols = cols;
        m_rows = rows;
        m_resize = true;
    }

protected:
    void run() override
    {
        SshConnection conn(m_cfg, m_prompter);
        QString err;
        emitData(QStringLiteral("\x1b[90m%1@%2:%3 에 연결하는 중...\x1b[0m\r\n")
                     .arg(m_cfg.user, m_cfg.host).arg(m_cfg.port).toUtf8());
        if (!conn.open(&err)) {
            emitFinished(QStringLiteral("SSH 연결 실패: %1").arg(err));
            return;
        }
        LIBSSH2_SESSION *s = conn.session();
        LIBSSH2_CHANNEL *ch = libssh2_channel_open_session(s);
        if (!ch) {
            emitFinished(QStringLiteral("SSH 채널을 열 수 없습니다: %1").arg(conn.lastError()));
            return;
        }
        int cols, rows;
        {
            QMutexLocker lock(&m_mutex);
            cols = m_cols;
            rows = m_rows;
            m_resize = false;
        }
        static const char term[] = "xterm-256color";
        if (libssh2_channel_request_pty_ex(ch, term, sizeof term - 1, nullptr, 0, cols, rows, 0, 0) != 0
            || libssh2_channel_shell(ch) != 0) {
            emitFinished(QStringLiteral("원격 셸을 시작할 수 없습니다: %1").arg(conn.lastError()));
            libssh2_channel_free(ch);
            return;
        }
        libssh2_session_set_blocking(s, 0);

        QString endMessage = QStringLiteral("SSH 세션이 종료되었습니다.");
        QElapsedTimer keepalive;
        keepalive.start();
        char buf[16384];

        while (!isInterruptionRequested()) {
            QByteArray out;
            bool doResize = false;
            {
                QMutexLocker lock(&m_mutex);
                out.swap(m_pending);
                if (m_resize) {
                    doResize = true;
                    cols = m_cols;
                    rows = m_rows;
                    m_resize = false;
                }
            }
            if (doResize) {
                int rc;
                while ((rc = libssh2_channel_request_pty_size(ch, cols, rows)) == LIBSSH2_ERROR_EAGAIN
                       && !isInterruptionRequested())
                    conn.waitSocket(50);
            }
            bool failed = false;
            qint64 off = 0;
            while (off < out.size() && !isInterruptionRequested()) {
                const ssize_t w = libssh2_channel_write(ch, out.constData() + off, static_cast<size_t>(out.size() - off));
                if (w == LIBSSH2_ERROR_EAGAIN) {
                    conn.waitSocket(50);
                    continue;
                }
                if (w < 0) {
                    endMessage = QStringLiteral("SSH 쓰기 오류: %1").arg(conn.lastError());
                    failed = true;
                    break;
                }
                off += w;
            }
            if (failed)
                break;

            bool got = false;
            for (int stream = 0; stream < 2 && !failed; ++stream) {
                for (;;) {
                    const ssize_t n = libssh2_channel_read_ex(ch, stream, buf, sizeof buf);
                    if (n > 0) {
                        emitData(QByteArray(buf, static_cast<int>(n)));
                        got = true;
                        continue;
                    }
                    if (n < 0 && n != LIBSSH2_ERROR_EAGAIN) {
                        endMessage = QStringLiteral("SSH 읽기 오류: %1").arg(conn.lastError());
                        failed = true;
                    }
                    break;
                }
            }
            if (failed || libssh2_channel_eof(ch))
                break;

            if (keepalive.elapsed() > 20000) {
                int next = 0;
                libssh2_keepalive_send(s, &next);
                keepalive.restart();
            }
            if (!got)
                conn.waitSocket(30);
        }

        if (!isInterruptionRequested()) {
            const int status = libssh2_channel_get_exit_status(ch);
            if (status > 0)
                endMessage = QStringLiteral("SSH 세션이 종료되었습니다 (종료 코드 %1).").arg(status);
        }
        libssh2_session_set_blocking(s, 1);
        libssh2_session_set_timeout(s, 3000);
        libssh2_channel_close(ch);
        libssh2_channel_free(ch);
        conn.close();
        if (!isInterruptionRequested())
            emitFinished(endMessage);
    }

private:
    void emitData(const QByteArray &data)
    {
        QPointer<SshShellBackend> o = m_owner;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [o, data] {
            if (o) Q_EMIT o->dataReceived(data);
        }, Qt::QueuedConnection);
    }
    void emitFinished(const QString &msg)
    {
        QPointer<SshShellBackend> o = m_owner;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [o, msg] {
            if (o) Q_EMIT o->finished(msg);
        }, Qt::QueuedConnection);
    }

    SessionConfig             m_cfg;
    Prompter                 *m_prompter;
    QPointer<SshShellBackend> m_owner;
    QMutex                    m_mutex;
    QByteArray                m_pending;
    int                       m_cols;
    int                       m_rows;
    bool                      m_resize = false;
};

SshShellBackend::SshShellBackend(const SessionConfig &cfg, Prompter *prompter, QObject *parent)
    : TerminalBackend(parent), m_cfg(cfg), m_prompter(prompter)
{
}

SshShellBackend::~SshShellBackend()
{
    if (!m_thread)
        return;
    m_thread->requestInterruption();
    if (!m_thread->wait(4000)) {
        // Still blocked in a network call: let it finish and clean up by itself.
        QObject::connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
        return;
    }
    delete m_thread;
}

bool SshShellBackend::start(int cols, int rows, QString *)
{
    m_thread = new SshShellThread(m_cfg, m_prompter, this, cols, rows);
    m_thread->setObjectName(QStringLiteral("ssh-shell"));
    m_thread->start();
    return true;
}

void SshShellBackend::write(const QByteArray &data)
{
    if (m_thread)
        m_thread->write(data);
}

void SshShellBackend::resize(int cols, int rows)
{
    if (m_thread)
        m_thread->resize(cols, rows);
}
