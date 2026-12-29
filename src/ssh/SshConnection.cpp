#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <arpa/inet.h>
#  include <cerrno>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

#include "ssh/SshConnection.h"

#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>

#include <cstdlib>
#include <cstring>

namespace {

#ifdef _WIN32
using sock_t = SOCKET;
const sock_t kBadSocket = INVALID_SOCKET;
void closeSocket(sock_t s) { ::closesocket(s); }
#else
using sock_t = int;
const sock_t kBadSocket = -1;
void closeSocket(sock_t s) { ::close(s); }
#endif

constexpr int kConnectTimeoutMs = 15000;
constexpr long kSessionTimeoutMs = 30000;

// Host keys the user accepted during this run ("accept once"), shared by all
// connections so the browse / transfer / shell connections ask only once.
QMutex &acceptMutex() { static QMutex m; return m; }
QSet<QString> &acceptedOnce() { static QSet<QString> s; return s; }

QString knownHostsPath() { return QDir::homePath() + QStringLiteral("/.ssh/known_hosts"); }

bool connectWithTimeout(sock_t s, const sockaddr *addr, int len, int timeoutMs)
{
#ifdef _WIN32
    u_long nb = 1;
    ::ioctlsocket(s, FIONBIO, &nb);
    int rc = ::connect(s, addr, len);
    if (rc == SOCKET_ERROR && ::WSAGetLastError() != WSAEWOULDBLOCK)
        return false;
#else
    const int flags = ::fcntl(s, F_GETFL, 0);
    ::fcntl(s, F_SETFL, flags | O_NONBLOCK);
    int rc = ::connect(s, addr, static_cast<socklen_t>(len));
    if (rc < 0 && errno != EINPROGRESS)
        return false;
#endif
    if (rc != 0) {
        fd_set wfds, efds;
        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(s, &wfds);
        FD_SET(s, &efds);
        timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        rc = ::select(static_cast<int>(s) + 1, nullptr, &wfds, &efds, &tv);
        if (rc <= 0)
            return false;
        int soErr = 0;
        socklen_t soLen = sizeof soErr;
        ::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&soErr), &soLen);
        if (soErr != 0)
            return false;
    }
#ifdef _WIN32
    nb = 0;
    ::ioctlsocket(s, FIONBIO, &nb);
#else
    ::fcntl(s, F_SETFL, flags);
#endif
    return true;
}

sock_t connectTcp(const QString &host, int port, QString *error)
{
    addrinfo hints;
    std::memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo *res = nullptr;
    const QByteArray h = host.toUtf8();
    const QByteArray p = QByteArray::number(port);
    if (::getaddrinfo(h.constData(), p.constData(), &hints, &res) != 0 || !res) {
        *error = QStringLiteral("호스트 이름을 찾을 수 없습니다: %1").arg(host);
        return kBadSocket;
    }

    sock_t s = kBadSocket;
    for (addrinfo *ai = res; ai; ai = ai->ai_next) {
        s = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == kBadSocket)
            continue;
        if (connectWithTimeout(s, ai->ai_addr, static_cast<int>(ai->ai_addrlen), kConnectTimeoutMs))
            break;
        closeSocket(s);
        s = kBadSocket;
    }
    ::freeaddrinfo(res);

    if (s == kBadSocket) {
        *error = QStringLiteral("%1:%2 에 연결할 수 없습니다 (연결 거부 또는 시간 초과)").arg(host).arg(port);
        return kBadSocket;
    }
    int one = 1;
    ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof one);
    return s;
}

struct KeyTypeInfo { int knownHostBit; const char *name; };

KeyTypeInfo keyTypeInfo(int hostKeyType)
{
    switch (hostKeyType) {
    case LIBSSH2_HOSTKEY_TYPE_RSA: return {LIBSSH2_KNOWNHOST_KEY_SSHRSA, "ssh-rsa"};
    case LIBSSH2_HOSTKEY_TYPE_DSS: return {LIBSSH2_KNOWNHOST_KEY_SSHDSS, "ssh-dss"};
#ifdef LIBSSH2_HOSTKEY_TYPE_ECDSA_256
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_256: return {LIBSSH2_KNOWNHOST_KEY_ECDSA_256, "ecdsa-sha2-nistp256"};
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_384: return {LIBSSH2_KNOWNHOST_KEY_ECDSA_384, "ecdsa-sha2-nistp384"};
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: return {LIBSSH2_KNOWNHOST_KEY_ECDSA_521, "ecdsa-sha2-nistp521"};
#endif
#ifdef LIBSSH2_HOSTKEY_TYPE_ED25519
    case LIBSSH2_HOSTKEY_TYPE_ED25519: return {LIBSSH2_KNOWNHOST_KEY_ED25519, "ssh-ed25519"};
#endif
    default: return {LIBSSH2_KNOWNHOST_KEY_UNKNOWN, "unknown"};
    }
}

