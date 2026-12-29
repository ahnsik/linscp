#include "ssh/RemoteOps.h"

#include "core/PosixPath.h"

#include <QBuffer>
#include <QIODevice>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cstring>
#include <vector>

namespace {

constexpr size_t kBufSize = 256 * 1024;

QDateTime fromEpoch(quint64 s) { return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(s)); }

quint32 modeFromPerm(const QString &p)   // 9 chars "rwxr-xr-x"
{
    if (p.size() < 9)
        return 0;
    quint32 m = 0;
    for (int i = 0; i < 9; ++i) {
        const QChar c = p.at(i);
        if (c != QLatin1Char('-') && c != QLatin1Char('S') && c != QLatin1Char('T'))
            m |= (0400u >> i);
    }
    const QChar u = p.at(2), g = p.at(5), o = p.at(8);
    if (u == QLatin1Char('s') || u == QLatin1Char('S')) m |= 04000;
    if (g == QLatin1Char('s') || g == QLatin1Char('S')) m |= 02000;
    if (o == QLatin1Char('t') || o == QLatin1Char('T')) m |= 01000;
    return m;
}

FileEntry fromAttrs(const QString &name, const LIBSSH2_SFTP_ATTRIBUTES &a, const char *longEntry)
{
    FileEntry e;
    e.name = name;
    if (a.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) {
        e.mode = static_cast<quint32>(a.permissions & 07777);
        e.isDir = LIBSSH2_SFTP_S_ISDIR(a.permissions);
        e.isLink = LIBSSH2_SFTP_S_ISLNK(a.permissions);
    }
    if ((a.flags & LIBSSH2_SFTP_ATTR_SIZE) && !e.isDir)
        e.size = a.filesize;
    if (a.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) {
        e.mtime = fromEpoch(a.mtime);
        e.atime = fromEpoch(a.atime);
    }
    if (longEntry && *longEntry) {
        static const QRegularExpression ws(QStringLiteral("\\s+"));
        const QStringList f = QString::fromUtf8(longEntry).split(ws, Qt::SkipEmptyParts);
        if (f.size() >= 4) {
            e.owner = f.at(2);
            e.group = f.at(3);
        }
    }
    if (e.owner.isEmpty() && (a.flags & LIBSSH2_SFTP_ATTR_UIDGID)) {
        e.owner = QString::number(a.uid);
        e.group = QString::number(a.gid);
    }
    return e;
}

// Parses one line of `ls -la` output (GNU with --time-style=+%s, or BSD style).
bool parseLsLine(const QString &line, bool gnu, FileEntry *e)
{
    static const QRegularExpression reGnu(QStringLiteral(
        "^([-dlcbpsD?])([rwxsStT-]{9})\\S*\\s+\\d+\\s+(\\S+)\\s+(\\S+)\\s+(\\d+)(?:,\\s*\\d+)?\\s+(\\d+)\\s(.*)$"));
    static const QRegularExpression reBsd(QStringLiteral(
        "^([-dlcbpsD?])([rwxsStT-]{9})\\S*\\s+\\d+\\s+(\\S+)\\s+(\\S+)\\s+(\\d+)(?:,\\s*\\d+)?\\s+"
        "(\\w{3}\\s+\\d{1,2}\\s+(?:\\d{1,2}:\\d{2}|\\d{4}))\\s(.*)$"));
    const QRegularExpressionMatch m = (gnu ? reGnu : reBsd).match(line);
    if (!m.hasMatch())
        return false;
    const QChar type = m.captured(1).at(0);
    e->isDir = type == QLatin1Char('d');
    e->isLink = type == QLatin1Char('l');
    e->mode = modeFromPerm(m.captured(2));
    e->owner = m.captured(3);
    e->group = m.captured(4);
    e->size = e->isDir ? 0 : m.captured(5).toULongLong();
    if (gnu) {
        e->mtime = fromEpoch(m.captured(6).toULongLong());
    } else {
        const QString t = m.captured(6).simplified();
        const QLocale c = QLocale::c();
        QDateTime dt = c.toDateTime(t, QStringLiteral("MMM d yyyy"));
        if (!dt.isValid()) {
            const int year = QDate::currentDate().year();
            dt = c.toDateTime(t + QLatin1Char(' ') + QString::number(year), QStringLiteral("MMM d HH:mm yyyy"));
            if (dt.isValid() && dt > QDateTime::currentDateTime().addDays(1))
                dt = dt.addYears(-1);
        }
        e->mtime = dt;
    }
    e->atime = e->mtime;
    QString name = m.captured(7);
    if (e->isLink) {
        const int arrow = name.indexOf(QLatin1String(" -> "));
        if (arrow >= 0) {
            e->linkTarget = name.mid(arrow + 4);
            name = name.left(arrow);
        }
    }
    e->name = name;
    return true;
}

} // namespace

