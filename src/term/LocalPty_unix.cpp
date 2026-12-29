#include "term/LocalPty.h"

#include <QDir>
#include <QFile>
#include <QSocketNotifier>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#if defined(__APPLE__)
#  include <util.h>
#elif defined(__FreeBSD__)
#  include <libutil.h>
#else
#  include <pty.h>
#endif

struct LocalPty::Impl {
    int              master = -1;
    pid_t            pid = -1;
    QSocketNotifier *notifier = nullptr;
    bool             done = false;
};

LocalPty::LocalPty(const QString &workDir, QObject *parent)
    : TerminalBackend(parent), d(std::make_unique<Impl>()), m_workDir(workDir)
{
}

LocalPty::~LocalPty()
{
    if (d->notifier)
        d->notifier->setEnabled(false);
    if (d->pid > 0) {
        ::kill(d->pid, SIGHUP);
        int status = 0;
        bool reaped = false;
        for (int i = 0; i < 20 && !reaped; ++i) {
            if (::waitpid(d->pid, &status, WNOHANG) == d->pid)
                reaped = true;
            else
                ::usleep(10000);
        }
        if (!reaped) {
            ::kill(d->pid, SIGKILL);
            ::waitpid(d->pid, &status, 0);
        }
    }
    if (d->master >= 0)
        ::close(d->master);
}

bool LocalPty::start(int cols, int rows, QString *error)
{
    // Prepare everything before fork(): only async-signal-safe calls in the child.
    QByteArray shell = qgetenv("LINSCP_SHELL");
    if (shell.isEmpty())
        shell = qgetenv("SHELL");
    if (shell.isEmpty()) {
        if (const passwd *pw = ::getpwuid(::getuid()))
            shell = pw->pw_shell;
    }
    if (shell.isEmpty() || !QFile::exists(QString::fromLocal8Bit(shell)))
        shell = "/bin/sh";
    const QByteArray argv0 = "-" + shell.mid(shell.lastIndexOf('/') + 1);   // login shell
    const QByteArray dir = QFile::encodeName(m_workDir.isEmpty() ? QDir::homePath() : m_workDir);

    winsize ws{};
    ws.ws_col = static_cast<unsigned short>(cols);
    ws.ws_row = static_cast<unsigned short>(rows);

    int master = -1;
    const pid_t pid = ::forkpty(&master, nullptr, nullptr, &ws);
    if (pid < 0) {
        if (error) *error = QStringLiteral("가상 터미널을 만들 수 없습니다 (forkpty 실패)");
        return false;
    }
    if (pid == 0) {
        if (::chdir(dir.constData()) != 0)
            (void)::chdir("/");
        ::setenv("TERM", "xterm-256color", 1);
        ::setenv("COLORTERM", "truecolor", 1);
        ::setenv("TERM_PROGRAM", "LinSCP", 1);
        ::execl(shell.constData(), argv0.constData(), static_cast<char *>(nullptr));
        ::_exit(127);
    }

    d->master = master;
    d->pid = pid;
    ::fcntl(master, F_SETFL, ::fcntl(master, F_GETFL) | O_NONBLOCK);
    ::fcntl(master, F_SETFD, FD_CLOEXEC);

    d->notifier = new QSocketNotifier(master, QSocketNotifier::Read, this);
    connect(d->notifier, &QSocketNotifier::activated, this, [this] {
        char buf[16384];
        for (;;) {
            const ssize_t n = ::read(d->master, buf, sizeof buf);
            if (n > 0) {
                Q_EMIT dataReceived(QByteArray(buf, static_cast<int>(n)));
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EINTR))
                return;
            // EOF / EIO: the shell has exited.
            d->notifier->setEnabled(false);
            int status = 0;
            QString msg = QStringLiteral("셸이 종료되었습니다.");
            if (::waitpid(d->pid, &status, WNOHANG) == d->pid) {
                d->pid = -1;
                if (WIFEXITED(status))
                    msg = QStringLiteral("셸이 종료되었습니다 (종료 코드 %1).").arg(WEXITSTATUS(status));
            }
            if (!d->done) {
                d->done = true;
                Q_EMIT finished(msg);
            }
            return;
        }
    });
    return true;
}

void LocalPty::write(const QByteArray &data)
{
    if (d->master < 0)
        return;
    const char *p = data.constData();
    qint64 left = data.size();
    int spins = 0;
    while (left > 0) {
        const ssize_t n = ::write(d->master, p, static_cast<size_t>(left));
        if (n > 0) {
            p += n;
            left -= n;
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EINTR) && ++spins < 200) {
            ::usleep(1000);
            continue;
        }
        break;
    }
}

void LocalPty::resize(int cols, int rows)
{
    if (d->master < 0)
        return;
    winsize ws{};
    ws.ws_col = static_cast<unsigned short>(cols);
    ws.ws_row = static_cast<unsigned short>(rows);
    ::ioctl(d->master, TIOCSWINSZ, &ws);
}
