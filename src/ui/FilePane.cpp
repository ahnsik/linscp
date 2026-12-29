#include "ui/FilePane.h"

#include "core/FileUtil.h"
#include "core/SiteStore.h"
#include "fs/FileListModel.h"
#include "fs/FileSource.h"
#include "term/TerminalPanel.h"
#include "ui/PropertiesDialog.h"
#include "ui/TextEditorDialog.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

namespace {

constexpr int kTreePathRole = Qt::UserRole + 1;
constexpr int kTreeLoadedRole = Qt::UserRole + 2;
constexpr qint64 kEditMax = 5LL * 1024 * 1024;
constexpr qint64 kPreviewMax = 2LL * 1024 * 1024;

QString lastSegment(const QString &path)
{
    QString p = path;
    while (p.size() > 1 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
    return p.section(QLatin1Char('/'), -1);
}

bool samePath(const QString &a, const QString &b, bool caseInsensitive)
{
    auto trim = [](QString s) {
        while (s.size() > 1 && s.endsWith(QLatin1Char('/')) && !s.endsWith(QLatin1String(":/")))
            s.chop(1);
        return s;
    };
    return QString::compare(trim(a), trim(b), caseInsensitive ? Qt::CaseInsensitive : Qt::CaseSensitive) == 0;
}

QString extensionOf(const QString &name)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? name.mid(dot + 1).toLower() : QString();
}

} // namespace