RemoteOps::RemoteOps(SshConnection *conn) : m_conn(conn) {}

RemoteOps::~RemoteOps()
{
    if (m_sftp)
        libssh2_sftp_shutdown(m_sftp);
}

bool RemoteOps::init(QString *err)
{
    m_scp = m_conn->config().protocol == Protocol::SCP;
    if (m_scp)
        return true;
    m_sftp = libssh2_sftp_init(m_conn->session());
    if (!m_sftp) {
        if (err) *err = QStringLiteral("SFTP 서브시스템을 시작할 수 없습니다: %1").arg(m_conn->lastError());
        return false;
    }
    return true;
}

QString RemoteOps::sftpError(const QString &op, const QString &path) const
{
    QString detail;
    if (m_sftp && libssh2_session_last_errno(m_conn->session()) == LIBSSH2_ERROR_SFTP_PROTOCOL) {
        const unsigned long code = libssh2_sftp_last_error(m_sftp);
        switch (code) {
        case LIBSSH2_FX_NO_SUCH_FILE:
        case LIBSSH2_FX_NO_SUCH_PATH:          detail = QStringLiteral("파일이나 디렉터리가 없습니다"); break;
        case LIBSSH2_FX_PERMISSION_DENIED:     detail = QStringLiteral("권한이 없습니다"); break;
        case LIBSSH2_FX_FILE_ALREADY_EXISTS:   detail = QStringLiteral("이미 존재합니다"); break;
        case LIBSSH2_FX_DIR_NOT_EMPTY:         detail = QStringLiteral("디렉터리가 비어 있지 않습니다"); break;
        case LIBSSH2_FX_NOT_A_DIRECTORY:       detail = QStringLiteral("디렉터리가 아닙니다"); break;
        case LIBSSH2_FX_NO_SPACE_ON_FILESYSTEM:
        case LIBSSH2_FX_QUOTA_EXCEEDED:        detail = QStringLiteral("디스크 공간이 부족합니다"); break;
        case LIBSSH2_FX_WRITE_PROTECT:         detail = QStringLiteral("쓰기 금지된 파일 시스템입니다"); break;
        case LIBSSH2_FX_FAILURE:               detail = QStringLiteral("서버에서 작업이 실패했습니다"); break;
        default:                               detail = QStringLiteral("SFTP 오류 코드 %1").arg(code); break;
        }
    } else {
        detail = m_conn->lastError();
    }
    return QStringLiteral("%1 실패: %2\n%3").arg(op, path, detail);
}

bool RemoteOps::runChecked(const QString &cmd, QString *err, QByteArray *out)
{
    QByteArray o, e;
    QString x;
    const int st = m_conn->exec(cmd, &o, &e, &x);
    if (out)
        *out = o;
    if (st == 0)
        return true;
    if (err) {
        const QString se = QString::fromUtf8(e).trimmed();
        *err = !se.isEmpty() ? se : !x.isEmpty() ? x : QStringLiteral("명령이 실패했습니다 (종료 코드 %1)").arg(st);
    }
    return false;
}

