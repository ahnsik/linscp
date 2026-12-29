#include "core/FileUtil.h"

#include <QHash>
#include <QLocale>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

namespace FileUtil {

namespace {

struct TypeInfo { const char *kind; const char *label; };

const QHash<QString, TypeInfo> &typeTable()
{
    static const QHash<QString, TypeInfo> t = {
        {"txt", {"text", "텍스트 문서"}},      {"md", {"text", "Markdown 문서"}},
        {"log", {"text", "로그 파일"}},        {"csv", {"text", "CSV 데이터"}},
        {"rst", {"text", "텍스트 문서"}},      {"odt", {"text", "ODF 문서"}},
        {"doc", {"text", "Word 문서"}},        {"docx", {"text", "Word 문서"}},
        {"xls", {"text", "스프레드시트"}},     {"xlsx", {"text", "스프레드시트"}},
        {"png", {"image", "PNG 이미지"}},      {"jpg", {"image", "JPEG 이미지"}},
        {"jpeg", {"image", "JPEG 이미지"}},    {"gif", {"image", "GIF 이미지"}},
        {"svg", {"image", "SVG 이미지"}},      {"ico", {"image", "아이콘"}},
        {"webp", {"image", "WebP 이미지"}},    {"bmp", {"image", "BMP 이미지"}},
        {"gz", {"archive", "gzip 압축 파일"}}, {"tgz", {"archive", "gzip 압축 파일"}},
        {"zip", {"archive", "ZIP 압축 파일"}}, {"tar", {"archive", "tar 아카이브"}},
        {"xz", {"archive", "xz 압축 파일"}},   {"bz2", {"archive", "bzip2 압축 파일"}},
        {"7z", {"archive", "7-Zip 압축 파일"}},{"zst", {"archive", "zstd 압축 파일"}},
        {"deb", {"archive", "Debian 패키지"}}, {"rpm", {"archive", "RPM 패키지"}},
        {"iso", {"archive", "ISO 디스크 이미지"}},
        {"c", {"code", "C 소스"}},             {"h", {"code", "C 헤더"}},
        {"cpp", {"code", "C++ 소스"}},         {"hpp", {"code", "C++ 헤더"}},
        {"js", {"code", "JavaScript"}},        {"ts", {"code", "TypeScript"}},
        {"py", {"code", "Python 스크립트"}},   {"rb", {"code", "Ruby 스크립트"}},
        {"go", {"code", "Go 소스"}},           {"rs", {"code", "Rust 소스"}},
        {"java", {"code", "Java 소스"}},       {"php", {"code", "PHP 스크립트"}},
        {"html", {"code", "HTML 문서"}},       {"htm", {"code", "HTML 문서"}},
        {"css", {"code", "CSS 스타일시트"}},   {"xml", {"code", "XML 문서"}},
        {"sql", {"code", "SQL 스크립트"}},
        {"json", {"config", "JSON 파일"}},     {"conf", {"config", "설정 파일"}},
        {"cfg", {"config", "설정 파일"}},      {"ini", {"config", "설정 파일"}},
        {"yml", {"config", "YAML 파일"}},      {"yaml", {"config", "YAML 파일"}},
        {"toml", {"config", "TOML 파일"}},     {"pub", {"config", "SSH 공개 키"}},
        {"pdf", {"pdf", "PDF 문서"}},
        {"mp4", {"media", "MP4 동영상"}},      {"mkv", {"media", "MKV 동영상"}},
        {"avi", {"media", "AVI 동영상"}},      {"webm", {"media", "WebM 동영상"}},
        {"mp3", {"media", "MP3 오디오"}},      {"wav", {"media", "WAV 오디오"}},
        {"flac", {"media", "FLAC 오디오"}},    {"ogg", {"media", "Ogg 오디오"}},
        {"sh", {"exec", "셸 스크립트"}},       {"bash", {"exec", "셸 스크립트"}},
        {"exe", {"exec", "실행 파일"}},        {"bat", {"exec", "배치 파일"}},
        {"ps1", {"exec", "PowerShell 스크립트"}},
    };
    return t;
}

QString extensionOf(const QString &name)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == name.size() - 1)
        return {};
    return name.mid(dot + 1).toLower();
}

} // namespace

QString humanSize(quint64 b)
{
    const double kb = 1024.0, mb = kb * 1024, gb = mb * 1024, tb = gb * 1024;
    if (b < 1024)
        return QStringLiteral("%1 B").arg(b);
    if (b < mb)
        return QStringLiteral("%1 KB").arg(b / kb, 0, 'f', 1);
    if (b < gb)
        return QStringLiteral("%1 MB").arg(b / mb, 0, 'f', 1);
    if (b < tb)
        return QStringLiteral("%1 GB").arg(b / gb, 0, 'f', 2);
    return QStringLiteral("%1 TB").arg(b / tb, 0, 'f', 2);
}