// keyboard-interactive: answer password prompts with the session password,
// ask the user for anything else (OTP etc.).
struct KbdContext {
    SshConnection *conn = nullptr;
    Prompter      *prompter = nullptr;
    QString        password;
    bool           cancelled = false;
};
thread_local KbdContext *t_kbd = nullptr;

LIBSSH2_USERAUTH_KBDINT_RESPONSE_FUNC(kbdCallback)
{
    (void)name; (void)name_len; (void)instruction; (void)instruction_len; (void)abstract;
    for (int i = 0; i < num_prompts; ++i) {
        const QString prompt = QString::fromUtf8(reinterpret_cast<const char *>(prompts[i].text),
                                                 static_cast<int>(prompts[i].length)).trimmed();
        QString answer;
        if (t_kbd) {
            if (prompt.contains(QLatin1String("assword"), Qt::CaseInsensitive) && !t_kbd->password.isEmpty())
                answer = t_kbd->password;
            else if (t_kbd->prompter && !t_kbd->cancelled
                     && !t_kbd->prompter->askSecret(QStringLiteral("서버 인증"), prompt, &answer))
                t_kbd->cancelled = true;
        }
        const QByteArray a = answer.toUtf8();
        char *buf = static_cast<char *>(std::malloc(static_cast<size_t>(a.size()) + 1));
        if (buf) {
            std::memcpy(buf, a.constData(), static_cast<size_t>(a.size()));
            buf[a.size()] = '\0';
        }
        responses[i].text = buf;
        responses[i].length = buf ? static_cast<unsigned int>(a.size()) : 0;
    }
}

} // namespace

// ---------------------------------------------------------------------------

void SshConnection::globalInit()
{
#ifdef _WIN32
    WSADATA wsa;
    ::WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    libssh2_init(0);
}

void SshConnection::globalCleanup()
{
    libssh2_exit();
#ifdef _WIN32
    ::WSACleanup();
#endif
}

SshConnection::SshConnection(const SessionConfig &cfg, Prompter *prompter)
    : m_cfg(cfg), m_prompter(prompter)
{
}

SshConnection::~SshConnection()
{
    close();
}

bool SshConnection::open(QString *error)
{
    close();
    QString err;
    const sock_t s = connectTcp(m_cfg.host, m_cfg.port, &err);
    if (s == kBadSocket) {
        if (error) *error = err;
        return false;
    }
    m_socket = static_cast<qintptr>(s);

    m_session = libssh2_session_init_ex(nullptr, nullptr, nullptr, this);
    if (!m_session) {
        if (error) *error = QStringLiteral("SSH 세션을 만들 수 없습니다");
        close();
        return false;
    }
    libssh2_session_set_blocking(m_session, 1);
    libssh2_session_set_timeout(m_session, kSessionTimeoutMs);

    if (libssh2_session_handshake(m_session, static_cast<libssh2_socket_t>(s)) != 0) {
        if (error) *error = QStringLiteral("SSH 핸드셰이크 실패: %1").arg(lastError());
        close();
        return false;
    }
    // Must come after the handshake: configured earlier, libssh2 1.11 fails the
    // key exchange with OpenSSH 9.x servers ("Unable to exchange encryption keys").
    libssh2_keepalive_config(m_session, 1, 30);
    if (!verifyHostKey(error) || !authenticate(error)) {
        close();
        return false;
    }
    return true;
}

void SshConnection::close()
{
    if (m_session) {
        libssh2_session_disconnect(m_session, "LinSCP: session closed");
        libssh2_session_free(m_session);
        m_session = nullptr;
    }
    if (m_socket != -1) {
        closeSocket(static_cast<sock_t>(m_socket));
        m_socket = -1;
    }
}

