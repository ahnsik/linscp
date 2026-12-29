#pragma once

#include <QMetaType>
#include <QString>

struct TransferJob {
    int     id = 0;
    bool    upload = true;     // true: local -> remote, false: remote -> local
    QString name;
    QString localPath;         // full local path of the source (upload) or destination (download)
    QString remotePath;        // full remote path of the destination (upload) or source (download)
    bool    isDir = false;
    quint64 size = 0;          // known size (0 for folders until scanned)
    bool    openWhenDone = false;
};

Q_DECLARE_METATYPE(TransferJob)
