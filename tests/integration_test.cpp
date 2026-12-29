// Integration test of the SSH / SFTP / transfer layer against a real server.
//
//   LINSCP_TEST_HOST=127.0.0.1 LINSCP_TEST_PORT=22 LINSCP_TEST_USER=me \
//   LINSCP_TEST_KEY=/path/to/key  ./linscp_itest
//
// The host key is accepted for this run only: ~/.ssh/known_hosts is never written.
// Everything happens inside a fresh "linscp-itest-*" folder in the remote home,
// which is deleted at the end.

#include "core/PosixPath.h"
#include "core/SiteStore.h"
#include "ssh/Prompter.h"
#include "ssh/RemoteOps.h"
#include "ssh/SshConnection.h"
#include "transfer/TransferWorker.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>

#include <cstdio>
#include <memory>

namespace {

int g_failures = 0;

#define CHECK(cond, what, ...) do { err.clear(); const bool ok_ = (cond); check(ok_, what, ##__VA_ARGS__); } while (0)

void check(bool ok, const char *what, const QString &detail = QString())
{
    std::printf("[%s] %s%s%s\n", ok ? " OK " : "FAIL", what, detail.isEmpty() ? "" : " - ",
                detail.toLocal8Bit().constData());
    if (!ok)
        ++g_failures;
}

class AutoPrompter : public Prompter {
public:
    HostKeyDecision confirmHostKey(const HostKeyInfo &info) override
    {
        std::printf("       host key %s %s%s (accepted for this run only)\n", info.keyType.toLatin1().constData(),
                    info.fingerprint.toLatin1().constData(), info.mismatch ? " MISMATCH" : "");
        return HostKeyDecision::AcceptOnce;
    }
    bool askSecret(const QString &, const QString &label, QString *) override
    {
        std::printf("       secret requested (%s) - refusing\n", label.toLocal8Bit().constData());
        return false;
    }
};

QByteArray randomBytes(int n)
{
    QByteArray b(n, Qt::Uninitialized);
    for (int i = 0; i < n; ++i)
        b[i] = static_cast<char>(QRandomGenerator::global()->bounded(256));
    return b;
}

QByteArray sha(const QByteArray &b) { return QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex().left(16); }

QByteArray fileSha(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? sha(f.readAll()) : QByteArray("missing");
}

} // namespace

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QCoreApplication app(argc, argv);
    qRegisterMetaType<TransferJob>();
    SshConnection::globalInit();

    SessionConfig cfg;
    cfg.host = qEnvironmentVariable("LINSCP_TEST_HOST", QStringLiteral("127.0.0.1"));
    cfg.port = qEnvironmentVariableIntValue("LINSCP_TEST_PORT") ? qEnvironmentVariableIntValue("LINSCP_TEST_PORT") : 22;
    cfg.user = qEnvironmentVariable("LINSCP_TEST_USER", qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME")));
    cfg.keyFile = qEnvironmentVariable("LINSCP_TEST_KEY");
    cfg.password = qEnvironmentVariable("LINSCP_TEST_PASSWORD");
    std::printf("Target %s@%s:%d\n", cfg.user.toLocal8Bit().constData(), cfg.host.toLocal8Bit().constData(), cfg.port);

    AutoPrompter prompter;
    SshConnection conn(cfg, &prompter);
    QString err;
    const bool opened = conn.open(&err);
    CHECK(opened, "connect + host key + authenticate", err);
    if (!opened)
        return 1;
    std::printf("       kex=%s cipher=%s hostkey=%s\n", conn.kex().toLatin1().constData(),
                conn.cipher().toLatin1().constData(), conn.hostKeyType().toLatin1().constData());

    auto opsHolder = std::make_unique<RemoteOps>(&conn);
    RemoteOps &ops = *opsHolder;
    CHECK(ops.init(&err), "SFTP subsystem", err);
    const QString home = ops.homeDir(&err);
    CHECK(!home.isEmpty(), "home directory", home + err);

    const QString base = PosixPath::join(home, QStringLiteral("linscp-itest-%1").arg(QRandomGenerator::global()->bounded(1000000)));
    CHECK(ops.mkdir(base, &err), "mkdir", err);
    CHECK(ops.mkdirs(PosixPath::join(base, QStringLiteral("a/b/c")), &err), "mkdirs a/b/c", err);
    CHECK(ops.touch(PosixPath::join(base, QStringLiteral("empty.txt")), &err), "touch", err);

    const QByteArray text = QStringLiteral("안녕하세요 LinSCP\nline 2\n").toUtf8();
    const QString hangul = PosixPath::join(base, QStringLiteral("한글 파일.txt"));
    CHECK(ops.writeFile(hangul, text, 0644, &err), "writeFile (UTF-8 name)", err);
    QByteArray back;
    CHECK(ops.readFile(hangul, &back, 1 << 20, &err) && back == text, "readFile round trip", err);

    FileEntryList list;
    CHECK(ops.list(base, &list, &err), "list", err);
    QStringList names;
    for (const FileEntry &e : list)
        names << e.name + (e.isDir ? QStringLiteral("/") : QString());
    names.sort();
    CHECK(names.contains(QStringLiteral("a/")) && names.contains(QStringLiteral("empty.txt"))
              && names.contains(QStringLiteral("한글 파일.txt")),
          "list contents", names.join(QStringLiteral(", ")));

    CHECK(ops.rename(hangul, PosixPath::join(base, QStringLiteral("renamed.txt")), &err), "rename", err);
    FileEntry st;
    CHECK(ops.stat(PosixPath::join(base, QStringLiteral("renamed.txt")), &st, &err) && st.size == static_cast<quint64>(text.size()),
          "stat size", QString::number(st.size) + err);
    CHECK(ops.chmod(PosixPath::join(base, QStringLiteral("renamed.txt")), 0600, false, &err), "chmod", err);

    // streaming upload / download of 3 MB
    const QByteArray big = randomBytes(3 * 1024 * 1024 + 123);
    QBuffer src;
    src.setData(big);
    src.open(QIODevice::ReadOnly);
    quint64 upProgress = 0;
    CHECK(ops.upload(&src, big.size(), PosixPath::join(base, QStringLiteral("big.bin")), 0644,
                     [&](quint64 d) { upProgress += d; return true; }, &err)
              && upProgress == static_cast<quint64>(big.size()),
          "upload 3 MB", err);
    QBuffer dst;
    dst.open(QIODevice::WriteOnly);
    CHECK(ops.download(PosixPath::join(base, QStringLiteral("big.bin")), &dst, [](quint64) { return true; }, &err)
              && sha(dst.data()) == sha(big),
          "download 3 MB + checksum", err);

    // cancellation from the progress callback
    src.seek(0);
    const bool cancelled = !ops.upload(&src, big.size(), PosixPath::join(base, QStringLiteral("cancel.bin")), 0644,
                                       [](quint64) { return false; }, &err);
    CHECK(cancelled, "upload cancel", err);

    // exec channel
    QByteArray out;
    const int status = conn.exec(QStringLiteral("echo linscp-exec"), &out, nullptr, &err);
    CHECK(status == 0 && out.contains("linscp-exec"), "exec channel", QString::fromLocal8Bit(out.trimmed()) + err);

    // TransferWorker: folder upload + download through its own connection
    {
        QTemporaryDir tmp;
        QDir(tmp.path()).mkpath(QStringLiteral("tree/sub"));
        const QByteArray f1 = randomBytes(700 * 1024), f2 = randomBytes(10);
        QFile a(tmp.path() + QStringLiteral("/tree/one.bin"));
        a.open(QIODevice::WriteOnly);
        a.write(f1);
        a.close();
        QFile b(tmp.path() + QStringLiteral("/tree/sub/두번째.txt"));
        b.open(QIODevice::WriteOnly);
        b.write(f2);
        b.close();

        TransferWorker worker(cfg, &prompter);
        QString result = QStringLiteral("(no signal)");
        int progressCalls = 0;
        QObject::connect(&worker, &TransferWorker::finished, [&](int, const QString &e) { result = e; });
        QObject::connect(&worker, &TransferWorker::progress, [&](int, quint64, quint64, const QString &) { ++progressCalls; });

        TransferJob up;
        up.id = 1;
        up.upload = true;
        up.name = QStringLiteral("tree");
        up.localPath = tmp.path() + QStringLiteral("/tree");
        up.remotePath = PosixPath::join(base, QStringLiteral("tree"));
        up.isDir = true;
        worker.run(up);
        CHECK(result.isEmpty(), "TransferWorker folder upload", result);

        TransferJob down = up;
        down.id = 2;
        down.upload = false;
        down.localPath = tmp.path() + QStringLiteral("/tree-back");
        worker.run(down);
        CHECK(result.isEmpty(), "TransferWorker folder download", result);
        CHECK(fileSha(tmp.path() + QStringLiteral("/tree-back/one.bin")) == sha(f1)
                  && fileSha(tmp.path() + QStringLiteral("/tree-back/sub/두번째.txt")) == sha(f2),
              "folder round trip checksums", QStringLiteral("progress signals: %1").arg(progressCalls));
        worker.shutdown();
    }

    CHECK(ops.removeRecursive(base, &err), "remove test folder recursively", err);
    FileEntry gone;
    CHECK(!ops.stat(base, &gone, &err), "test folder is gone");

    opsHolder.reset();          // SFTP handle must go before the session
    conn.close();
    SshConnection::globalCleanup();
    std::printf("\n%s (%d failure%s)\n", g_failures ? "FAILED" : "ALL PASSED", g_failures, g_failures == 1 ? "" : "s");
    return g_failures ? 1 : 0;
}
