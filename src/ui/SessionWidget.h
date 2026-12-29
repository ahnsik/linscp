#pragma once

#include "core/FileEntry.h"
#include "core/SiteStore.h"
#include "transfer/TransferTypes.h"

#include <QDateTime>
#include <QUrl>
#include <QWidget>

class QSplitter;
class FilePane;
class GuiPrompter;
class LocalFileSource;
class RemoteFileSource;
class TerminalPanel;
class TransferQueue;

// One connection tab: local pane + terminal (left), remote pane + SSH terminal (right).
class SessionWidget : public QWidget {
    Q_OBJECT
public:
    SessionWidget(const SessionConfig &cfg, GuiPrompter *prompter, QWidget *parent = nullptr);
    ~SessionWidget() override;

    void connectToHost();
    void reconnect();

    FilePane *activePane() const { return m_active; }
    FilePane *localPane() const { return m_localPane; }
    FilePane *remotePane() const { return m_remotePane; }
    TerminalPanel *localTerminal() const { return m_localTerm; }
    TerminalPanel *remoteTerminal() const { return m_remoteTerm; }
    TransferQueue *queue() const { return m_queue; }
    RemoteFileSource *remote() const { return m_remote; }

    bool      isConnected() const;
    QDateTime connectedSince() const { return m_connectedAt; }
    QString   title() const;
    QString   serverInfo() const;
    SessionConfig config() const;
    void      switchPane();
    void      toggleTerminals();

Q_SIGNALS:
    void stateChanged();
    void activePaneChanged(FilePane *pane);

private:
    void createRemote();
    void onConnected();
    void onConnectFailed(const QString &error);
    void onConnectionLost(const QString &error);
    void setActivePane(FilePane *pane);
    void upload(const FileEntryList &entries);
    void uploadUrls(const QList<QUrl> &urls);
    void download(const FileEntryList &entries, bool open = false);
    void onJobFinished(const TransferJob &job, const QString &error);
    void cdInTerminal(TerminalPanel *term, FilePane *pane);

    SessionConfig     m_cfg;
    GuiPrompter      *m_prompter;
    LocalFileSource  *m_local = nullptr;
    RemoteFileSource *m_remote = nullptr;
    FilePane         *m_localPane = nullptr;
    FilePane         *m_remotePane = nullptr;
    FilePane         *m_active = nullptr;
    TerminalPanel    *m_localTerm = nullptr;
    TerminalPanel    *m_remoteTerm = nullptr;
    TransferQueue    *m_queue = nullptr;
    QSplitter        *m_split = nullptr;
    QDateTime         m_connectedAt;
    QString           m_tempDir;
    bool              m_syncingSplit = false;
    bool              m_everConnected = false;
};
