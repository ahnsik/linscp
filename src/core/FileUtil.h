#pragma once

#include "core/FileEntry.h"

#include <QIcon>
#include <QString>

namespace FileUtil {

QString humanSize(quint64 bytes);
QString permString(quint32 mode, bool isDir, bool isLink);
QString octalString(quint32 mode);
QString typeName(const FileEntry &e);
QString kind(const FileEntry &e);          // folder, up, text, image, archive, code, config, pdf, media, exec, file
QIcon   fileIcon(const FileEntry &e);
QIcon   icon(const QString &name);         // ":/icons/<name>.svg", cached
QString formatTime(const QDateTime &t);
QString formatDuration(qint64 seconds);    // hh:mm:ss
bool    looksLikeText(const QString &fileName);

} // namespace FileUtil
