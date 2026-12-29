#pragma once

#include "core/FileEntry.h"

#include <QPointer>
#include <QStringList>
#include <QUrl>
#include <QWidget>

class QAction;
class QActionGroup;
class QComboBox;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QListView;
class QModelIndex;
class QPlainTextEdit;
class QSplitter;
class QStackedWidget;
class QStandardItem;
class QStandardItemModel;
class QToolButton;
class QTreeView;
class FileListModel;
class FileSortProxy;
class FileSource;
class TerminalPanel;

// One side of the window: header, navigation / action toolbars, directory tree,
// file list (details / list / small / large icons, optional preview), selection
// info and the terminal underneath.
class FilePane : public QWidget {
    Q_OBJECT
public:
    enum class ViewMode { Details, List, SmallIcons, LargeIcons };

    FilePane(FileSource *source, const QString &paneId, QWidget *parent = nullptr);
    ~FilePane() override;

    void setSource(FileSource *source);
    FileSource *source() const { return m_source; }
    QString paneId() const { return m_paneId; }
    QString currentPath() const { return m_path; }

    void setHeader(const QString &icon, const QString &title, const QString &subtitle, const QString &meta);
    void setTerminal(TerminalPanel *terminal);
    TerminalPanel *terminal() const { return m_terminal; }
    QSplitter *verticalSplitter() const { return m_vsplit; }
    void setActive(bool active);
    void setConnecting(const QString &message);     // disables the pane and shows a message
    void setBookmarkScope(const QString &scope);

    void navigate(const QString &path, bool record = true);
    void refresh();
    FileEntryList selectedEntries() const;
    FileEntry entryByName(const QString &name, bool *found) const;

public Q_SLOTS:
    void goBack();
    void goForward();
    void goUp();
    void goHome();
    void openSelected();
    void createFolder();
    void createFile();
    void editSelected();
    void renameSelected();
    void trashSelected();
    void deleteSelected();
    void showProperties();
    void selectByMask();
    void selectAllItems();
    void invertSelection();
    void clearSelection();
    void selectSameExtension();
    void toggleFind();
    void toggleHidden();
    void toggleTree();
    void togglePreview();
    void setViewMode(FilePane::ViewMode mode);
    void transferSelected();
    void addBookmark();

Q_SIGNALS:
    void transferRequested(FilePane *pane, const FileEntryList &entries);
    void dropFromPane(const QString &sourcePaneId, const QStringList &names);
    void localFilesDropped(const QList<QUrl> &urls);
    void openRemoteRequested(FilePane *pane, const FileEntry &entry);
    void pathChanged(const QString &path);
    void focusedIn(FilePane *pane);

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    void buildUi();
    QAction *makeAction(const QString &icon, const QString &text, const QKeySequence &key, void (FilePane::*slot)());
    void connectSource();
    void onListed(const QString &path, const FileEntryList &entries);
    void onListFailed(const QString &path, const QString &error);
    void onOpFinished(const QString &dir, const QString &error);
    void onFileRead(const QString &path, const QByteArray &data, int purpose, const QString &error);
    void updateCombo();
    void updateInfo();
    void updateActions();
    void updatePreview();
    void updateTreeSelection();
    void updateRemoteTree(const QString &path, const FileEntryList &entries);
    QStandardItem *remoteTreeItem(const QString &path, bool create);
    void selectNames(const QStringList &names);
    void activateIndex(const QModelIndex &proxyIndex);
    QString fullPath(const QString &name) const;
    QWidget *currentView() const;

    QPointer<FileSource> m_source;
    QString              m_paneId;
    QString              m_path;
    QString              m_pending;
    bool                 m_pendingRecord = false;
    QStringList          m_back, m_forward;
    QStringList          m_keepSelection;
    QStringList          m_bookmarks;
    QString              m_bookmarkScope;
    QString              m_previewPath;

    FileListModel *m_model = nullptr;
    FileSortProxy *m_proxy = nullptr;

    QWidget        *m_header = nullptr;
    QLabel         *m_headerIcon = nullptr;
    QLabel         *m_title = nullptr;
    QLabel         *m_subtitle = nullptr;
    QLabel         *m_meta = nullptr;
    QWidget        *m_content = nullptr;
    QComboBox      *m_combo = nullptr;
    QWidget        *m_findBar = nullptr;
    QLineEdit      *m_findEdit = nullptr;
    QLabel         *m_findCount = nullptr;
    QSplitter      *m_hsplit = nullptr;
    QSplitter      *m_vsplit = nullptr;
    QTreeView      *m_tree = nullptr;
    QFileSystemModel   *m_localTree = nullptr;
    QStandardItemModel *m_remoteTree = nullptr;
    QStackedWidget *m_stack = nullptr;
    QTreeView      *m_details = nullptr;
    QListView      *m_icons = nullptr;
    QWidget        *m_preview = nullptr;
    QLabel         *m_pvIcon = nullptr;
    QLabel         *m_pvName = nullptr;
    QLabel         *m_pvInfo = nullptr;
    QStackedWidget *m_pvStack = nullptr;
    QPlainTextEdit *m_pvText = nullptr;
    QLabel         *m_pvImage = nullptr;
    QLabel         *m_infoLeft = nullptr;
    QLabel         *m_infoRight = nullptr;
    QLabel         *m_overlay = nullptr;
    QToolButton    *m_transferBtn = nullptr;
    TerminalPanel  *m_terminal = nullptr;
    ViewMode        m_viewMode = ViewMode::Details;

    QAction *m_actBack = nullptr, *m_actForward = nullptr, *m_actUp = nullptr;
    QAction *m_actEdit = nullptr, *m_actRename = nullptr, *m_actTrash = nullptr, *m_actDelete = nullptr;
    QAction *m_actProps = nullptr, *m_actTransfer = nullptr, *m_actFind = nullptr;
    QAction *m_actHidden = nullptr, *m_actTree = nullptr, *m_actPreview = nullptr;
    QAction *m_actViewDetails = nullptr, *m_actViewList = nullptr, *m_actViewSmall = nullptr, *m_actViewLarge = nullptr;
};