FilePane::FilePane(FileSource *source, const QString &paneId, QWidget *parent)
    : QWidget(parent), m_source(source), m_paneId(paneId)
{
    m_model = new FileListModel(paneId, this);
    m_proxy = new FileSortProxy(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->setSortRole(FileListModel::SortRole);
    m_proxy->setDynamicSortFilter(true);
    buildUi();
    connectSource();
    connect(m_model, &FileListModel::itemsDropped, this,
            [this](const QString &src, const QStringList &names, const QList<QUrl> &urls) {
                if (!src.isEmpty())
                    Q_EMIT dropFromPane(src, names);
                else if (!urls.isEmpty())
                    Q_EMIT localFilesDropped(urls);
            });
    setActive(false);
}

FilePane::~FilePane() = default;

QAction *FilePane::makeAction(const QString &icon, const QString &text, const QKeySequence &key, void (FilePane::*slot)())
{
    auto *a = new QAction(FileUtil::icon(icon), text, this);
    if (!key.isEmpty()) {
        a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        a->setToolTip(QStringLiteral("%1 (%2)").arg(text, key.toString(QKeySequence::NativeText)));
    }
    if (slot)
        connect(a, &QAction::triggered, this, slot);
    addAction(a);
    return a;
}

void FilePane::buildUi()
{
    const bool remote = m_source && m_source->isRemote();

    // ---- header
    m_header = new QWidget(this);
    m_header->setObjectName(QStringLiteral("paneHeader"));
    m_header->setAttribute(Qt::WA_StyledBackground);
    m_headerIcon = new QLabel(m_header);
    m_title = new QLabel(m_header);
    m_title->setStyleSheet(QStringLiteral("font-weight:bold;"));
    m_subtitle = new QLabel(m_header);
    m_subtitle->setStyleSheet(QStringLiteral("color:#6f6f75;"));
    m_meta = new QLabel(m_header);
    m_meta->setStyleSheet(QStringLiteral("color:#6f6f75;"));
    auto *hh = new QHBoxLayout(m_header);
    hh->setContentsMargins(10, 5, 10, 5);
    hh->setSpacing(8);
    hh->addWidget(m_headerIcon);
    hh->addWidget(m_title);
    hh->addWidget(m_subtitle);
    hh->addStretch(1);
    hh->addWidget(m_meta);

    // ---- navigation toolbar
    auto *nav = new QToolBar(this);
    nav->setIconSize(QSize(16, 16));
    nav->setMovable(false);
    m_actBack    = makeAction(QStringLiteral("back"), QStringLiteral("뒤로"), QKeySequence(Qt::ALT | Qt::Key_Left), &FilePane::goBack);
    m_actForward = makeAction(QStringLiteral("forward"), QStringLiteral("앞으로"), QKeySequence(Qt::ALT | Qt::Key_Right), &FilePane::goForward);
    m_actUp      = makeAction(QStringLiteral("up"), QStringLiteral("상위 폴더"), QKeySequence(Qt::Key_Backspace), &FilePane::goUp);
    QAction *home    = makeAction(QStringLiteral("home"), QStringLiteral("홈 디렉터리"), {}, &FilePane::goHome);
    QAction *refresh = makeAction(QStringLiteral("refresh"), QStringLiteral("새로 고침"), QKeySequence(Qt::CTRL | Qt::Key_R), &FilePane::refresh);
    nav->addAction(m_actBack);
    nav->addAction(m_actForward);
    nav->addAction(m_actUp);
    nav->addAction(home);
    nav->addAction(refresh);

    m_combo = new QComboBox(nav);
    m_combo->setEditable(true);
    m_combo->setInsertPolicy(QComboBox::NoInsert);
    m_combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_combo->setMinimumContentsLength(18);
    m_combo->setToolTip(QStringLiteral("위치 — 경로를 입력하고 Enter"));
    nav->addWidget(m_combo);
    connect(m_combo->lineEdit(), &QLineEdit::returnPressed, this, [this] { navigate(m_combo->currentText()); });
    connect(m_combo, QOverload<int>::of(&QComboBox::activated), this, [this](int i) {
        const QString p = m_combo->itemData(i).toString();
        if (!p.isEmpty() && p != m_path)
            navigate(p);
    });

    QAction *bookmark = makeAction(QStringLiteral("bookmark"), QStringLiteral("현재 위치를 북마크에 추가"), {}, &FilePane::addBookmark);
    m_actFind = makeAction(QStringLiteral("search"), QStringLiteral("파일 찾기"), QKeySequence(Qt::CTRL | Qt::Key_F), &FilePane::toggleFind);
    m_actFind->setCheckable(true);
    nav->addAction(bookmark);
    nav->addAction(m_actFind);

    // ---- action toolbar
    auto *bar = new QToolBar(this);
    bar->setIconSize(QSize(16, 16));
    bar->setMovable(false);
    bar->addAction(makeAction(QStringLiteral("folder-plus"), QStringLiteral("새 폴더"), QKeySequence(Qt::Key_F7), &FilePane::createFolder));
    bar->addAction(makeAction(QStringLiteral("file-plus"), QStringLiteral("새 파일"), QKeySequence(Qt::SHIFT | Qt::Key_F4), &FilePane::createFile));
    bar->addSeparator();
    m_actEdit   = makeAction(QStringLiteral("edit"), QStringLiteral("편집"), QKeySequence(Qt::Key_F4), &FilePane::editSelected);
    m_actRename = makeAction(QStringLiteral("rename"), QStringLiteral("이름 바꾸기"), QKeySequence(Qt::Key_F2), &FilePane::renameSelected);
    m_actTrash  = makeAction(QStringLiteral("trash"), QStringLiteral("휴지통으로 이동"), QKeySequence(Qt::Key_Delete), &FilePane::trashSelected);
    m_actDelete = makeAction(QStringLiteral("delete"), QStringLiteral("영구 삭제"), QKeySequence(Qt::SHIFT | Qt::Key_Delete), &FilePane::deleteSelected);
    m_actProps  = makeAction(QStringLiteral("info"), QStringLiteral("속성 / 권한"), QKeySequence(Qt::Key_F9), &FilePane::showProperties);
    bar->addAction(m_actEdit);
    bar->addAction(m_actRename);
    bar->addAction(m_actTrash);
    bar->addAction(m_actDelete);
    bar->addAction(m_actProps);
    bar->addSeparator();

    auto *views = new QActionGroup(this);
    m_actViewDetails = makeAction(QStringLiteral("view-details"), QStringLiteral("보기: 자세히"), {}, nullptr);
    m_actViewList    = makeAction(QStringLiteral("view-list"), QStringLiteral("보기: 목록"), {}, nullptr);
    m_actViewSmall   = makeAction(QStringLiteral("view-small"), QStringLiteral("보기: 작은 아이콘"), {}, nullptr);
    m_actViewLarge   = makeAction(QStringLiteral("view-large"), QStringLiteral("보기: 큰 아이콘"), {}, nullptr);
    for (QAction *a : {m_actViewDetails, m_actViewList, m_actViewSmall, m_actViewLarge}) {
        a->setCheckable(true);
        views->addAction(a);
        bar->addAction(a);
    }
    m_actViewDetails->setChecked(true);
    connect(m_actViewDetails, &QAction::triggered, this, [this] { setViewMode(ViewMode::Details); });
    connect(m_actViewList, &QAction::triggered, this, [this] { setViewMode(ViewMode::List); });
    connect(m_actViewSmall, &QAction::triggered, this, [this] { setViewMode(ViewMode::SmallIcons); });
    connect(m_actViewLarge, &QAction::triggered, this, [this] { setViewMode(ViewMode::LargeIcons); });
    m_actPreview = makeAction(QStringLiteral("view-preview"), QStringLiteral("미리보기 창"), {}, &FilePane::togglePreview);
    m_actTree    = makeAction(QStringLiteral("tree"), QStringLiteral("트리 보기 On/Off"), {}, &FilePane::toggleTree);
    m_actHidden  = makeAction(QStringLiteral("eye"), QStringLiteral("숨김 파일 표시"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_H), &FilePane::toggleHidden);
    for (QAction *a : {m_actPreview, m_actTree, m_actHidden}) {
        a->setCheckable(true);
        bar->addAction(a);
    }
    m_actTree->setChecked(true);
    m_actHidden->setChecked(true);
    bar->addSeparator();
    bar->addAction(makeAction(QStringLiteral("select"), QStringLiteral("파일 선택 (마스크)"), QKeySequence(Qt::CTRL | Qt::Key_Plus), &FilePane::selectByMask));
    bar->addAction(makeAction(QStringLiteral("select-all"), QStringLiteral("모두 선택"), QKeySequence(Qt::CTRL | Qt::Key_A), &FilePane::selectAllItems));
    bar->addAction(makeAction(QStringLiteral("invert"), QStringLiteral("선택 반전"), QKeySequence(Qt::CTRL | Qt::Key_Asterisk), &FilePane::invertSelection));
    bar->addAction(makeAction(QStringLiteral("deselect"), QStringLiteral("선택 해제"), QKeySequence(Qt::CTRL | Qt::Key_Minus), &FilePane::clearSelection));

    auto *spacer = new QWidget(bar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(spacer);
    m_actTransfer = makeAction(remote ? QStringLiteral("download-light") : QStringLiteral("upload-light"),
                               remote ? QStringLiteral("다운로드") : QStringLiteral("업로드"),
                               QKeySequence(Qt::Key_F5), &FilePane::transferSelected);
    bar->addAction(m_actTransfer);
    m_transferBtn = qobject_cast<QToolButton *>(bar->widgetForAction(m_actTransfer));
    if (m_transferBtn) {
        m_transferBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        const QString c = remote ? QStringLiteral("#26a269") : QStringLiteral("#3584e4");
        const QString h = remote ? QStringLiteral("#1d7a46") : QStringLiteral("#1c71d8");
        m_transferBtn->setStyleSheet(QStringLiteral(
            "QToolButton{background:%1;color:white;border-radius:4px;padding:3px 10px;font-weight:bold;}"
            "QToolButton:hover{background:%2;} QToolButton:disabled{background:#b9c7d8;}").arg(c, h));
    }

    // ---- find bar
    m_findBar = new QWidget(this);
    m_findBar->setObjectName(QStringLiteral("findBar"));
    m_findBar->setAttribute(Qt::WA_StyledBackground);
    m_findBar->setStyleSheet(QStringLiteral("#findBar{background:#fff8e1;border-bottom:1px solid #f0d78c;}"));
    auto *fl = new QHBoxLayout(m_findBar);
    fl->setContentsMargins(8, 3, 4, 3);
    auto *findIcon = new QLabel(m_findBar);
    findIcon->setPixmap(FileUtil::icon(QStringLiteral("search")).pixmap(16, 16));
    m_findEdit = new QLineEdit(m_findBar);
    m_findEdit->setPlaceholderText(QStringLiteral("파일 이름으로 찾기 — 와일드카드 * ? 사용 가능"));
    m_findEdit->setClearButtonEnabled(true);
    m_findCount = new QLabel(m_findBar);
    auto *findClose = new QToolButton(m_findBar);
    findClose->setIcon(FileUtil::icon(QStringLiteral("delete")));
    findClose->setAutoRaise(true);
    fl->addWidget(findIcon);
    fl->addWidget(m_findEdit, 1);
    fl->addWidget(m_findCount);
    fl->addWidget(findClose);
    m_findBar->hide();
    connect(findClose, &QToolButton::clicked, this, &FilePane::toggleFind);
    connect(m_findEdit, &QLineEdit::textChanged, this, [this](const QString &t) {
        m_proxy->setNameFilter(t);
        int n = m_proxy->rowCount();
        if (n > 0 && m_model->rowCount() > 0 && m_model->entry(m_proxy->mapToSource(m_proxy->index(0, 0)).row()).isParent())
            --n;
        m_findCount->setText(t.isEmpty() ? QString() : QStringLiteral("%1개 일치").arg(n));
        updateInfo();
    });
    m_findEdit->installEventFilter(this);

    // ---- tree
    m_tree = new QTreeView(this);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setMinimumWidth(120);
    m_tree->installEventFilter(this);
    if (remote) {
        m_remoteTree = new QStandardItemModel(this);
        m_tree->setModel(m_remoteTree);
        connect(m_tree, &QTreeView::expanded, this, [this](const QModelIndex &idx) {
            if (!idx.data(kTreeLoadedRole).toBool() && m_source)
                m_source->list(idx.data(kTreePathRole).toString());
        });
        connect(m_tree, &QTreeView::clicked, this, [this](const QModelIndex &idx) {
            navigate(idx.data(kTreePathRole).toString());
        });
    } else {
        m_localTree = new QFileSystemModel(this);
        m_localTree->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Drives | QDir::Hidden);
        m_localTree->setRootPath(QString());
        m_tree->setModel(m_localTree);
        for (int c = 1; c < m_localTree->columnCount(); ++c)
            m_tree->hideColumn(c);
        connect(m_tree, &QTreeView::clicked, this, [this](const QModelIndex &idx) {
            navigate(m_localTree->filePath(idx));
        });
    }

    // ---- details view
    m_details = new QTreeView(this);
    m_details->setModel(m_proxy);
    m_details->setRootIsDecorated(false);
    m_details->setItemsExpandable(false);
    m_details->setUniformRowHeights(true);
    m_details->setAlternatingRowColors(true);
    m_details->setSortingEnabled(true);
    m_details->sortByColumn(FileListModel::Name, Qt::AscendingOrder);
    m_details->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_details->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_details->setAllColumnsShowFocus(true);
    m_details->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_details->setContextMenuPolicy(Qt::CustomContextMenu);
    m_details->setDragDropMode(QAbstractItemView::DragDrop);
    m_details->setDefaultDropAction(Qt::CopyAction);
    m_details->setDropIndicatorShown(true);
    m_details->setTextElideMode(Qt::ElideMiddle);
    QHeaderView *hdr = m_details->header();
    hdr->setStretchLastSection(false);
    hdr->setSectionsMovable(true);
    const int widths[] = {250, 80, 120, 128, 128, 92, 110};
    for (int c = 0; c < FileListModel::ColumnCount; ++c)
        hdr->resizeSection(c, widths[c]);
    m_details->installEventFilter(this);

    // ---- icon / list view sharing the selection
    m_icons = new QListView(this);
    m_icons->setModel(m_proxy);
    QItemSelectionModel *oldSel = m_icons->selectionModel();
    m_icons->setSelectionModel(m_details->selectionModel());
    delete oldSel;
    m_icons->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_icons->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_icons->setContextMenuPolicy(Qt::CustomContextMenu);
    m_icons->setDragDropMode(QAbstractItemView::DragDrop);
    m_icons->setDefaultDropAction(Qt::CopyAction);
    m_icons->setMovement(QListView::Static);
    m_icons->setResizeMode(QListView::Adjust);
    m_icons->setUniformItemSizes(true);
    m_icons->installEventFilter(this);

    m_overlay = new QLabel(this);
    m_overlay->setAlignment(Qt::AlignCenter);
    m_overlay->setWordWrap(true);
    m_overlay->setStyleSheet(QStringLiteral("color:#6f6f75;font-size:14px;padding:30px;background:palette(base);"));

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(m_details);
    m_stack->addWidget(m_icons);
    m_stack->addWidget(m_overlay);

    // ---- preview
    m_preview = new QWidget(this);
    m_preview->setMinimumWidth(200);
    auto *pv = new QVBoxLayout(m_preview);
    pv->setContentsMargins(10, 10, 10, 10);
    m_pvIcon = new QLabel(m_preview);
    m_pvIcon->setAlignment(Qt::AlignCenter);
    m_pvName = new QLabel(m_preview);
    m_pvName->setAlignment(Qt::AlignCenter);
    m_pvName->setWordWrap(true);
    m_pvName->setStyleSheet(QStringLiteral("font-weight:bold;"));
    m_pvInfo = new QLabel(m_preview);
    m_pvInfo->setWordWrap(true);
    m_pvInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_pvStack = new QStackedWidget(m_preview);
    m_pvText = new QPlainTextEdit(m_preview);
    m_pvText->setReadOnly(true);
    m_pvText->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono(QStringLiteral("monospace"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSizeF(9);
    m_pvText->setFont(mono);
    m_pvImage = new QLabel(m_preview);
    m_pvImage->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_pvStack->addWidget(m_pvText);
    m_pvStack->addWidget(m_pvImage);
    pv->addWidget(m_pvIcon);
    pv->addWidget(m_pvName);
    pv->addWidget(m_pvInfo);
    pv->addWidget(m_pvStack, 1);
    m_preview->hide();

    m_hsplit = new QSplitter(Qt::Horizontal, this);
    m_hsplit->addWidget(m_tree);
    m_hsplit->addWidget(m_stack);
    m_hsplit->addWidget(m_preview);
    m_hsplit->setStretchFactor(0, 0);
    m_hsplit->setStretchFactor(1, 1);
    m_hsplit->setStretchFactor(2, 0);
    m_hsplit->setSizes({190, 600, 0});
    m_hsplit->setCollapsible(1, false);

    // ---- selection info bar
    auto *info = new QWidget(this);
    info->setObjectName(QStringLiteral("infoBar"));
    info->setAttribute(Qt::WA_StyledBackground);
    info->setStyleSheet(QStringLiteral("#infoBar{background:#f7f6f4;border-top:1px solid #e5e3de;} #infoBar QLabel{color:#555;}"));
    m_infoLeft = new QLabel(info);
    m_infoLeft->setTextFormat(Qt::RichText);
    m_infoRight = new QLabel(info);
    m_infoRight->setStyleSheet(QStringLiteral("color:#7a7a80;"));
    auto *il = new QHBoxLayout(info);
    il->setContentsMargins(10, 3, 10, 3);
    il->addWidget(m_infoLeft, 1);
    il->addWidget(m_infoRight);

    for (QToolBar *tb : {nav, bar})
        tb->setStyleSheet(QStringLiteral(
            "QToolBar{border:0;spacing:1px;padding:1px 4px;}"
            "QToolBar QToolButton{border:1px solid transparent;border-radius:4px;padding:2px;}"
            "QToolBar QToolButton:hover{background:#ecebe9;border-color:#d9d7d3;}"
            "QToolBar QToolButton:checked{background:#dbe8fb;border-color:#9fc0ef;}"
            "QToolBar QToolButton:pressed{background:#cfdff7;}"));

    m_content = new QWidget(this);
    auto *cl = new QVBoxLayout(m_content);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(0);
    cl->addWidget(nav);
    cl->addWidget(bar);
    cl->addWidget(m_findBar);
    cl->addWidget(m_hsplit, 1);
    cl->addWidget(info);

    m_vsplit = new QSplitter(Qt::Vertical, this);
    m_vsplit->addWidget(m_content);
    m_vsplit->setCollapsible(0, false);
    m_vsplit->setHandleWidth(5);

    auto *ml = new QVBoxLayout(this);
    ml->setContentsMargins(0, 0, 0, 0);
    ml->setSpacing(0);
    ml->addWidget(m_header);
    ml->addWidget(m_vsplit, 1);

    // ---- view signals
    for (QAbstractItemView *v : {static_cast<QAbstractItemView *>(m_details), static_cast<QAbstractItemView *>(m_icons)}) {
        connect(v, &QAbstractItemView::doubleClicked, this, &FilePane::activateIndex);
        connect(v, &QWidget::customContextMenuRequested, this, [this, v](const QPoint &pos) {
            const QModelIndex idx = v->indexAt(pos);
            QMenu menu(this);
            if (idx.isValid() && !selectedEntries().isEmpty()) {
                menu.addAction(FileUtil::icon(QStringLiteral("open")), QStringLiteral("열기"), this, &FilePane::openSelected);
                menu.addAction(m_actEdit);
                menu.addSeparator();
                menu.addAction(m_actTransfer->icon().isNull() ? QIcon() : FileUtil::icon(m_source && m_source->isRemote() ? QStringLiteral("download") : QStringLiteral("upload")),
                               m_actTransfer->text(), this, &FilePane::transferSelected);
                menu.addAction(FileUtil::icon(QStringLiteral("copy")), QStringLiteral("경로 복사"), this, [this] {
                    QStringList paths;
                    for (const FileEntry &e : selectedEntries())
                        paths << fullPath(e.name);
                    QApplication::clipboard()->setText(paths.join(QLatin1Char('\n')));
                });
                menu.addSeparator();
                menu.addAction(m_actRename);
                menu.addAction(m_actTrash);
                menu.addAction(m_actDelete);
                menu.addSeparator();
                menu.addAction(m_actProps);
            } else {
                menu.addAction(FileUtil::icon(QStringLiteral("folder-plus")), QStringLiteral("새 폴더…"), this, &FilePane::createFolder);
                menu.addAction(FileUtil::icon(QStringLiteral("file-plus")), QStringLiteral("새 파일…"), this, &FilePane::createFile);
                menu.addSeparator();
                menu.addAction(FileUtil::icon(QStringLiteral("refresh")), QStringLiteral("새로 고침"), this, &FilePane::refresh);
                menu.addAction(FileUtil::icon(QStringLiteral("select-all")), QStringLiteral("모두 선택"), this, &FilePane::selectAllItems);
                menu.addAction(m_actHidden);
                if (m_terminal) {
                    menu.addSeparator();
                    menu.addAction(FileUtil::icon(QStringLiteral("terminal")), QStringLiteral("터미널에서 이 폴더로 이동"),
                                   m_terminal, &TerminalPanel::cdHereRequested);
                }
            }
            menu.exec(v->viewport()->mapToGlobal(pos));
        });
    }
    connect(m_details->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        updateInfo();
        updateActions();
        updatePreview();
    });
    connect(m_proxy, &QAbstractItemModel::modelReset, this, &FilePane::updateInfo);
    updateActions();
}

void FilePane::connectSource()
{
    if (!m_source)
        return;
    connect(m_source, &FileSource::listed, this, &FilePane::onListed);
    connect(m_source, &FileSource::listFailed, this, &FilePane::onListFailed);
    connect(m_source, &FileSource::opFinished, this, &FilePane::onOpFinished);
    connect(m_source, &FileSource::fileRead, this, &FilePane::onFileRead);
}

void FilePane::setSource(FileSource *source)
{
    if (m_source)
        disconnect(m_source, nullptr, this, nullptr);
    m_source = source;
    m_pending.clear();
    if (m_remoteTree)
        m_remoteTree->clear();
    connectSource();
}

void FilePane::setHeader(const QString &icon, const QString &title, const QString &subtitle, const QString &meta)
{
    m_headerIcon->setPixmap(FileUtil::icon(icon).pixmap(16, 16));
    m_title->setText(title);
    m_subtitle->setText(subtitle);
    m_meta->setText(meta);
}

void FilePane::setTerminal(TerminalPanel *terminal)
{
    m_terminal = terminal;
    m_vsplit->addWidget(terminal);
    m_vsplit->setStretchFactor(0, 1);
    m_vsplit->setStretchFactor(1, 0);
    m_vsplit->setSizes({520, 230});
    connect(terminal, &TerminalPanel::collapseToggled, this, [this](bool collapsed) {
        const int total = m_vsplit->height();
        const int th = collapsed ? m_terminal->headerHeight() : std::max(160, total / 3);
        m_vsplit->setSizes({total - th, th});
    });
}

void FilePane::setActive(bool active)
{
    m_header->setStyleSheet(QStringLiteral(
        "#paneHeader{background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #fbfbfb,stop:1 #f0efed);"
        "border-bottom:1px solid #e5e3de;border-top:2px solid %1;}").arg(active ? QStringLiteral("#3584e4") : QStringLiteral("transparent")));
}

void FilePane::setConnecting(const QString &message)
{
    m_overlay->setText(message);
    m_stack->setCurrentWidget(m_overlay);
    for (QToolBar *tb : m_content->findChildren<QToolBar *>())
        tb->setEnabled(false);
    m_tree->setEnabled(false);
    m_infoLeft->setText(message.section(QLatin1Char('\n'), 0, 0).toHtmlEscaped());
    m_infoRight->clear();
}

void FilePane::setBookmarkScope(const QString &scope)
{
    m_bookmarkScope = scope;
    m_bookmarks = SiteStore::bookmarks(scope);
    updateCombo();
}

QString FilePane::fullPath(const QString &name) const
{
    return m_source ? m_source->joinPath(m_path, name) : name;
}

QWidget *FilePane::currentView() const
{
    return m_viewMode == ViewMode::Details ? static_cast<QWidget *>(m_details) : static_cast<QWidget *>(m_icons);
}

// ------------------------------------------------------------------ navigation

void FilePane::navigate(const QString &path, bool record)
{
    if (!m_source || path.trimmed().isEmpty())
        return;
    const QString p = m_source->normalizePath(path, m_path.isEmpty() ? m_source->homePath() : m_path);
    m_pending = p;
    m_pendingRecord = record;
    m_infoLeft->setText(QStringLiteral("읽는 중… %1").arg(p.toHtmlEscaped()));
    m_source->list(p);
}

void FilePane::refresh()
{
    if (m_path.isEmpty() || !m_source)
        return;
    if (m_keepSelection.isEmpty())
        for (const FileEntry &e : selectedEntries())
            m_keepSelection << e.name;
    m_pending = m_path;
    m_pendingRecord = false;
    m_source->list(m_path);
}

void FilePane::goBack()
{
    if (m_back.isEmpty())
        return;
    const QString target = m_back.takeLast();
    m_forward << m_path;
    navigate(target, false);
}

void FilePane::goForward()
{
    if (m_forward.isEmpty())
        return;
    const QString target = m_forward.takeLast();
    m_back << m_path;
    navigate(target, false);
}

void FilePane::goUp()
{
    if (!m_source || m_path.isEmpty() || m_source->isRoot(m_path))
        return;
    m_keepSelection = QStringList{lastSegment(m_path)};
    navigate(m_source->parentPath(m_path));
}

void FilePane::goHome()
{
    if (m_source)
        navigate(m_source->homePath());
}

void FilePane::onListed(const QString &path, const FileEntryList &entries)
{
    if (m_remoteTree)
        updateRemoteTree(path, entries);
    if (path != m_pending)
        return;
    m_pending.clear();

    const bool same = !m_path.isEmpty() && path == m_path;
    QStringList keep = m_keepSelection;
    m_keepSelection.clear();
    const int scroll = same ? m_details->verticalScrollBar()->value() : 0;
    if (m_pendingRecord && !m_path.isEmpty() && !same) {
        m_back << m_path;
        m_forward.clear();
    }
    m_path = path;
    m_model->setEntries(path, entries, !m_source->isRoot(path), !m_source->isRemote());

    for (QToolBar *tb : m_content->findChildren<QToolBar *>())
        tb->setEnabled(true);
    m_tree->setEnabled(true);
    if (m_stack->currentWidget() == m_overlay)
        m_stack->setCurrentWidget(currentView());

    if (!keep.isEmpty())
        selectNames(keep);
    else if (m_proxy->rowCount() > 0)
        m_details->selectionModel()->setCurrentIndex(m_proxy->index(0, 0), QItemSelectionModel::NoUpdate);
    if (same)
        m_details->verticalScrollBar()->setValue(scroll);

    updateCombo();
    updateTreeSelection();
    updateInfo();
    updateActions();
    updatePreview();
    Q_EMIT pathChanged(path);
}

void FilePane::onListFailed(const QString &path, const QString &error)
{
    if (m_remoteTree) {
        if (QStandardItem *it = remoteTreeItem(path, false)) {
            it->removeRows(0, it->rowCount());
            it->setData(true, kTreeLoadedRole);
        }
    }
    if (path != m_pending)
        return;
    m_pending.clear();
    updateInfo();
    if (m_path.isEmpty()) {
        // First listing failed (e.g. configured start folder missing): fall back.
        const QString home = m_source->homePath();
        if (!samePath(path, home, false)) {
            navigate(home, false);
            return;
        }
        if (!m_source->isRoot(path)) {
            navigate(m_source->rootPath(), false);
            return;
        }
    }
    QMessageBox::warning(this, QStringLiteral("폴더를 열 수 없음"), error);
}

void FilePane::onOpFinished(const QString &dir, const QString &error)
{
    if (!error.isEmpty()) {
        m_keepSelection.clear();
        QMessageBox::warning(this, QStringLiteral("작업 실패"), error);
    }
#ifdef Q_OS_WIN
    const bool ci = m_source && !m_source->isRemote();
#else
    const bool ci = false;
#endif
    if (dir.isEmpty() || samePath(dir, m_path, ci))
        refresh();
}

void FilePane::selectNames(const QStringList &names)
{
    QItemSelectionModel *sm = m_details->selectionModel();
    QItemSelection sel;
    QModelIndex first;
    for (const QString &n : names) {
        const int row = m_model->rowOfName(n);
        if (row < 0)
            continue;
        const QModelIndex idx = m_proxy->mapFromSource(m_model->index(row, 0));
        if (!idx.isValid())
            continue;
        sel.select(idx, idx.siblingAtColumn(FileListModel::ColumnCount - 1));
        if (!first.isValid())
            first = idx;
    }
    sm->select(sel, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (first.isValid()) {
        sm->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
        m_details->scrollTo(first);
        m_icons->scrollTo(first);
    }
}

FileEntryList FilePane::selectedEntries() const
{
    FileEntryList out;
    QModelIndexList rows = m_details->selectionModel()->selectedRows(0);
    std::sort(rows.begin(), rows.end(), [](const QModelIndex &a, const QModelIndex &b) { return a.row() < b.row(); });
    for (const QModelIndex &i : rows) {
        const FileEntry &e = m_model->entry(m_proxy->mapToSource(i).row());
        if (!e.isParent())
            out << e;
    }
    return out;
}

FileEntry FilePane::entryByName(const QString &name, bool *found) const
{
    const int row = m_model->rowOfName(name);
    if (found)
        *found = row >= 0;
    return row >= 0 ? m_model->entry(row) : FileEntry();
}

void FilePane::activateIndex(const QModelIndex &proxyIndex)
{
    if (!proxyIndex.isValid() || !m_source)
        return;
    const FileEntry e = m_model->entry(m_proxy->mapToSource(proxyIndex).row());
    if (e.isParent()) {
        goUp();
        return;
    }
    if (e.isDir) {
        navigate(fullPath(e.name));
        return;
    }
    if (!m_source->isRemote()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(fullPath(e.name)));
        return;
    }
    if (FileUtil::looksLikeText(e.name) && static_cast<qint64>(e.size) <= kEditMax)
        m_source->readFile(fullPath(e.name), kEditMax, FileSource::Edit);
    else
        Q_EMIT openRemoteRequested(this, e);
}

void FilePane::openSelected()
{
    activateIndex(m_details->selectionModel()->currentIndex());
}

// ------------------------------------------------------------------ file operations

void FilePane::createFolder()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("새 폴더"), QStringLiteral("새 폴더 이름:"),
                                               QLineEdit::Normal, QStringLiteral("새 폴더"), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    if (name.contains(QLatin1Char('/'))) {
        QMessageBox::warning(this, QStringLiteral("새 폴더"), QStringLiteral("이름에 '/' 를 사용할 수 없습니다."));
        return;
    }
    m_keepSelection = QStringList{name};
    m_source->mkdir(fullPath(name));
}

void FilePane::createFile()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("새 파일"), QStringLiteral("새 파일 이름:"),
                                               QLineEdit::Normal, QStringLiteral("새 파일.txt"), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    if (name.contains(QLatin1Char('/'))) {
        QMessageBox::warning(this, QStringLiteral("새 파일"), QStringLiteral("이름에 '/' 를 사용할 수 없습니다."));
        return;
    }
    m_keepSelection = QStringList{name};
    m_source->touch(fullPath(name));
}