QString RemoteOps::homeDir(QString *err)
{
    if (m_scp) {
        QByteArray out;
        if (!runChecked(QStringLiteral("pwd"), err, &out))
            return QStringLiteral("/");
        const QString p = QString::fromUtf8(out).trimmed();
        return p.isEmpty() ? QStringLiteral("/") : p;
    }
    char buf[4096];
    const int n = libssh2_sftp_symlink_ex(m_sftp, ".", 1, buf, sizeof buf, LIBSSH2_SFTP_REALPATH);
    if (n <= 0) {
        if (err) *err = sftpError(QStringLiteral("홈 디렉터리 확인"), QStringLiteral("."));
        return QStringLiteral("/");
    }
    return QString::fromUtf8(buf, n);
}

bool RemoteOps::list(const QString &path, FileEntryList *out, QString *err)
{
    if (m_scp)
        return listScp(path, out, err);

    const QByteArray p = path.toUtf8();
    LIBSSH2_SFTP_HANDLE *h = libssh2_sftp_open_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()),
                                                  0, 0, LIBSSH2_SFTP_OPENDIR);
    if (!h) {
        if (err) *err = sftpError(QStringLiteral("디렉터리 열기"), path);
        return false;
    }
    std::vector<char> name(4096), longEntry(8192);
    FileEntryList list;
    bool ok = true;
    for (;;) {
        LIBSSH2_SFTP_ATTRIBUTES a;
        std::memset(&a, 0, sizeof a);
        const int rc = libssh2_sftp_readdir_ex(h, name.data(), name.size(), longEntry.data(), longEntry.size(), &a);
        if (rc == 0)
            break;
        if (rc < 0) {
            if (err) *err = sftpError(QStringLiteral("디렉터리 읽기"), path);
            ok = false;
            break;
        }
        const QString n = QString::fromUtf8(name.data(), rc);
        if (n == QLatin1String(".") || n == QLatin1String(".."))
            continue;
        FileEntry e = fromAttrs(n, a, longEntry.data());
        if (e.isLink) {
            const QByteArray full = PosixPath::join(path, n).toUtf8();
            LIBSSH2_SFTP_ATTRIBUTES t;
            std::memset(&t, 0, sizeof t);
            if (libssh2_sftp_stat_ex(m_sftp, full.constData(), static_cast<unsigned int>(full.size()),
                                     LIBSSH2_SFTP_STAT, &t) == 0 && (t.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS)) {
                e.isDir = LIBSSH2_SFTP_S_ISDIR(t.permissions);
                if (!e.isDir && (t.flags & LIBSSH2_SFTP_ATTR_SIZE))
                    e.size = t.filesize;
            }
            char target[4096];
            const int tl = libssh2_sftp_symlink_ex(m_sftp, full.constData(), static_cast<unsigned int>(full.size()),
                                                   target, sizeof target, LIBSSH2_SFTP_READLINK);
            if (tl > 0)
                e.linkTarget = QString::fromUtf8(target, tl);
        }
        if (e.isDir)
            e.size = 0;
        list << e;
    }
    libssh2_sftp_closedir(h);
    if (ok && out)
        *out = list;
    return ok;
}

