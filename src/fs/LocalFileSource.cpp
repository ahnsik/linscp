#include "fs/LocalFileSource.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStorageInfo>

namespace {

quint32 modeFromPermissions(QFileDevice::Permissions p)
{
    quint32 m = 0;
    if (p & QFileDevice::ReadOwner)  m |= 0400;
    if (p & QFileDevice::WriteOwner) m |= 0200;
    if (p & QFileDevice::ExeOwner)   m |= 0100;
    if (p & QFileDevice::ReadGroup)  m |= 0040;
    if (p & QFileDevice::WriteGroup) m |= 0020;
    if (p & QFileDevice::ExeGroup)   m |= 0010;
    if (p & QFileDevice::ReadOther)  m |= 0004;
    if (p & QFileDevice::WriteOther) m |= 0002;
    if (p & QFileDevice::ExeOther)   m |= 0001;
    return m;
}

QFileDevice::Permissions permissionsFromMode(quint32 m)
{
    QFileDevice::Permissions p;
    if (m & 0400) p |= QFileDevice::ReadOwner | QFileDevice::ReadUser;
    if (m & 0200) p |= QFileDevice::WriteOwner | QFileDevice::WriteUser;
    if (m & 0100) p |= QFileDevice::ExeOwner | QFileDevice::ExeUser;
    if (m & 0040) p |= QFileDevice::ReadGroup;
    if (m & 0020) p |= QFileDevice::WriteGroup;
    if (m & 0010) p |= QFileDevice::ExeGroup;
    if (m & 0004) p |= QFileDevice::ReadOther;
    if (m & 0002) p |= QFileDevice::WriteOther;
    if (m & 0001) p |= QFileDevice::ExeOther;
    return p;
}

FileEntry fromInfo(const QFileInfo &fi)
{
    FileEntry e;
    e.name   = fi.fileName();
    e.isLink = fi.isSymLink();
    e.isDir  = fi.isDir();
    e.size   = e.isDir ? 0 : static_cast<quint64>(fi.size());
    e.mtime  = fi.lastModified();
    e.atime  = fi.lastRead();
    e.mode   = modeFromPermissions(fi.permissions());
    e.owner  = fi.owner();
    e.group  = fi.group();
    if (e.isLink)
        e.linkTarget = fi.symLinkTarget();
    return e;
}

#ifdef Q_OS_WIN
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif

} // namespace

FileEntry LocalFileSource::entryFromPath(const QString &path)
{
    return fromInfo(QFileInfo(path));
}

QString LocalFileSource::homePath() const
{
    return QDir::homePath();
}

QString LocalFileSource::joinPath(const QString &dir, const QString &name) const
{
    if (kWindows && dir == QLatin1String("/"))
        return name.endsWith(QLatin1Char('/')) ? name : name + QLatin1Char('/');
    return QDir::cleanPath(dir + QLatin1Char('/') + name);
}

QString LocalFileSource::parentPath(const QString &path) const
{
    if (path == QLatin1String("/"))
        return path;
    const QDir d(path);
    if (d.isRoot())
        return QStringLiteral("/");      // Windows: drive root -> drive list
    return QFileInfo(QDir::cleanPath(path)).absolutePath();
}

QString LocalFileSource::normalizePath(const QString &path, const QString &base) const
{
    QString p = path.trimmed();
    if (p.startsWith(QLatin1Char('~')))
        p = QDir::homePath() + p.mid(1);
    if (p == QLatin1String("/"))
        return p;
    if (QDir::isRelativePath(p))
        p = base + QLatin1Char('/') + p;
    p = QDir::cleanPath(QDir::fromNativeSeparators(p));
    if (kWindows && p.size() == 2 && p.at(1) == QLatin1Char(':'))
        p += QLatin1Char('/');
    return p;
}