void FilePane::editSelected()
{
    const FileEntryList sel = selectedEntries();
    if (sel.size() != 1 || sel.first().isDir)
        return;
    const FileEntry &e = sel.first();
    if (static_cast<qint64>(e.size) > kEditMax) {
        QMessageBox::information(this, QStringLiteral("편집"), QStringLiteral("내장 편집기는 5 MB 이하의 파일만 열 수 있습니다."));
        return;
    }
    m_source->readFile(fullPath(e.name), kEditMax, FileSource::Edit);
}

void FilePane::renameSelected()
{
    const FileEntryList sel = selectedEntries();
    if (sel.size() != 1)
        return;
    const QString old = sel.first().name;
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("이름 바꾸기"), QStringLiteral("새 이름:"),
                                               QLineEdit::Normal, old, &ok).trimmed();
    if (!ok || name.isEmpty() || name == old)
        return;
    if (name.contains(QLatin1Char('/'))) {
        QMessageBox::warning(this, QStringLiteral("이름 바꾸기"), QStringLiteral("이름에 '/' 를 사용할 수 없습니다."));
        return;
    }
    m_keepSelection = QStringList{name};
    m_source->rename(fullPath(old), fullPath(name));
}

void FilePane::trashSelected()
{
    const FileEntryList sel = selectedEntries();
    if (sel.isEmpty())
        return;
    QStringList paths;
    for (const FileEntry &e : sel)
        paths << fullPath(e.name);
    m_source->remove(paths, true);
}