bool RemoteOps::listScp(const QString &path, FileEntryList *out, QString *err)
{
    const QString dir = path.endsWith(QLatin1Char('/')) ? path : path + QLatin1Char('/');
    const QString q = PosixPath::shellQuote(dir);
    QByteArray o;
    bool gnu = true;
    QString e1;
    if (!runChecked(QStringLiteral("LC_ALL=C ls -la --time-style=+%s -- ") + q, &e1, &o)) {
        gnu = false;
        if (!runChecked(QStringLiteral("LC_ALL=C ls -la -- ") + q, err, &o))
            return false;
    }
    FileEntryList list;
    QStringList links;
    const QStringList lines = QString::fromUtf8(o).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        FileEntry e;
        if (!parseLsLine(line, gnu, &e))
            continue;
        if (e.name == QLatin1String(".") || e.name == QLatin1String(".."))
            continue;
        if (e.isLink)
            links << e.name;
        list << e;
    }
    if (!links.isEmpty()) {
        QString cmd = QStringLiteral("cd -- %1 && for f in").arg(q);
        for (const QString &l : links)
            cmd += QLatin1Char(' ') + PosixPath::shellQuote(l);
        cmd += QStringLiteral("; do [ -d \"$f\" ] && printf '%s\\n' \"$f\"; done; true");
        QByteArray dirs;
        if (runChecked(cmd, nullptr, &dirs)) {
            const QStringList dl = QString::fromUtf8(dirs).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            const QSet<QString> ds(dl.begin(), dl.end());
            for (FileEntry &e : list)
                if (e.isLink && ds.contains(e.name)) {
                    e.isDir = true;
                    e.size = 0;
                }
        }
    }
    if (out)
        *out = list;
    return true;
}

bool RemoteOps::stat(const QString &path, FileEntry *out, QString *err)
{
    if (m_scp) {
        QByteArray o;
        bool gnu = true;
        const QString q = PosixPath::shellQuote(path);
        if (!runChecked(QStringLiteral("LC_ALL=C ls -ldL --time-style=+%s -- ") + q, nullptr, &o)) {
            gnu = false;
            if (!runChecked(QStringLiteral("LC_ALL=C ls -ldL -- ") + q, err, &o))
                return false;
        }
        FileEntry e;
        if (!parseLsLine(QString::fromUtf8(o).trimmed(), gnu, &e)) {
            if (err) *err = QStringLiteral("파일 정보를 해석할 수 없습니다: %1").arg(path);
            return false;
        }
        e.name = PosixPath::baseName(path);
        if (out) *out = e;
        return true;
    }
    const QByteArray p = path.toUtf8();
    LIBSSH2_SFTP_ATTRIBUTES a;
    std::memset(&a, 0, sizeof a);
    if (libssh2_sftp_stat_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()), LIBSSH2_SFTP_STAT, &a) != 0) {
        if (err) *err = sftpError(QStringLiteral("정보 조회"), path);
        return false;
    }
    if (out) *out = fromAttrs(PosixPath::baseName(path), a, nullptr);
    return true;
}

bool RemoteOps::mkdir(const QString &path, QString *err)
{
    if (m_scp)
        return runChecked(QStringLiteral("mkdir -- ") + PosixPath::shellQuote(path), err);
    const QByteArray p = path.toUtf8();
    if (libssh2_sftp_mkdir_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()), 0755) != 0) {
        if (err) *err = sftpError(QStringLiteral("폴더 만들기"), path);
        return false;
    }
    return true;
}

bool RemoteOps::mkdirs(const QString &path, QString *err)
{
    if (m_scp)
        return runChecked(QStringLiteral("mkdir -p -- ") + PosixPath::shellQuote(path), err);
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString cur = path.startsWith(QLatin1Char('/')) ? QString() : QStringLiteral(".");
    for (const QString &part : parts) {
        cur += QLatin1Char('/') + part;
        FileEntry e;
        if (stat(cur, &e, nullptr)) {
            if (!e.isDir) {
                if (err) *err = QStringLiteral("폴더 만들기 실패: %1 (같은 이름의 파일이 있습니다)").arg(cur);
                return false;
            }
            continue;
        }
        if (!mkdir(cur, err))
            return false;
    }
    return true;
}

bool RemoteOps::touch(const QString &path, QString *err)
{
    if (m_scp)
        return runChecked(QStringLiteral("touch -- ") + PosixPath::shellQuote(path), err);
    const QByteArray p = path.toUtf8();
    LIBSSH2_SFTP_HANDLE *h = libssh2_sftp_open_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()),
                                                  LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_EXCL, 0644,
                                                  LIBSSH2_SFTP_OPENFILE);
    if (!h) {
        if (err) *err = sftpError(QStringLiteral("파일 만들기"), path);
        return false;
    }
    libssh2_sftp_close(h);
    return true;
}

