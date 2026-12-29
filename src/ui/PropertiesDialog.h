#pragma once

#include "core/FileEntry.h"

#include <QDialog>

class QCheckBox;
class QLineEdit;

// Properties of the selected item(s) with a chmod editor (rwx x 3 + octal).
class PropertiesDialog : public QDialog {
    Q_OBJECT
public:
    PropertiesDialog(const FileEntryList &entries, const QString &dir, bool remote, QWidget *parent = nullptr);

    quint32 mode() const;
    bool    recursive() const;
    bool    modeChanged() const;

private:
    void syncOctal();
    void syncChecks();

    QCheckBox *m_bits[9] = {};
    QLineEdit *m_octal = nullptr;
    QCheckBox *m_recursive = nullptr;
    quint32    m_initial = 0;
    bool       m_mixed = false;
    bool       m_updating = false;
};