void FilePane::deleteSelected()
{
    const FileEntryList sel = selectedEntries();
    if (sel.isEmpty())
        return;
    QStringList names, paths;
    for (const FileEntry &e : sel) {
        names << e.name;
        paths << fullPath(e.name);
    }
    const QString list = names.mid(0, 8).join(QStringLiteral(", ")) + (names.size() > 8 ? QStringLiteral(" …") : QString());
    if (QMessageBox::warning(this, QStringLiteral("영구 삭제"),
                             QStringLiteral("선택한 %1개 항목을 영구적으로 삭제하시겠습니까?\n\n%2\n\n이 작업은 되돌릴 수 없습니다.")
                                 .arg(sel.size()).arg(list),
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    m_source->remove(paths, false);
}

void FilePane::showProperties()
{
    const FileEntryList sel = selectedEntries();
    if (sel.isEmpty())
        return;
    PropertiesDialog dlg(sel, m_path, m_source->isRemote(), this);
    if (dlg.exec() != QDialog::Accepted || !dlg.modeChanged())
        return;
    QStringList paths;
    for (const FileEntry &e : sel)
        paths << fullPath(e.name);
    m_keepSelection.clear();
    for (const FileEntry &e : sel)
        m_keepSelection << e.name;
    m_source->chmod(paths, dlg.mode(), dlg.recursive());
}

void FilePane::onFileRead(const QString &path, const QByteArray &data, int purpose, const QString &error)
{
    if (purpose == FileSource::Edit) {
        if (!error.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("파일을 열 수 없음"), error);
            return;
        }
        auto *dlg = new TextEditorDialog(path, data, m_source->isRemote(), this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        connect(dlg, &TextEditorDialog::saveRequested, this, [this, path](const QByteArray &bytes) {
            if (m_source)
                m_source->writeFile(path, bytes);
        });
        dlg->show();
        return;
    }
    if (purpose == FileSource::Preview && path == m_previewPath) {
        if (!error.isEmpty()) {
            m_pvText->setPlainText(error);
            m_pvStack->setCurrentWidget(m_pvText);
            return;
        }
        QPixmap pm;
        FileEntry probe;
        probe.name = lastSegment(path);
        if (FileUtil::kind(probe) == QLatin1String("image") && pm.loadFromData(data)) {
            m_pvImage->setPixmap(pm.scaledToWidth(std::min(pm.width(), std::max(120, m_preview->width() - 24)), Qt::SmoothTransformation));
            m_pvStack->setCurrentWidget(m_pvImage);
        } else {
            m_pvText->setPlainText(QString::fromUtf8(data.left(64 * 1024)));
            m_pvStack->setCurrentWidget(m_pvText);
        }
    }
}

void FilePane::transferSelected()
{
    const FileEntryList sel = selectedEntries();
    if (!sel.isEmpty())
        Q_EMIT transferRequested(this, sel);
}

// ------------------------------------------------------------------ selection

void FilePane::selectByMask()
{
    bool ok = false;
    const QString mask = QInputDialog::getText(this, QStringLiteral("파일 선택"),
                                               QStringLiteral("파일 마스크 (여러 개는 ; 로 구분, 예: *.txt; *.log):"),
                                               QLineEdit::Normal, QStringLiteral("*.*"), &ok);
    if (!ok || mask.trimmed().isEmpty())
        return;
    QVector<QRegularExpression> res;
    for (const QString &m : mask.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QString t = m.trimmed();
        res << (t == QLatin1String("*.*") || t == QLatin1String("*")
                    ? QRegularExpression(QStringLiteral(".*"))
                    : QRegularExpression(QRegularExpression::wildcardToRegularExpression(t), QRegularExpression::CaseInsensitiveOption));
    }
    QItemSelection sel;
    for (int r = 0; r < m_proxy->rowCount(); ++r) {
        const QModelIndex idx = m_proxy->index(r, 0);
        const FileEntry &e = m_model->entry(m_proxy->mapToSource(idx).row());
        if (e.isParent())
            continue;
        for (const QRegularExpression &re : res)
            if (re.match(e.name).hasMatch()) {
                sel.select(idx, idx.siblingAtColumn(FileListModel::ColumnCount - 1));
                break;
            }
    }
    m_details->selectionModel()->select(sel, QItemSelectionModel::Select | QItemSelectionModel::Rows);
}

void FilePane::selectAllItems()
{
    QItemSelection sel;
    for (int r = 0; r < m_proxy->rowCount(); ++r) {
        const QModelIndex idx = m_proxy->index(r, 0);
        if (!m_model->entry(m_proxy->mapToSource(idx).row()).isParent())
            sel.select(idx, idx.siblingAtColumn(FileListModel::ColumnCount - 1));
    }
    m_details->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

void FilePane::invertSelection()
{
    QItemSelection sel;
    for (int r = 0; r < m_proxy->rowCount(); ++r) {
        const QModelIndex idx = m_proxy->index(r, 0);
        if (!m_model->entry(m_proxy->mapToSource(idx).row()).isParent())
            sel.select(idx, idx.siblingAtColumn(FileListModel::ColumnCount - 1));
    }
    m_details->selectionModel()->select(sel, QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
}

void FilePane::clearSelection()
{
    m_details->selectionModel()->clearSelection();
}

void FilePane::selectSameExtension()
{
    const QModelIndex cur = m_details->selectionModel()->currentIndex();
    if (!cur.isValid())
        return;
    const QString ext = extensionOf(m_model->entry(m_proxy->mapToSource(cur).row()).name);
    if (ext.isEmpty())
        return;
    QItemSelection sel;
    for (int r = 0; r < m_proxy->rowCount(); ++r) {
        const QModelIndex idx = m_proxy->index(r, 0);
        const FileEntry &e = m_model->entry(m_proxy->mapToSource(idx).row());
        if (!e.isDir && extensionOf(e.name) == ext)
            sel.select(idx, idx.siblingAtColumn(FileListModel::ColumnCount - 1));
    }
    m_details->selectionModel()->select(sel, QItemSelectionModel::Select | QItemSelectionModel::Rows);
}

// ------------------------------------------------------------------ view toggles

void FilePane::toggleFind()
{
    const bool show = !m_findBar->isVisible();
    m_findBar->setVisible(show);
    m_actFind->setChecked(show);
    if (show) {
        m_findEdit->setFocus();
        m_findEdit->selectAll();
    } else {
        m_findEdit->clear();
        currentView()->setFocus();
    }
}

void FilePane::toggleHidden()
{
    const bool show = !m_proxy->showHidden();
    m_proxy->setShowHidden(show);
    m_actHidden->setChecked(show);
    if (m_localTree)
        m_localTree->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Drives | (show ? QDir::Hidden : QDir::Filters()));
    updateInfo();
}

void FilePane::toggleTree()
{
    m_tree->setVisible(!m_tree->isVisible());
    m_actTree->setChecked(m_tree->isVisible());
}

void FilePane::togglePreview()
{
    const bool show = !m_preview->isVisible();
    m_preview->setVisible(show);
    m_actPreview->setChecked(show);
    if (show) {
        QList<int> s = m_hsplit->sizes();
        if (s.size() == 3 && s[2] < 200) {
            s[1] = std::max(200, s[1] - 260);
            s[2] = 260;
            m_hsplit->setSizes(s);
        }
    }
    updatePreview();
}

void FilePane::setViewMode(ViewMode mode)
{
    m_viewMode = mode;
    switch (mode) {
    case ViewMode::Details:
        m_actViewDetails->setChecked(true);
        break;
    case ViewMode::List:
        m_icons->setViewMode(QListView::ListMode);
        m_icons->setFlow(QListView::TopToBottom);
        m_icons->setWrapping(true);
        m_icons->setIconSize(QSize(16, 16));
        m_icons->setGridSize(QSize(220, 22));
        m_icons->setWordWrap(false);
        m_actViewList->setChecked(true);
        break;
    case ViewMode::SmallIcons:
        m_icons->setViewMode(QListView::ListMode);
        m_icons->setFlow(QListView::LeftToRight);
        m_icons->setWrapping(true);
        m_icons->setIconSize(QSize(16, 16));
        m_icons->setGridSize(QSize(200, 24));
        m_icons->setWordWrap(false);
        m_actViewSmall->setChecked(true);
        break;
    case ViewMode::LargeIcons:
        m_icons->setViewMode(QListView::IconMode);
        m_icons->setFlow(QListView::LeftToRight);
        m_icons->setWrapping(true);
        m_icons->setIconSize(QSize(48, 48));
        m_icons->setGridSize(QSize(108, 92));
        m_icons->setWordWrap(true);
        m_actViewLarge->setChecked(true);
        break;
    }
    m_icons->setMovement(QListView::Static);
    m_icons->setResizeMode(QListView::Adjust);
    if (m_stack->currentWidget() != m_overlay)
        m_stack->setCurrentWidget(currentView());
}

void FilePane::addBookmark()
{
    if (m_path.isEmpty() || m_bookmarks.contains(m_path))
        return;
    m_bookmarks << m_path;
    if (!m_bookmarkScope.isEmpty())
        SiteStore::setBookmarks(m_bookmarkScope, m_bookmarks);
    updateCombo();
}

// ------------------------------------------------------------------ UI updates

void FilePane::updateCombo()
{
    if (!m_source || m_path.isEmpty())
        return;
    QSignalBlocker block(m_combo);
    m_combo->clear();
    QStringList chain;
    QString p = m_path;
    for (int guard = 0; guard < 256; ++guard) {
        chain.prepend(p);
        if (m_source->isRoot(p))
            break;
        const QString parent = m_source->parentPath(p);
        if (parent == p)
            break;
        p = parent;
    }
    for (int i = 0; i < chain.size(); ++i) {
        const QString &c = chain.at(i);
        QString label = m_source->isRoot(c) ? (m_source->isRemote() ? QStringLiteral("/") : QStringLiteral("/  (컴퓨터)")) : lastSegment(c);
        if (label.isEmpty())
            label = c;
        m_combo->addItem(FileUtil::icon(QStringLiteral("folder-color")), QString(i * 2, QLatin1Char(' ')) + label, c);
    }
    const int current = m_combo->count() - 1;
    if (!m_bookmarks.isEmpty()) {
        m_combo->insertSeparator(m_combo->count());
        for (const QString &b : m_bookmarks)
            m_combo->addItem(FileUtil::icon(QStringLiteral("bookmark")), b, b);
    }
    m_combo->setCurrentIndex(current);
    m_combo->setEditText(m_path);
    m_combo->lineEdit()->setCursorPosition(0);
}

void FilePane::updateInfo()
{
    const FileEntryList sel = selectedEntries();
    int dirs = 0, files = 0, hidden = 0;
    quint64 totalSize = 0;
    for (const FileEntry &e : m_model->entries()) {
        if (e.isParent())
            continue;
        e.isDir ? ++dirs : ++files;
        totalSize += e.size;
        if (e.isHidden())
            ++hidden;
    }
    quint64 selSize = 0;
    int selFiles = 0;
    for (const FileEntry &e : sel) {
        selSize += e.size;
        if (!e.isDir)
            ++selFiles;
    }
    QString left;
    if (sel.isEmpty()) {
        left = QStringLiteral("%1개 항목 (폴더 %2, 파일 %3) · %4").arg(dirs + files).arg(dirs).arg(files).arg(FileUtil::humanSize(totalSize));
    } else if (sel.size() == 1) {
        const FileEntry &e = sel.first();
        left = QStringLiteral("<b>%1</b> · %2 · <span style='font-family:monospace'>%3</span> · %4 · %5")
                   .arg(e.name.toHtmlEscaped(),
                        e.isDir ? QStringLiteral("폴더") : QStringLiteral("%1 (%2 바이트)").arg(FileUtil::humanSize(e.size), QLocale().toString(e.size)),
                        FileUtil::permString(e.mode, e.isDir, e.isLink), e.owner.toHtmlEscaped(), FileUtil::formatTime(e.mtime));
    } else {
        left = QStringLiteral("<b>%1개 선택</b> (파일 %2, 폴더 %3) · %4")
                   .arg(sel.size()).arg(selFiles).arg(sel.size() - selFiles).arg(FileUtil::humanSize(selSize));
    }
    m_infoLeft->setText(left);
    QString right = QStringLiteral("선택 %1 / 전체 %2 · %3 / %4개")
                        .arg(FileUtil::humanSize(selSize), FileUtil::humanSize(totalSize)).arg(sel.size()).arg(dirs + files);
    if (hidden)
        right += m_proxy->showHidden() ? QStringLiteral(" · 숨김 %1개").arg(hidden) : QStringLiteral(" · 숨김 %1개 (숨겨짐)").arg(hidden);
    m_infoRight->setText(right);
}

void FilePane::updateActions()
{
    const FileEntryList sel = selectedEntries();
    const int n = sel.size();
    const bool isRoot = !m_source || m_path.isEmpty() || m_source->isRoot(m_path);
    m_actBack->setEnabled(!m_back.isEmpty());
    m_actForward->setEnabled(!m_forward.isEmpty());
    m_actUp->setEnabled(!isRoot);
    m_actEdit->setEnabled(n == 1 && !sel.first().isDir);
    m_actRename->setEnabled(n == 1);
    m_actTrash->setEnabled(n > 0);
    m_actDelete->setEnabled(n > 0);
    m_actProps->setEnabled(n > 0);
    m_actTransfer->setEnabled(n > 0);
    const bool remote = m_source && m_source->isRemote();
    const QString base = remote ? QStringLiteral("다운로드") : QStringLiteral("업로드");
    m_actTransfer->setText(n ? QStringLiteral("%1 (%2)").arg(base).arg(n) : base);
}

void FilePane::updatePreview()
{
    if (!m_preview->isVisible())
        return;
    const FileEntryList sel = selectedEntries();
    m_previewPath.clear();
    if (sel.size() != 1) {
        m_pvIcon->setPixmap(FileUtil::icon(QStringLiteral("view-preview")).pixmap(48, 48));
        m_pvName->setText(sel.isEmpty() ? QStringLiteral("파일을 선택하면 미리보기가 표시됩니다")
                                        : QStringLiteral("%1개 항목 선택됨").arg(sel.size()));
        quint64 sum = 0;
        for (const FileEntry &e : sel)
            sum += e.size;
        m_pvInfo->setText(sel.isEmpty() ? QString() : FileUtil::humanSize(sum));
        m_pvText->clear();
        m_pvStack->setCurrentWidget(m_pvText);
        return;
    }
    const FileEntry &e = sel.first();
    m_pvIcon->setPixmap(FileUtil::fileIcon(e).pixmap(64, 64));
    m_pvName->setText(e.name);
    m_pvInfo->setText(QStringLiteral("%1<br>크기: %2<br>수정: %3<br>권한: <tt>%4</tt> (%5)<br>소유자: %6")
                          .arg(FileUtil::typeName(e), e.isDir ? QStringLiteral("—") : FileUtil::humanSize(e.size),
                               FileUtil::formatTime(e.mtime), FileUtil::permString(e.mode, e.isDir, e.isLink),
                               FileUtil::octalString(e.mode), e.owner.toHtmlEscaped()));
    m_pvStack->setCurrentWidget(m_pvText);
    m_pvText->clear();
    if (e.isDir)
        return;
    const QString path = fullPath(e.name);
    const QString kind = FileUtil::kind(e);
    const bool image = kind == QLatin1String("image");
    const bool text = FileUtil::looksLikeText(e.name);
    if (!image && !text) {
        m_pvText->setPlainText(QStringLiteral("(미리보기를 지원하지 않는 형식입니다)"));
        return;
    }
    if (static_cast<qint64>(e.size) > kPreviewMax) {
        m_pvText->setPlainText(QStringLiteral("(파일이 커서 미리보기를 생략합니다)"));
        return;
    }
    if (!m_source->isRemote()) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            m_pvText->setPlainText(f.errorString());
            return;
        }
        const QByteArray data = image ? f.readAll() : f.read(64 * 1024);
        QPixmap pm;
        if (image && pm.loadFromData(data)) {
            m_pvImage->setPixmap(pm.scaledToWidth(std::min(pm.width(), std::max(120, m_preview->width() - 24)), Qt::SmoothTransformation));
            m_pvStack->setCurrentWidget(m_pvImage);
        } else {
            m_pvText->setPlainText(QString::fromUtf8(data));
        }
        return;
    }
    m_previewPath = path;
    m_pvText->setPlainText(QStringLiteral("불러오는 중…"));
    m_source->readFile(path, kPreviewMax, FileSource::Preview);
}

void FilePane::updateTreeSelection()
{
    if (!m_tree->isVisible() && !m_tree->isHidden())
        return;
    QModelIndex idx;
    if (m_localTree) {
        if (m_source && m_source->isRoot(m_path))
            return;
        idx = m_localTree->index(m_path);
    } else if (m_remoteTree) {
        if (QStandardItem *it = remoteTreeItem(m_path, true))
            idx = it->index();
    }
    if (!idx.isValid())
        return;
    m_tree->setCurrentIndex(idx);
    m_tree->expand(idx);
    m_tree->scrollTo(idx);
}

QStandardItem *FilePane::remoteTreeItem(const QString &path, bool create)
{
    if (!m_remoteTree)
        return nullptr;
    QStandardItem *root = m_remoteTree->invisibleRootItem();
    QStandardItem *node = nullptr;
    if (root->rowCount() == 0) {
        if (!create)
            return nullptr;
        node = new QStandardItem(FileUtil::icon(QStringLiteral("server")), QStringLiteral("/"));
        node->setData(QStringLiteral("/"), kTreePathRole);
        node->setData(false, kTreeLoadedRole);
        node->setEditable(false);
        node->appendRow(new QStandardItem);
        root->appendRow(node);
    }
    node = root->child(0);
    QString cur = QStringLiteral("/");
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        cur = cur == QLatin1String("/") ? QLatin1Char('/') + part : cur + QLatin1Char('/') + part;
        QStandardItem *found = nullptr;
        for (int r = 0; r < node->rowCount(); ++r) {
            QStandardItem *c = node->child(r);
            if (c->data(kTreePathRole).toString() == cur) {
                found = c;
                break;
            }
        }
        if (!found) {
            if (!create)
                return nullptr;
            // drop the "not loaded" placeholder
            if (node->rowCount() == 1 && node->child(0)->data(kTreePathRole).toString().isEmpty())
                node->removeRow(0);
            found = new QStandardItem(FileUtil::icon(QStringLiteral("folder-color")), part);
            found->setData(cur, kTreePathRole);
            found->setData(false, kTreeLoadedRole);
            found->setEditable(false);
            found->appendRow(new QStandardItem);
            node->appendRow(found);
        }
        node = found;
    }
    return node;
}

