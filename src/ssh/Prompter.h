#pragma once

#include <QString>

struct HostKeyInfo {
    QString host;
    int     port = 22;
    QString keyType;      // e.g. ssh-ed25519
    QString fingerprint;  // SHA256:...
    bool    mismatch = false;   // key differs from known_hosts entry
};

// Interactive questions asked by connection code. Implementations must be
// callable from any thread (they block the calling worker thread until the
// user answers).
class Prompter {
public:
    virtual ~Prompter() = default;

    enum class HostKeyDecision { Reject, AcceptOnce, AcceptAndSave };
    virtual HostKeyDecision confirmHostKey(const HostKeyInfo &info) = 0;

    // Returns false when the user cancelled.
    virtual bool askSecret(const QString &title, const QString &label, QString *out) = 0;
};