QString SshConnection::lastError() const
{
    if (!m_session)
        return QStringLiteral("연결되지 않음");
    char *msg = nullptr;
    int len = 0;
    const int code = libssh2_session_last_error(m_session, &msg, &len, 0);
    return QStringLiteral("%1 (%2)").arg(QString::fromUtf8(msg, len)).arg(code);
}

bool SshConnection::socketBroken() const
{
    if (!m_session)
        return true;
    switch (libssh2_session_last_errno(m_session)) {
    case LIBSSH2_ERROR_SOCKET_SEND:
    case LIBSSH2_ERROR_SOCKET_RECV:
    case LIBSSH2_ERROR_SOCKET_DISCONNECT:
    case LIBSSH2_ERROR_SOCKET_TIMEOUT:
    case LIBSSH2_ERROR_TIMEOUT:
        return true;
    default:
        return false;
    }
}

bool SshConnection::waitSocket(int timeoutMs) const
{
    if (m_socket == -1 || !m_session)
        return false;
    const sock_t s = static_cast<sock_t>(m_socket);
    fd_set rfds, wfds;
    FD_ZERO(&rfds);
    FD_ZERO(&wfds);
    const int dir = libssh2_session_block_directions(m_session);
    if (dir == 0 || (dir & LIBSSH2_SESSION_BLOCK_INBOUND))
        FD_SET(s, &rfds);
    if (dir & LIBSSH2_SESSION_BLOCK_OUTBOUND)
        FD_SET(s, &wfds);
    timeval tv;
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    return ::select(static_cast<int>(s) + 1, &rfds, &wfds, nullptr, &tv) > 0;
}

QString SshConnection::serverBanner() const
{
    const char *b = m_session ? libssh2_session_banner_get(m_session) : nullptr;
    return b ? QString::fromUtf8(b) : QString();
}

QString SshConnection::cipher() const
{
    const char *c = m_session ? libssh2_session_methods(m_session, LIBSSH2_METHOD_CRYPT_CS) : nullptr;
    return c ? QString::fromLatin1(c) : QString();
}

QString SshConnection::kex() const
{
    const char *c = m_session ? libssh2_session_methods(m_session, LIBSSH2_METHOD_KEX) : nullptr;
    return c ? QString::fromLatin1(c) : QString();
}

