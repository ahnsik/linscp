#include "core/FileEntry.h"
#include "core/SiteStore.h"
#include "ssh/SshConnection.h"
#include "transfer/TransferTypes.h"
#include "ui/MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QRegularExpression>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication::setOrganizationName(QStringLiteral("LinSCP"));
    QApplication::setApplicationName(QStringLiteral("LinSCP"));
    QApplication::setApplicationVersion(QStringLiteral(LINSCP_VERSION));
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("linscp"));

    qRegisterMetaType<FileEntry>();
    qRegisterMetaType<FileEntryList>();
    qRegisterMetaType<SessionConfig>();
    qRegisterMetaType<TransferJob>();

    SshConnection::globalInit();

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("SFTP / SCP client with local and SSH terminals"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption scp(QStringLiteral("scp"), QStringLiteral("Use SCP instead of SFTP."));
    parser.addOption(scp);
    QCommandLineOption identity({QStringLiteral("i"), QStringLiteral("identity")},
                                QStringLiteral("Private key file for authentication."), QStringLiteral("file"));
    parser.addOption(identity);
    parser.addPositionalArgument(QStringLiteral("destination"), QStringLiteral("[user@]host[:port][/path]"));
    parser.process(app);

    MainWindow w;
    w.show();

    // linscp user@host[:port][/path]
    const QStringList args = parser.positionalArguments();
    if (!args.isEmpty()) {
        static const QRegularExpression re(QStringLiteral(R"(^(?:sftp://|scp://)?(?:([^@]+)@)?([^:/]+)(?::(\d+))?(/.*)?$)"));
        const QRegularExpressionMatch m = re.match(args.first());
        if (m.hasMatch()) {
            SessionConfig cfg;
            cfg.user = m.captured(1).isEmpty() ? qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME")) : m.captured(1);
            cfg.host = m.captured(2);
            cfg.port = m.captured(3).isEmpty() ? 22 : m.captured(3).toInt();
            cfg.remoteDir = m.captured(4);
            cfg.keyFile = parser.value(identity);
            cfg.protocol = (parser.isSet(scp) || args.first().startsWith(QLatin1String("scp://"))) ? Protocol::SCP : Protocol::SFTP;
            QTimer::singleShot(0, &w, [&w, cfg] { w.openSession(cfg); });
        }
    }

    const int rc = app.exec();
    SshConnection::globalCleanup();
    return rc;
}
