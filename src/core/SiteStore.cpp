#include "core/SiteStore.h"

#include <QSettings>

namespace SiteStore {

QVector<SessionConfig> loadSites()
{
    QSettings s;
    QVector<SessionConfig> out;
    const int n = s.beginReadArray(QStringLiteral("sites"));
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        SessionConfig c;
        c.name      = s.value(QStringLiteral("name")).toString();
        c.protocol  = s.value(QStringLiteral("protocol")).toString() == QLatin1String("SCP") ? Protocol::SCP : Protocol::SFTP;
        c.host      = s.value(QStringLiteral("host")).toString();
        c.port      = s.value(QStringLiteral("port"), 22).toInt();
        c.user      = s.value(QStringLiteral("user")).toString();
        c.keyFile   = s.value(QStringLiteral("keyFile")).toString();
        c.remoteDir = s.value(QStringLiteral("remoteDir")).toString();
        c.localDir  = s.value(QStringLiteral("localDir")).toString();
        if (!c.host.isEmpty())
            out << c;
    }
    s.endArray();
    return out;
}

void saveSites(const QVector<SessionConfig> &sites)
{
    QSettings s;
    s.remove(QStringLiteral("sites"));
    s.beginWriteArray(QStringLiteral("sites"), sites.size());
    for (int i = 0; i < sites.size(); ++i) {
        const SessionConfig &c = sites[i];
        s.setArrayIndex(i);
        s.setValue(QStringLiteral("name"), c.name);
        s.setValue(QStringLiteral("protocol"), c.protocolName());
        s.setValue(QStringLiteral("host"), c.host);
        s.setValue(QStringLiteral("port"), c.port);
        s.setValue(QStringLiteral("user"), c.user);
        s.setValue(QStringLiteral("keyFile"), c.keyFile);
        s.setValue(QStringLiteral("remoteDir"), c.remoteDir);
        s.setValue(QStringLiteral("localDir"), c.localDir);
    }
    s.endArray();
}

QStringList bookmarks(const QString &scope)
{
    QSettings s;
    return s.value(QStringLiteral("bookmarks/") + scope).toStringList();
}

void setBookmarks(const QString &scope, const QStringList &list)
{
    QSettings s;
    s.setValue(QStringLiteral("bookmarks/") + scope, list);
}

} // namespace SiteStore