bool SshConnection::verifyHostKey(QString *error)
{
    size_t len = 0;
    int type = 0;
    const char *key = libssh2_session_hostkey(m_session, &len, &type);
    if (!key) {
        if (error) *error = QStringLiteral("서버 호스트 키를 가져올 수 없습니다");
        return false;
    }
    const KeyTypeInfo kt = keyTypeInfo(type);
    m_hostKeyType = QString::fromLatin1(kt.name);
    const char *hash = libssh2_hostkey_hash(m_session, LIBSSH2_HOSTKEY_HASH_SHA256);
    m_fingerprint = hash ? QStringLiteral("SHA256:")
                               + QString::fromLatin1(QByteArray(hash, 32).toBase64(QByteArray::OmitTrailingEquals))
                         : QStringLiteral("(알 수 없음)");

    LIBSSH2_KNOWNHOSTS *nh = libssh2_knownhost_init(m_session);
    if (!nh) {
        if (error) *error = QStringLiteral("known_hosts 처리를 초기화할 수 없습니다");
        return false;
    }
    const QString khPath = knownHostsPath();
    const QByteArray khFile = QFile::encodeName(khPath);
    if (QFile::exists(khPath))
        libssh2_knownhost_readfile(nh, khFile.constData(), LIBSSH2_KNOWNHOST_FILE_OPENSSH);

    const QByteArray host = m_cfg.host.toUtf8();
    const int typeMask = LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW | kt.knownHostBit;
    struct libssh2_knownhost *found = nullptr;
    const int check = libssh2_knownhost_checkp(nh, host.constData(), m_cfg.port, key, len, typeMask, &found);

    if (check == LIBSSH2_KNOWNHOST_CHECK_MATCH) {
        libssh2_knownhost_free(nh);
        return true;
    }

    const QString cacheKey = QStringLiteral("%1:%2|%3").arg(m_cfg.host).arg(m_cfg.port).arg(m_fingerprint);
    {
        QMutexLocker lock(&acceptMutex());
        if (acceptedOnce().contains(cacheKey)) {
            libssh2_knownhost_free(nh);
            return true;
        }
    }

    HostKeyInfo info;
    info.host = m_cfg.host;
    info.port = m_cfg.port;
    info.keyType = m_hostKeyType;
    info.fingerprint = m_fingerprint;
    info.mismatch = (check == LIBSSH2_KNOWNHOST_CHECK_MISMATCH);

    const Prompter::HostKeyDecision decision =
        m_prompter ? m_prompter->confirmHostKey(info) : Prompter::HostKeyDecision::Reject;

    if (decision == Prompter::HostKeyDecision::Reject) {
        libssh2_knownhost_free(nh);
        if (error)
            *error = info.mismatch
                ? QStringLiteral("서버의 호스트 키가 known_hosts 에 저장된 키와 다릅니다. 보안을 위해 연결을 중단했습니다.")
                : QStringLiteral("호스트 키를 신뢰하지 않아 연결을 취소했습니다.");
        return false;
    }

    // Append a single line ourselves instead of libssh2_knownhost_writefile(),
    // which would rewrite the file and drop entries libssh2 cannot parse.
    if (decision == Prompter::HostKeyDecision::AcceptAndSave && !info.mismatch) {
        const QByteArray entryHost = m_cfg.port == 22 ? host : "[" + host + "]:" + QByteArray::number(m_cfg.port);
        static const char comment[] = "added-by-LinSCP";
        struct libssh2_knownhost *added = nullptr;
        if (libssh2_knownhost_addc(nh, entryHost.constData(), nullptr, key, len, comment, sizeof comment - 1,
                                   typeMask, &added) == 0 && added) {
            char line[8192];
            size_t outLen = 0;
            if (libssh2_knownhost_writeline(nh, added, line, sizeof line, &outLen, LIBSSH2_KNOWNHOST_FILE_OPENSSH) == 0) {
                QDir().mkpath(QDir::homePath() + QStringLiteral("/.ssh"));
                QFile f(khPath);
                if (f.open(QIODevice::Append)) {
                    if (f.size() > 0) {
                        // make sure the previous last line is terminated
                        QFile r(khPath);
                        if (r.open(QIODevice::ReadOnly) && r.seek(r.size() - 1) && r.read(1) != "\n")
                            f.write("\n");
                    }
                    f.write(line, static_cast<qint64>(outLen));
                }
            }
        }
    }
    libssh2_knownhost_free(nh);

    QMutexLocker lock(&acceptMutex());
    acceptedOnce().insert(cacheKey);
    return true;
}

bool SshConnection::tryAgent(const QByteArray &user)
{
    LIBSSH2_AGENT *agent = libssh2_agent_init(m_session);
    if (!agent)
        return false;
    bool ok = false;
    if (libssh2_agent_connect(agent) == 0) {
        if (libssh2_agent_list_identities(agent) == 0) {
            struct libssh2_agent_publickey *id = nullptr, *prev = nullptr;
            while (libssh2_agent_get_identity(agent, &id, prev) == 0) {
                if (libssh2_agent_userauth(agent, user.constData(), id) == 0) {
                    ok = true;
                    break;
                }
                prev = id;
            }
        }
        libssh2_agent_disconnect(agent);
    }
    libssh2_agent_free(agent);
    return ok;
}

bool SshConnection::tryKeyFile(const QByteArray &user, const QString &keyFile, bool explicitKey)
{
    if (!QFile::exists(keyFile))
        return false;
    const QByteArray priv = QFile::encodeName(keyFile);
    const QString pubPath = keyFile + QStringLiteral(".pub");
    const QByteArray pub = QFile::exists(pubPath) ? QFile::encodeName(pubPath) : QByteArray();

    const int attempts = explicitKey ? 3 : 2;
    for (int i = 0; i < attempts; ++i) {
        const QByteArray pass = m_cfg.passphrase.toUtf8();
        const int rc = libssh2_userauth_publickey_fromfile_ex(
            m_session, user.constData(), static_cast<unsigned int>(user.size()),
            pub.isEmpty() ? nullptr : pub.constData(), priv.constData(), pass.constData());
        if (rc == 0)
            return true;
        // LIBSSH2_ERROR_FILE: wrong passphrase or unsupported key format.
        if (rc != LIBSSH2_ERROR_FILE || !m_prompter)
            return false;
        QString pp;
        if (!m_prompter->askSecret(QStringLiteral("개인 키 암호"),
                                   QStringLiteral("개인 키의 암호를 입력하세요:\n%1").arg(keyFile), &pp))
            return false;
        m_cfg.passphrase = pp;
    }
    return false;
}