bool RemoteOps::rename(const QString &from, const QString &to, QString *err)
{
    if (m_scp)
        return runChecked(QStringLiteral("mv -- %1 %2").arg(PosixPath::shellQuote(from), PosixPath::shellQuote(to)), err);
    const QByteArray f = from.toUtf8(), t = to.toUtf8();
    if (libssh2_sftp_rename_ex(m_sftp, f.constData(), static_cast<unsigned int>(f.size()), t.constData(),
                               static_cast<unsigned int>(t.size()),
                               LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC | LIBSSH2_SFTP_RENAME_NATIVE) != 0) {
        if (err) *err = sftpError(QStringLiteral("이름 바꾸기"), from);
        return false;
    }
    return true;
}

bool RemoteOps::removeRecursive(const QString &path, QString *err)
{
    const QString norm = PosixPath::normalize(path);
    if (norm == QLatin1String("/") || norm == QLatin1String(".") || norm.isEmpty()) {
        if (err) *err = QStringLiteral("루트 디렉터리는 삭제할 수 없습니다.");
        return false;
    }
    if (m_scp)
        return runChecked(QStringLiteral("rm -rf -- ") + PosixPath::shellQuote(norm), err);

    const QByteArray p = norm.toUtf8();
    LIBSSH2_SFTP_ATTRIBUTES a;
    std::memset(&a, 0, sizeof a);
    if (libssh2_sftp_stat_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()), LIBSSH2_SFTP_LSTAT, &a) != 0) {
        if (err) *err = sftpError(QStringLiteral("삭제"), norm);
        return false;
    }
    const bool isDir = (a.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) && LIBSSH2_SFTP_S_ISDIR(a.permissions);
    if (isDir) {
        FileEntryList children;
        if (!list(norm, &children, err))
            return false;
        for (const FileEntry &c : children) {
            const QString child = PosixPath::join(norm, c.name);
            if (c.isDir && !c.isLink) {
                if (!removeRecursive(child, err))
                    return false;
            } else {
                const QByteArray cp = child.toUtf8();
                if (libssh2_sftp_unlink_ex(m_sftp, cp.constData(), static_cast<unsigned int>(cp.size())) != 0) {
                    if (err) *err = sftpError(QStringLiteral("삭제"), child);
                    return false;
                }
            }
        }
        if (libssh2_sftp_rmdir_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size())) != 0) {
            if (err) *err = sftpError(QStringLiteral("폴더 삭제"), norm);
            return false;
        }
        return true;
    }
    if (libssh2_sftp_unlink_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size())) != 0) {
        if (err) *err = sftpError(QStringLiteral("삭제"), norm);
        return false;
    }
    return true;
}

bool RemoteOps::chmod(const QString &path, quint32 mode, bool recursive, QString *err)
{
    if (m_scp)
        return runChecked(QStringLiteral("chmod %1%2 -- %3")
                              .arg(recursive ? QStringLiteral("-R ") : QString())
                              .arg(mode & 07777, 4, 8, QLatin1Char('0'))
                              .arg(PosixPath::shellQuote(path)), err);
    const QByteArray p = path.toUtf8();
    LIBSSH2_SFTP_ATTRIBUTES a;
    std::memset(&a, 0, sizeof a);
    a.flags = LIBSSH2_SFTP_ATTR_PERMISSIONS;
    a.permissions = mode & 07777;
    if (libssh2_sftp_stat_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()), LIBSSH2_SFTP_SETSTAT, &a) != 0) {
        if (err) *err = sftpError(QStringLiteral("권한 변경"), path);
        return false;
    }
    if (recursive) {
        FileEntry self;
        if (stat(path, &self, nullptr) && self.isDir) {
            FileEntryList children;
            if (!list(path, &children, err))
                return false;
            for (const FileEntry &c : children) {
                if (c.isLink)
                    continue;
                if (!chmod(PosixPath::join(path, c.name), mode, c.isDir, err))
                    return false;
            }
        }
    }
    return true;
}