void FilePane::updateRemoteTree(const QString &path, const FileEntryList &entries)
{
    QStandardItem *item = remoteTreeItem(path, true);
    if (!item)
        return;
    QStringList dirs;
    for (const FileEntry &e : entries)
        if (e.isDir && (m_proxy->showHidden() || !e.isHidden()))
            dirs << e.name;
    std::sort(dirs.begin(), dirs.end(), [](const QString &a, const QString &b) { return QString::localeAwareCompare(a, b) < 0; });

    // keep already-expanded children, add / remove the rest
    QHash<QString, QStandardItem *> existing;
    for (int r = item->rowCount() - 1; r >= 0; --r) {
        QStandardItem *c = item->child(r);
        const QString name = lastSegment(c->data(kTreePathRole).toString());
        if (c->data(kTreePathRole).toString().isEmpty() || !dirs.contains(name))
            item->removeRow(r);
        else
            existing.insert(name, c);
    }
    for (const QString &d : dirs) {
        if (existing.contains(d))
            continue;
        auto *c = new QStandardItem(FileUtil::icon(QStringLiteral("folder-color")), d);
        c->setData(path == QLatin1String("/") ? QLatin1Char('/') + d : path + QLatin1Char('/') + d, kTreePathRole);
        c->setData(false, kTreeLoadedRole);
        c->setEditable(false);
        c->appendRow(new QStandardItem);
        item->appendRow(c);
    }
    item->sortChildren(0);
    item->setData(true, kTreeLoadedRole);
}

bool FilePane::eventFilter(QObject *obj, QEvent *ev)
{
    if (ev->type() == QEvent::FocusIn)
        Q_EMIT focusedIn(this);
    if (ev->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(ev);
        if (obj == m_findEdit && ke->key() == Qt::Key_Escape) {
            toggleFind();
            return true;
        }
        if ((obj == m_details || obj == m_icons) && (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)
            && ke->modifiers() == Qt::NoModifier) {
            openSelected();
            return true;
        }
    }
    return QWidget::eventFilter(obj, ev);
}
