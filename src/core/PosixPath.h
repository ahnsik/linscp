#pragma once

#include <QString>
#include <QStringList>

// Helpers for remote (POSIX, always '/'-separated) paths.
namespace PosixPath {

inline QString normalize(const QString &path)
{
    const bool abs = path.startsWith(QLatin1Char('/'));
    QStringList out;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &p : parts) {
        if (p == QLatin1String("."))
            continue;
        if (p == QLatin1String("..")) {
            if (!out.isEmpty())
                out.removeLast();
            continue;
        }
        out << p;
    }
    const QString joined = out.join(QLatin1Char('/'));
    return abs ? QLatin1Char('/') + joined : (joined.isEmpty() ? QStringLiteral(".") : joined);
}

inline QString join(const QString &dir, const QString &name)
{
    if (name.startsWith(QLatin1Char('/')))
        return normalize(name);
    if (dir.endsWith(QLatin1Char('/')))
        return dir + name;
    return dir + QLatin1Char('/') + name;
}

inline QString parent(const QString &path)
{
    if (path == QLatin1String("/") || path.isEmpty())
        return QStringLiteral("/");
    QString p = path;
    while (p.size() > 1 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
    const int i = p.lastIndexOf(QLatin1Char('/'));
    return i <= 0 ? QStringLiteral("/") : p.left(i);
}

inline QString baseName(const QString &path)
{
    if (path == QLatin1String("/"))
        return path;
    QString p = path;
    while (p.size() > 1 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
    return p.mid(p.lastIndexOf(QLatin1Char('/')) + 1);
}

// Single-quote a string for a POSIX shell command line.
inline QString shellQuote(const QString &s)
{
    QString q = s;
    q.replace(QLatin1Char('\''), QLatin1String("'\\''"));
    return QLatin1Char('\'') + q + QLatin1Char('\'');
}

} // namespace PosixPath