bool RemoteOps::setMTime(const QString &path, const QDateTime &mtime, QString *err)
{
    if (!mtime.isValid())
        return true;
    if (m_scp)
        return runChecked(QStringLiteral("touch -m -d @%1 -- %2").arg(mtime.toSecsSinceEpoch()).arg(PosixPath::shellQuote(path)), err);
    const QByteArray p = path.toUtf8();
    LIBSSH2_SFTP_ATTRIBUTES a;
    std::memset(&a, 0, sizeof a);
    a.flags = LIBSSH2_SFTP_ATTR_ACMODTIME;
    a.mtime = a.atime = static_cast<unsigned long>(mtime.toSecsSinceEpoch());
    if (libssh2_sftp_stat_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()), LIBSSH2_SFTP_SETSTAT, &a) != 0) {
        if (err) *err = sftpError(QStringLiteral("시간 설정"), path);
        return false;
    }
    return true;
}

bool RemoteOps::readFile(const QString &path, QByteArray *data, qint64 maxBytes, QString *err)
{
    QBuffer buf(data);
    buf.open(QIODevice::WriteOnly);
    qint64 total = 0;
    bool tooBig = false;
    const bool ok = download(path, &buf, [&](quint64 d) {
        total += static_cast<qint64>(d);
        if (total > maxBytes) { tooBig = true; return false; }
        return true;
    }, err);
    if (tooBig && err)
        *err = QStringLiteral("파일이 너무 큽니다 (최대 %1 MB).").arg(maxBytes / (1024 * 1024));
    return ok;
}

bool RemoteOps::writeFile(const QString &path, const QByteArray &data, quint32 mode, QString *err)
{
    QByteArray copy = data;
    QBuffer buf(&copy);
    buf.open(QIODevice::ReadOnly);
    return upload(&buf, static_cast<quint64>(copy.size()), path, mode, {}, err);
}

bool RemoteOps::download(const QString &remote, QIODevice *dst, const Progress &progress, QString *err)
{
    std::vector<char> buf(kBufSize);
    const QByteArray p = remote.toUtf8();

    if (m_scp) {
        libssh2_struct_stat st;
        std::memset(&st, 0, sizeof st);
        LIBSSH2_CHANNEL *ch = libssh2_scp_recv2(m_conn->session(), p.constData(), &st);
        if (!ch) {
            if (err) *err = QStringLiteral("SCP 다운로드 실패: %1\n%2").arg(remote, m_conn->lastError());
            return false;
        }
        qint64 remaining = static_cast<qint64>(st.st_size);
        bool ok = true;
        while (remaining > 0) {
            const ssize_t n = libssh2_channel_read(ch, buf.data(), static_cast<size_t>(std::min<qint64>(remaining, static_cast<qint64>(buf.size()))));
            if (n <= 0) {
                if (err) *err = QStringLiteral("SCP 읽기 오류: %1").arg(m_conn->lastError());
                ok = false;
                break;
            }
            if (dst->write(buf.data(), n) != n) {
                if (err) *err = QStringLiteral("로컬 파일 쓰기 실패: %1").arg(dst->errorString());
                ok = false;
                break;
            }
            remaining -= n;
            if (progress && !progress(static_cast<quint64>(n))) {
                if (err && err->isEmpty()) *err = QStringLiteral("취소되었습니다.");
                ok = false;
                break;
            }
        }
        libssh2_channel_free(ch);
        return ok;
    }

    LIBSSH2_SFTP_HANDLE *h = libssh2_sftp_open_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()),
                                                  LIBSSH2_FXF_READ, 0, LIBSSH2_SFTP_OPENFILE);
    if (!h) {
        if (err) *err = sftpError(QStringLiteral("파일 열기"), remote);
        return false;
    }
    bool ok = true;
    for (;;) {
        const ssize_t n = libssh2_sftp_read(h, buf.data(), buf.size());
        if (n == 0)
            break;
        if (n < 0) {
            if (err) *err = sftpError(QStringLiteral("파일 읽기"), remote);
            ok = false;
            break;
        }
        if (dst->write(buf.data(), n) != n) {
            if (err) *err = QStringLiteral("로컬 파일 쓰기 실패: %1").arg(dst->errorString());
            ok = false;
            break;
        }
        if (progress && !progress(static_cast<quint64>(n))) {
            if (err && err->isEmpty()) *err = QStringLiteral("취소되었습니다.");
            ok = false;
            break;
        }
    }
    libssh2_sftp_close(h);
    return ok;
}

