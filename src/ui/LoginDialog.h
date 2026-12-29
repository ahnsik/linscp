#pragma once

#include "core/SiteStore.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QListWidget;
class QSpinBox;

// Site manager: saved sites on the left, connection form on the right.
class LoginDialog : public QDialog {
    Q_OBJECT
public:
    explicit LoginDialog(QWidget *parent = nullptr);
    SessionConfig config() const;

private:
    void loadSite(int row);
    void saveSite();
    void deleteSite();
    void newSite();

    QVector<SessionConfig> m_sites;
    QListWidget *m_list;
    QLineEdit   *m_name;
    QComboBox   *m_protocol;
    QLineEdit   *m_host;
    QSpinBox    *m_port;
    QLineEdit   *m_user;
    QLineEdit   *m_password;
    QLineEdit   *m_keyFile;
    QLineEdit   *m_remoteDir;
    QLineEdit   *m_localDir;
};