void LocalFileSource::list(const QString &path)
{
    FileEntryList out;
    if (kWindows && path == QLatin1String("/")) {
        const auto drives = QDir::drives();
        for (const QFileInfo &d : drives) {
            FileEntry e;
            e.name  = d.absolutePath().left(2);      // "C:"
            e.isDir = true;
            e.mode  = 0755;
            QStorageInfo si(d.absolutePath());
            e.owner = si.displayName();
            out << e;
        }
        Q_EMIT listed(path, out);
        return;
    }
    QDir dir(path);
    if (!dir.exists()) {
        Q_EMIT listFailed(path, QStringLiteral("폴더가 존재하지 않습니다: %1").arg(path));
        return;
    }
    if (!dir.isReadable()) {
        Q_EMIT listFailed(path, QStringLiteral("폴더를 읽을 권한이 없습니다: %1").arg(path));
        return;
    }
    const QFileInfoList infos =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
    out.reserve(infos.size());
    for (const QFileInfo &fi : infos)
        out << fromInfo(fi);
    Q_EMIT listed(path, out);
}

void LocalFileSource::mkdir(const QString &path)
{
    const bool ok = QDir().mkdir(path);
    Q_EMIT opFinished(parentPath(path), ok ? QString() : QStringLiteral("폴더를 만들 수 없습니다: %1").arg(path));
}

void LocalFileSource::touch(const QString &path)
{
    QFile f(path);
    QString err;
    if (f.exists())
        err = QStringLiteral("같은 이름의 파일이 이미 있습니다: %1").arg(path);
    else if (!f.open(QIODevice::WriteOnly))
        err = QStringLiteral("파일을 만들 수 없습니다: %1").arg(f.errorString());
    Q_EMIT opFinished(parentPath(path), err);
}

void LocalFileSource::rename(const QString &from, const QString &to)
{
    const bool ok = QDir().rename(from, to);
    Q_EMIT opFinished(parentPath(from), ok ? QString() : QStringLiteral("이름을 바꿀 수 없습니다: %1").arg(from));
}

void LocalFileSource::remove(const QStringList &paths, bool toTrash)
{
    QString err;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        bool ok;
        if (toTrash)
            ok = QFile::moveToTrash(p);
        else if (fi.isDir() && !fi.isSymLink())
            ok = QDir(p).removeRecursively();
        else
            ok = QFile::remove(p);
        if (!ok) {
            err = toTrash ? QStringLiteral("휴지통으로 이동할 수 없습니다: %1").arg(p)
                          : QStringLiteral("삭제할 수 없습니다: %1").arg(p);
            break;
        }
    }
    Q_EMIT opFinished(paths.isEmpty() ? QString() : parentPath(paths.first()), err);
}

void LocalFileSource::chmod(const QStringList &paths, quint32 mode, bool recursive)
{
    QString err;
    const QFileDevice::Permissions perms = permissionsFromMode(mode);
    for (const QString &p : paths) {
        if (!QFile::setPermissions(p, perms)) {
            err = QStringLiteral("권한을 바꿀 수 없습니다: %1").arg(p);
            break;
        }
        if (recursive && QFileInfo(p).isDir()) {
            QDirIterator it(p, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext())
                QFile::setPermissions(it.next(), perms);
        }
    }
    Q_EMIT opFinished(paths.isEmpty() ? QString() : parentPath(paths.first()), err);
}

void LocalFileSource::readFile(const QString &path, qint64 maxBytes, int purpose)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        Q_EMIT fileRead(path, {}, purpose, f.errorString());
        return;
    }
    if (f.size() > maxBytes) {
        Q_EMIT fileRead(path, {}, purpose, QStringLiteral("파일이 너무 큽니다 (최대 %1 MB).").arg(maxBytes / (1024 * 1024)));
        return;
    }
    Q_EMIT fileRead(path, f.readAll(), purpose, QString());
}

void LocalFileSource::writeFile(const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    QString err;
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        err = QStringLiteral("저장할 수 없습니다: %1").arg(f.errorString());
    Q_EMIT opFinished(parentPath(path), err);
}