bool RemoteOps::upload(QIODevice *src, quint64 size, const QString &remote, quint32 mode, const Progress &progress, QString *err)
{
    std::vector<char> buf(kBufSize);
    const QByteArray p = remote.toUtf8();

    if (m_scp) {
        LIBSSH2_CHANNEL *ch = libssh2_scp_send64(m_conn->session(), p.constData(), static_cast<int>(mode & 0777),
                                                 static_cast<libssh2_int64_t>(size), 0, 0);
        if (!ch) {
            if (err) *err = QStringLiteral("SCP 업로드 실패: %1\n%2").arg(remote, m_conn->lastError());
            return false;
        }
        bool ok = true;
        for (;;) {
            const qint64 n = src->read(buf.data(), static_cast<qint64>(buf.size()));
            if (n < 0) {
                if (err) *err = QStringLiteral("로컬 파일 읽기 실패: %1").arg(src->errorString());
                ok = false;
                break;
            }
            if (n == 0)
                break;
            qint64 off = 0;
            while (off < n) {
                const ssize_t w = libssh2_channel_write(ch, buf.data() + off, static_cast<size_t>(n - off));
                if (w < 0) {
                    if (err) *err = QStringLiteral("SCP 쓰기 오류: %1").arg(m_conn->lastError());
                    ok = false;
                    break;
                }
                off += w;
            }
            if (!ok)
                break;
            if (progress && !progress(static_cast<quint64>(n))) {
                if (err && err->isEmpty()) *err = QStringLiteral("취소되었습니다.");
                ok = false;
                break;
            }
        }
        libssh2_channel_send_eof(ch);
        libssh2_channel_wait_eof(ch);
        libssh2_channel_wait_closed(ch);
        libssh2_channel_free(ch);
        return ok;
    }

    LIBSSH2_SFTP_HANDLE *h = libssh2_sftp_open_ex(m_sftp, p.constData(), static_cast<unsigned int>(p.size()),
                                                  LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
                                                  static_cast<long>(mode & 07777), LIBSSH2_SFTP_OPENFILE);
    if (!h) {
        if (err) *err = sftpError(QStringLiteral("원격 파일 만들기"), remote);
        return false;
    }
    bool ok = true;
    for (;;) {
        const qint64 n = src->read(buf.data(), static_cast<qint64>(buf.size()));
        if (n < 0) {
            if (err) *err = QStringLiteral("로컬 파일 읽기 실패: %1").arg(src->errorString());
            ok = false;
            break;
        }
        if (n == 0)
            break;
        qint64 off = 0;
        while (off < n) {
            const ssize_t w = libssh2_sftp_write(h, buf.data() + off, static_cast<size_t>(n - off));
            if (w < 0) {
                if (err) *err = sftpError(QStringLiteral("원격 파일 쓰기"), remote);
                ok = false;
                break;
            }
            off += w;
        }
        if (!ok)
            break;
        if (progress && !progress(static_cast<quint64>(n))) {
            if (err && err->isEmpty()) *err = QStringLiteral("취소되었습니다.");
            ok = false;
            break;
        }
    }
    libssh2_sftp_close(h);
    return ok;
}
