#pragma once

#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVector>

enum class Protocol { SFTP, SCP };

// Connection parameters for one session. Passwords are kept in memory only.
struct SessionConfig {
    QString  name;            // display name (saved site name)
    Protocol protocol = Protocol::SFTP;
    QString  host;
    int      port = 22;
    QString  user;
    QString  password;        // never persisted
    QString  passphrase;      // never persisted
    QString  keyFile;         // optional private key path
    QString  remoteDir;       // optional initial remote directory
    QString  localDir;        // optional initial local directory

    QString protocolName() const { return protocol == Protocol::SCP ? QStringLiteral("SCP") : QStringLiteral("SFTP"); }
    QString displayName() const { return name.isEmpty() ? user + QLatin1Char('@') + host : name; }
};

Q_DECLARE_METATYPE(SessionConfig)

// Saved sites and bookmarks (QSettings backed).
namespace SiteStore {

QVector<SessionConfig> loadSites();
void saveSites(const QVector<SessionConfig> &sites);

QStringList bookmarks(const QString &scope);          // scope: "local" or "user@host"
void setBookmarks(const QString &scope, const QStringList &list);

} // namespace SiteStore