QString permString(quint32 mode, bool isDir, bool isLink)
{
    QString s(10, QLatin1Char('-'));
    s[0] = isLink ? QLatin1Char('l') : isDir ? QLatin1Char('d') : QLatin1Char('-');
    const char rwx[] = "rwxrwxrwx";
    for (int i = 0; i < 9; ++i)
        if (mode & (0400u >> i))
            s[i + 1] = QLatin1Char(rwx[i]);
    if (mode & 04000) s[3] = (mode & 0100) ? QLatin1Char('s') : QLatin1Char('S');
    if (mode & 02000) s[6] = (mode & 0010) ? QLatin1Char('s') : QLatin1Char('S');
    if (mode & 01000) s[9] = (mode & 0001) ? QLatin1Char('t') : QLatin1Char('T');
    return s;
}

QString octalString(quint32 mode)
{
    return QStringLiteral("%1").arg(mode & 07777, 4, 8, QLatin1Char('0'));
}

QString kind(const FileEntry &e)
{
    if (e.isParent())
        return QStringLiteral("up");
    if (e.isDir)
        return QStringLiteral("folder");
    const auto it = typeTable().constFind(extensionOf(e.name));
    if (it != typeTable().constEnd())
        return QString::fromLatin1(it->kind);
    if (e.name.startsWith(QLatin1Char('.')))
        return QStringLiteral("config");
    if (e.mode & 0111)
        return QStringLiteral("exec");
    return QStringLiteral("file");
}

QString typeName(const FileEntry &e)
{
    if (e.isParent())
        return QStringLiteral("상위 디렉터리");
    if (e.isDir)
        return e.isLink ? QStringLiteral("폴더 링크") : QStringLiteral("파일 폴더");
    const QString ext = extensionOf(e.name);
    const auto it = typeTable().constFind(ext);
    QString label;
    if (it != typeTable().constEnd())
        label = QString::fromUtf8(it->label);
    else if (e.name.startsWith(QLatin1Char('.')))
        label = QStringLiteral("숨김 설정 파일");
    else if (!ext.isEmpty())
        label = ext.toUpper() + QStringLiteral(" 파일");
    else
        label = (e.mode & 0111) ? QStringLiteral("실행 파일") : QStringLiteral("파일");
    return e.isLink ? label + QStringLiteral(" (링크)") : label;
}

QIcon icon(const QString &name)
{
    static QHash<QString, QIcon> cache;
    auto it = cache.find(name);
    if (it == cache.end()) {
        // Rendered with QSvgRenderer (Qt6::Svg is linked) rather than the SVG icon-engine
        // plugin, which is a separate optional package on many Linux distributions.
        QIcon ic;
        QSvgRenderer svg(QStringLiteral(":/icons/%1.svg").arg(name));
        if (svg.isValid()) {
            for (int px : {16, 20, 24, 32, 40, 48, 64, 96, 128, 144}) {
                QPixmap pm(px, px);
                pm.fill(Qt::transparent);
                QPainter p(&pm);
                svg.render(&p);
                p.end();
                ic.addPixmap(pm);
            }
        }
        it = cache.insert(name, ic);
    }
    return *it;
}

QIcon fileIcon(const FileEntry &e)
{
    const QString k = kind(e);
    if (k == QLatin1String("folder"))
        return icon(e.isLink ? QStringLiteral("folder-link") : QStringLiteral("folder"));
    if (k == QLatin1String("up"))
        return icon(QStringLiteral("folder-up"));
    if (k == QLatin1String("file"))
        return icon(QStringLiteral("file"));
    return icon(QStringLiteral("file-") + k);
}

QString formatTime(const QDateTime &t)
{
    return t.isValid() ? t.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

QString formatDuration(qint64 s)
{
    if (s < 0)
        s = 0;
    return QStringLiteral("%1:%2:%3")
        .arg(s / 3600, 2, 10, QLatin1Char('0'))
        .arg((s / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(s % 60, 2, 10, QLatin1Char('0'));
}

bool looksLikeText(const QString &fileName)
{
    FileEntry e;
    e.name = fileName;
    const QString k = kind(e);
    const QString ext = extensionOf(fileName);
    if (ext == QLatin1String("doc") || ext == QLatin1String("docx") || ext == QLatin1String("xls")
        || ext == QLatin1String("xlsx") || ext == QLatin1String("odt"))
        return false;
    return k == QLatin1String("text") || k == QLatin1String("code") || k == QLatin1String("config")
        || (k == QLatin1String("exec") && (ext == QLatin1String("sh") || ext == QLatin1String("bash")
                                            || ext == QLatin1String("ps1") || ext == QLatin1String("bat")))
        || ext.isEmpty();
}

} // namespace FileUtil