bool SshConnection::authenticate(QString *error)
{
    const QByteArray user = m_cfg.user.toUtf8();
    const char *list = libssh2_userauth_list(m_session, user.constData(), static_cast<unsigned int>(user.size()));
    if (!list) {
        if (libssh2_userauth_authenticated(m_session))
            return true;
        if (error) *error = QStringLiteral("인증 방법을 가져올 수 없습니다: %1").arg(lastError());
        return false;
    }
    const QString methods = QString::fromLatin1(list);

    if (methods.contains(QLatin1String("publickey"))) {
        if (!m_cfg.keyFile.isEmpty() && tryKeyFile(user, m_cfg.keyFile, true))
            return true;
        if (tryAgent(user))
            return true;
        if (m_cfg.keyFile.isEmpty()) {
            for (const char *name : {"id_ed25519", "id_ecdsa", "id_rsa"}) {
                if (tryKeyFile(user, QDir::homePath() + QStringLiteral("/.ssh/") + QLatin1String(name), false))
                    return true;
            }
        }
    }

    if (methods.contains(QLatin1String("password"))) {
        for (int attempt = 0; attempt < 3; ++attempt) {
            QString pw = m_cfg.password;
            if (pw.isEmpty()) {
                if (!m_prompter || !m_prompter->askSecret(
                        QStringLiteral("비밀번호"),
                        QStringLiteral("%1@%2 의 비밀번호:").arg(m_cfg.user, m_cfg.host), &pw)) {
                    if (error) *error = QStringLiteral("인증이 취소되었습니다.");
                    return false;
                }
            }
            const QByteArray p = pw.toUtf8();
            const int rc = libssh2_userauth_password_ex(m_session, user.constData(), static_cast<unsigned int>(user.size()),
                                                        p.constData(), static_cast<unsigned int>(p.size()), nullptr);
            if (rc == 0) {
                m_cfg.password = pw;
                return true;
            }
            m_cfg.password.clear();
            if (rc != LIBSSH2_ERROR_AUTHENTICATION_FAILED)
                break;
        }
    }

    if (methods.contains(QLatin1String("keyboard-interactive"))) {
        KbdContext ctx;
        ctx.conn = this;
        ctx.prompter = m_prompter;
        ctx.password = m_cfg.password;
        if (ctx.password.isEmpty() && m_prompter
            && !m_prompter->askSecret(QStringLiteral("비밀번호"),
                                      QStringLiteral("%1@%2 의 비밀번호:").arg(m_cfg.user, m_cfg.host), &ctx.password)) {
            if (error) *error = QStringLiteral("인증이 취소되었습니다.");
            return false;
        }
        t_kbd = &ctx;
        const int rc = libssh2_userauth_keyboard_interactive_ex(
            m_session, user.constData(), static_cast<unsigned int>(user.size()), &kbdCallback);
        t_kbd = nullptr;
        if (rc == 0) {
            m_cfg.password = ctx.password;
            return true;
        }
    }

    if (error)
        *error = QStringLiteral("인증에 실패했습니다. (서버가 허용하는 방법: %1)").arg(methods);
    return false;
}

int SshConnection::exec(const QString &command, QByteArray *out, QByteArray *err, QString *error)
{
    LIBSSH2_CHANNEL *ch = libssh2_channel_open_session(m_session);
    if (!ch) {
        if (error) *error = lastError();
        return -1;
    }
    const QByteArray cmd = command.toUtf8();
    if (libssh2_channel_exec(ch, cmd.constData()) != 0) {
        if (error) *error = lastError();
        libssh2_channel_free(ch);
        return -1;
    }
    char buf[32768];
    for (;;) {
        const ssize_t n = libssh2_channel_read(ch, buf, sizeof buf);
        if (n > 0) {
            if (out) out->append(buf, static_cast<int>(n));
            continue;
        }
        if (n < 0 && error)
            *error = lastError();
        break;
    }
    for (;;) {
        const ssize_t n = libssh2_channel_read_stderr(ch, buf, sizeof buf);
        if (n > 0) {
            if (err) err->append(buf, static_cast<int>(n));
            continue;
        }
        break;
    }
    libssh2_channel_close(ch);
    libssh2_channel_wait_closed(ch);
    const int status = libssh2_channel_get_exit_status(ch);
    libssh2_channel_free(ch);
    return status;
}
