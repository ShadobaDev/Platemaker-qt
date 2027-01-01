#include "project.hpp"
#include "placename.hpp"
#include "painter.hpp"
#include "objects/document.hpp"
#include "geometry.hpp"
#include "compositionstore.hpp"
#include "svg.hpp"
#include "ui_project.h"
#include "imagetile.hpp"
#include "history.hpp"
#include "canvasprofiledialog.hpp"
#include "dockattention.hpp"
#include "outputformatoptionswidget.hpp"
#include "stagecard.hpp"
#include "workspacefolder.hpp"

#include <platemaker/core/strip_overlay_compositor/strip_overlay_compositor.hpp>
#include <platemaker/infrastructure/file/file_meta_data.hpp>
#include <platemaker/infrastructure/project_editor/project_editor.hpp>
#include <platemaker/infrastructure/workspace_editor/workspace_editor.hpp>

#include <QApplication>   // for the optional DRAGNDROP_DEBUG_ENABLE logging (qApp filter)
#include <QtConcurrent/QtConcurrentMap>
#include <QCheckBox>
#include <QCollator>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>         // for the optional DRAGNDROP_DEBUG_ENABLE logging
#include <QSpinBox>
#include <QScrollBar>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QRegularExpression>
#include <QGridLayout>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QAction>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QSet>
#include <QSettings>
#include <QTabBar>
#include <QToolButton>
#include <QKeySequence>
#include <QUrl>

#include <algorithm>
#include <utility>

// Drag-and-drop diagnostics: flip to 1 to re-enable the [DND] logging — an app-wide event filter that
// logs every drag/drop and which widget it lands on (tile vs input-list viewport vs group box vs dock),
// plus whether Project's own handlers fire. Kept behind this flag so it's a one-line switch next time,
// with zero cost (no logging, no qApp filter) when 0. The D&D behaviour itself is independent of this.
#define DRAGNDROP_DEBUG_ENABLE 0

using namespace Platemaker::Models;

namespace {
/**
 * \brief Sort keys stored in comboBoxSortingOpt item data.
 */
enum SortKey { SortByName = 0, SortByCreated = 1, SortByModified = 2 };

//! Round a chapter's pages: a thin edge of the tab's darker ground, the same on every side.
constexpr int k_pageMarginPx = 2;

/** 
 * \brief Image extensions Platemaker accepts as inputs — the same set the Add-from-directory scan uses,
 * as name filters (for QDir) and as a membership test (for individually dropped files).
 */
const QStringList kImageNameFilters = {"*.jpg","*.jpeg","*.png","*.webp","*.tif","*.tiff"};

bool isSupportedImage(const QFileInfo& fi)
{
    static const QSet<QString> exts = {"jpg","jpeg","png","webp","tif","tiff"};
    return exts.contains(fi.suffix().toLower());
}

/** 
 * \brief True when a drag carries at least one local file/folder — i.e. an external "add" drag, as opposed to
 * the input list's own InternalMove reorder (which carries no file URLs). Shared by the list-viewport
 * event filter and the whole-widget drop handlers.
 * \param mime The drag's MIME data.
 * \return True if the drag carries at least one local file/folder.
 */
bool hasLocalFileUrls(const QMimeData* mime)
{
    return mime && mime->hasUrls() &&
           std::any_of(mime->urls().cbegin(), mime->urls().cend(),
                       [](const QUrl& u){ return u.isLocalFile(); });
}

/** 
 * \brief True for the input list's OWN InternalMove reorder drag, identified by the item-model MIME type it
 * carries (never file URLs). We accept the *drag phase* of everything else (external drops) by ruling
 * out this type — rather than by hasLocalFileUrls() — because a Windows OLE quirk makes an external file
 * drag intermittently report hasUrls()==false mid-drag; gating acceptance on that left the drop target
 * in a "reject" state whenever the last pre-release event flickered false, so the drop silently failed.
 * The actual add still gates on hasLocalFileUrls() at Drop time, which is reliable (data is materialised
 * on release).
 * \param mime The drag's MIME data.
 * \return True if the drag is an internal reorder (no file URLs).
 */
bool isInternalReorder(const QMimeData* mime)
{
    return mime && mime->hasFormat(QStringLiteral("application/x-qabstractitemmodeldatalist"));
}

//! The height of the row between two cards of a column, which the line joining them crosses.
constexpr int k_workflowGap = 24;

//! The Workflow tab's columns: where each line of work starts.
enum WorkflowColumn { StoryboardColumn, PagesColumn, LetteringColumn, ScriptColumn, WorkflowColumns };

/**
 * \brief The Workflow tab's sheet: it draws the lines that take a card's work to the card it goes on in, under
 *        it or in another column.
 */
class WorkflowSheet : public QWidget
{
public:
    using QWidget::QWidget;

    //! A line from @p from's bottom down to @p to: to its top when @p to is under it, else across to its side; straight
    //! across when they stand side by side.
    void join(QWidget* from, QWidget* to)
    {
        m_joins.append(std::pair{QPointer(from), QPointer(to)});
        update();
    }
    void clearJoins()
    {
        m_joins.clear();
        update();
    }

protected:
    bool event(QEvent* event) override
    {
        const bool done = QWidget::event(event);
        if (event->type() == QEvent::LayoutRequest)   // the cards moved: the lines follow
            update();
        return done;
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor ink = palette().color(QPalette::Disabled, QPalette::WindowText);   // muted, palette-derived
        painter.setPen(QPen(ink, k_lineWidth));
        for (const auto& [from, to] : std::as_const(m_joins)) {
            if (!from || !to)
                continue;
            const QRectF  a = from->geometry();
            const QRectF  b = to->geometry();
            const qreal   x = a.center().x();
            QPolygonF     line{QPointF(x, a.bottom())};
            QPointF       tip;
            QPointF       heading;   // a unit step along the line's last stretch
            if (a.top() < b.bottom() && b.top() < a.bottom()) {
                const bool rightward = x < b.left();
                tip     = {rightward ? b.left() : b.right(), b.center().y()};
                heading = {rightward ? 1.0 : -1.0, 0};
                line    = {QPointF(rightward ? a.right() : a.left(), tip.y()), tip};
            } else if (x >= b.left() && x <= b.right()) {
                tip     = {x, b.top()};
                heading = {0, 1};
                line << tip;
            } else {
                const bool rightward = x < b.left();
                tip     = {rightward ? b.left() : b.right(), b.center().y()};
                heading = {rightward ? 1.0 : -1.0, 0};
                line << QPointF(x, tip.y()) << tip;
            }
            painter.setBrush(Qt::NoBrush);
            painter.drawPolyline(line);
            const QPointF back   = tip - heading * k_headLength;
            const QPointF across = QPointF(-heading.y(), heading.x()) * (k_headLength / 2);
            painter.setBrush(ink);
            painter.drawPolygon(QPolygonF{tip, back + across, back - across});
        }
    }

private:
    static constexpr qreal k_lineWidth  = 1.0;
    static constexpr qreal k_headLength = 6.0;   //!< The arrowhead, from its tip back.

    QList<std::pair<QPointer<QWidget>, QPointer<QWidget>>> m_joins;
};

} // namespace

// ---------------------------------------------------------------------------
// The project's two scopes on its history
// ---------------------------------------------------------------------------

/**
 * \brief The project's own state: pages, profile links, outputs, the output directory, the grade — every
 *        part of ProjectEditor::snapshot() **but the overlays and their groups**, which are the Lettering scope's.
 *
 * The library's snapshot carries them, so they are set aside while it is taken (a ProjectItem cannot be copied)
 * and put straight back: the two scopes stay disjoint, and an edit to a bubble does not read as a change of the
 * project.
 */
class Project::ProjectScope : public ScopeOf<QString>
{
public:
    explicit ProjectScope(Project& project) : m_project(project) {}
    [[nodiscard]] QString id() const override { return QLatin1String(History::k_project); }

protected:
    [[nodiscard]] QString state() const override
    {
        ProjectItem& item = m_project.m_workspace.projectItems[m_project.m_projectIndex];
        struct Aside   // back in place however the snapshot ends
        {
            std::vector<StripOverlay>&                    slot;
            std::vector<Platemaker::Models::OverlayGroup>& groupSlot;
            std::vector<StripOverlay>                     kept;
            std::vector<Platemaker::Models::OverlayGroup> keptGroups;
            ~Aside()
            {
                slot.swap(kept);
                groupSlot.swap(keptGroups);
            }
        } aside{item.getStripOverlays(), item.getOverlayGroups(), {}, {}};
        aside.slot.swap(aside.kept);
        aside.groupSlot.swap(aside.keptGroups);
        return QString::fromStdString(Platemaker::Infrastructure::ProjectEditor(item).snapshot());
    }
    void install(const QString&, const QString& to, const QVariant& note) override
    {
        m_project.applyProjectSnapshot(to, static_cast<EditScope>(note.toInt()));
    }

private:
    Project& m_project;
};

/**
 * \brief The project's text & bubbles: the overlays and their compositions, which move together —
 *        the overlay says which file renders, its composition what the file contains.
 */
class Project::LetteringScope : public ScopeOf<OverlayState>
{
public:
    explicit LetteringScope(Project& project) : m_project(project) {}
    [[nodiscard]] QString id() const override { return QLatin1String(History::k_lettering); }

protected:
    [[nodiscard]] OverlayState state() const override { return m_project.overlayState(); }
    void install(const OverlayState&, const OverlayState& to, const QVariant&) override
    {
        m_project.restoreOverlayState(to);
    }

private:
    Project& m_project;
};

Project::Project(int projectIndex,
                 Workspace& workspace,
                 const QString& cacheDir,
                 History* history,
                 History* workspaceHistory,
                 QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::Project)
    , m_projectIndex(projectIndex)
    , m_workspace(workspace)
    , m_cacheDir(cacheDir)
    , m_history(history)
    , m_workspaceHistory(workspaceHistory)
    , m_projectScope(std::make_unique<ProjectScope>(*this))
    , m_letteringScope(std::make_unique<LetteringScope>(*this))
{
    ui->setupUi(this);
    layout()->setContentsMargins(k_pageMarginPx, k_pageMarginPx, k_pageMarginPx, k_pageMarginPx);
    connect(ui->tabWidget, &QTabWidget::currentChanged, this, [this] {
        if (showsOwnPage())
            emit ownPageShown();
    });
    m_history->add(m_projectScope.get());
    m_history->add(m_letteringScope.get());

    //--- Pages tab: the input side ---
    // Input files selection
    connect(ui->pushButtonAddInputsFromDir, &QPushButton::clicked,
            this, &Project::onAddFromDirectory);
    connect(ui->pushButtonAddInputs, &QPushButton::clicked,
            this, &Project::onAddFiles);
    connect(ui->pushButtonInputClear, &QPushButton::clicked,
            this, &Project::onClearInputs);
    connect(ui->listInputImageTile->model(), &QAbstractItemModel::rowsMoved,
            this, &Project::onRowsMoved);

    // The first tile's ▲ and the last tile's ▼ are greyed, whatever changed the list. Queued: a row is inserted
    // before its tile is set on it.
    {
        QListWidget* list   = ui->listInputImageTile;
        const auto   ends   = [list] {
            for (int i = 0; i < list->count(); ++i)
                if (auto* tile = qobject_cast<ImageTile*>(list->itemWidget(list->item(i))))
                    tile->setMoveEnabled(i > 0, i < list->count() - 1);
        };
        QAbstractItemModel* model = list->model();
        connect(model, &QAbstractItemModel::rowsInserted, this, ends, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::rowsRemoved, this, ends, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::rowsMoved, this, ends, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::modelReset, this, ends, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::layoutChanged, this, ends, Qt::QueuedConnection);
    }

    // A list is never narrower than a tile, so a tile never scrolls sideways; the window's minimum takes it in.
    const int tileWidth = ImageTile().minimumSizeHint().width();
    for (QListWidget* list : {ui->listInputImageTile, ui->listOutputImageTile})
        list->setMinimumWidth(tileWidth + list->verticalScrollBar()->sizeHint().width() + 2 * list->frameWidth());

    // Multi-select (Ctrl/Shift) for multi-drag + multi-delete; right-click menu.
    ui->listInputImageTile->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ui->listInputImageTile->setContextMenuPolicy(Qt::CustomContextMenu);
    goesSomewhere(ui->pushButtonAssignCanvasProfiles);
    goesSomewhere(ui->pushButtonViewStrip);
    connect(ui->listInputImageTile, &QWidget::customContextMenuRequested,
            this, &Project::onInputContextMenu);

    // Accept images / folders dropped from the file manager. Two layers cover the whole panel:
    //  - the input list is in InternalMove mode for reordering, so an event filter on its viewport
    //    handles external file drags there (URLs) while letting internal reorder drags (no URLs) fall
    //    through untouched — see eventFilter();
    //  - the Project widget itself accepts drops so an image dropped ANYWHERE else on the panel (empty
    //    space, labels, buttons, other tabs) still adds it — see dragEnterEvent()/dropEvent().
    // A given drop reaches exactly one of the two (the list viewport if over the list, otherwise the
    // widget), so there is no double-add.
    ui->listInputImageTile->viewport()->installEventFilter(this);
    setAcceptDrops(true);

#if DRAGNDROP_DEBUG_ENABLE
    // Watch drag/drop on EVERY widget so we can see exactly which one a drag lands on and whether our
    // filter/handlers fire. See DRAGNDROP_DEBUG_ENABLE at the top of this file.
    qApp->installEventFilter(this);
#endif

    // Sort options (user-triggered helper; manual drag-reorder still wins).
    ui->comboBoxSortingOpt->addItem(tr("Name"),          SortByName);
    ui->comboBoxSortingOpt->addItem(tr("Date created"),  SortByCreated);
    ui->comboBoxSortingOpt->addItem(tr("Date modified"), SortByModified);
    connect(ui->pushSortyByApply, &QPushButton::clicked,
            this, &Project::onApplySort);

    // Auto-sort rules are not implemented yet. Grey the whole group out (setEnabled(false) disables
    // every child) and flag the fields "Coming soon" so the UI doesn't offer inputs that do nothing.
    // The group is also hidden for now; drop the setVisible(false) line to show the greyed-out preview.
    // Remove this stopgap when the auto-sort feature lands.
    ui->groupBoxAutosort->setVisible(false);
    ui->groupBoxAutosort->setEnabled(false);
    ui->groupBoxAutosort->setTitle(tr("Auto-sort rules (coming soon):"));
    const QString comingSoon = tr("Coming soon");
    ui->lineEditInputNameRegex->setPlaceholderText(comingSoon);
    ui->lineEditPrependedRegex->setPlaceholderText(comingSoon);
    ui->lineEditAppendedRegex->setPlaceholderText(comingSoon);

    // Output profile selection
    connect(ui->pushButtonAssignCanvasProfiles, &QPushButton::clicked,
            this, &Project::onAssignCanvasProfiles);
    connect(ui->listWidgetCanvasProfiles, &QListWidget::itemDoubleClicked,
            this, &Project::onCanvasProfileDoubleClicked);
    connect(ui->comboBoxOutputProfile, &QComboBox::currentIndexChanged,
            this, &Project::onOutputProfileChanged);

    // --- Pages tab: the output side ---
    // Output directory selection
    connect(ui->pushButtonODSelect, &QPushButton::clicked,
            this, &Project::onSelectOutputDir);
    connect(ui->pushButtonODClear, &QPushButton::clicked,
            this, &Project::onClearOutputDir);
    connect(ui->pushButtonODOpen, &QPushButton::clicked,
            this, &Project::onOpenOutputDir);

    // Image format + options: shared widget editing the project's SELECTED output
    // profile (also editable via Manage Output Profiles). Embedded into the existing
    // "Image options" group container.
    m_formatOptions = new OutputFormatOptionsWidget(this);
    ui->verticalLayout_6->addWidget(m_formatOptions);
    connect(m_formatOptions, &OutputFormatOptionsWidget::edited,
            this, &Project::onFormatOptionsEdited);

    // Render / Stop button
    connect(ui->pushButtonRefresh, &QPushButton::clicked,
            this, &Project::onRefreshFiles);
    connect(ui->pushButtonRender, &QPushButton::clicked, this, [this]{
        emit renderToggleRequested(m_projectIndex);
    });
    connect(ui->pushButtonViewStrip, &QPushButton::clicked, this, [this]{
        emit viewStripRequested(m_projectIndex, QString());
    });

    // --- Workflow tab: a read-only pipeline map that doubles as a launchpad. It reads top-to-bottom like
    // the strip itself, in four columns: the storyboard, the pages, the text & bubbles, the script. The .ui gives only the
    // empty tab + its layout; the header hint and the scrollable sheet are built here, and the sheet is
    // (re)filled by refreshWorkflowMap().
    {
        auto* hint = new QLabel(
            tr("The pipeline your pages run through. Click a step to configure it"),
            this);
        hint->setWordWrap(true);
        hint->setEnabled(false); // muted, palette-derived (no hardcoded colour)
        ui->workflowTabLayout->addWidget(hint);

        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);   // the columns may not fit
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

        // The bars are added centred (Qt::AlignHCenter), as wide as their column lets them up to their
        // own width, so they read as neat columns and don't stretch absurdly wide on a wide panel.
        auto* contents = new WorkflowSheet(scroll);
        m_workflowGrid = new QGridLayout(contents);
        m_workflowGrid->setContentsMargins(8, 8, 8, 8);
        m_workflowGrid->setVerticalSpacing(2);
        m_workflowGrid->setHorizontalSpacing(k_workflowGap);   // a line may cross it, too
        for (int column = 0; column < WorkflowColumns; ++column)
            m_workflowGrid->setColumnStretch(column, 1);
        scroll->setWidget(contents);

        ui->workflowTabLayout->addWidget(scroll, 1); // fills the tab
    }

    // Validate against disk on open so tiles reflect deletions / external edits made while the app was
    // closed (the "changed externally" case), without holding the window: the tiles show what was last
    // known until the check is in. What a profile edit put out of sync is not a disk fact; populate()
    // lays it over the tiles (refreshTileStatuses()).
    connect(&m_diskCheck, &QFutureWatcher<Platemaker::Infrastructure::DiskCheck>::finished,
            this, &Project::onFilesCheckedOnDisk);
    populate();
    checkFilesOnDisk();
}

void Project::checkFilesOnDisk(bool outputsOnly)
{
    auto& item = m_workspace.projectItems[m_projectIndex];
    auto requests = Platemaker::Infrastructure::ProjectEditor{item}.diskCheckRequests();
    if (outputsOnly)   // the inputs come first
        requests.erase(requests.begin(),
                       requests.begin() + static_cast<std::ptrdiff_t>(item.getInputImages().size()));

    m_diskCheck.cancel();   // a newer check supersedes it: the same files, looked at later
    m_diskCheckProjectUid = item.uid;
    m_diskCheck.setFuture(QtConcurrent::mapped(std::move(requests),
                                               &Platemaker::Infrastructure::ProjectEditor::checkOnDisk));
}

void Project::onFilesCheckedOnDisk()
{
    if (m_diskCheck.isCanceled())
        return;
    // The workspace may have been closed, or this project removed, while the files were looked at.
    if (m_projectIndex < 0 || m_projectIndex >= static_cast<int>(m_workspace.projectItems.size())
        || m_workspace.projectItems[m_projectIndex].uid != m_diskCheckProjectUid)
        return;

    const QList<Platemaker::Infrastructure::DiskCheck> results = m_diskCheck.future().results();
    Platemaker::Infrastructure::ProjectEditor{m_workspace.projectItems[m_projectIndex]}.applyDiskChecks(
        {results.begin(), results.end()});
    refreshTileStatuses();
}

Project::~Project()
{
    m_diskCheck.cancel();   // files not looked at yet are not looked at for nothing
    // The history outlives this widget (it is the project's, for the session): its steps skip these scopes
    // until the dock is opened again and a new widget puts its own back.
    if (m_history) {
        m_history->remove(m_projectScope.get());
        m_history->remove(m_letteringScope.get());
    }
    delete ui;
}

QUndoStack* Project::undoStack() const
{
    return m_history ? m_history->stack() : nullptr;
}

// ---------------------------------------------------------------------------
// Undo / redo
// ---------------------------------------------------------------------------

void Project::applyProjectSnapshot(const QString& snapshot, EditScope scope)
{
    // Restore the project (inputs, links, output-profile selection, output dir) from a ProjectEditor
    // snapshot. The project's name is workspace-owned and deliberately preserved by
    // ProjectEditor::restore. Outputs are left as they are — their staleness is derived when
    // it is asked for (ProjectItem::detectStaleness()), exactly as for a live reorder.
    auto& item = m_workspace.projectItems[m_projectIndex];

    // **The overlays and their groups are not this scope's.** The snapshot was taken without them (ProjectScope),
    // and the library's restore would install those empty lists: they are kept round it, as the Lettering scope
    // has them.
    auto overlays = item.getStripOverlays();
    auto groups   = item.getOverlayGroups();
    Platemaker::Infrastructure::ProjectEditor(item).restore(snapshot.toStdString());
    item.getStripOverlays() = std::move(overlays);
    item.getOverlayGroups() = std::move(groups);

    populate();
    emit projectModified();
    emit historyStepApplied(scope, {});
}

void Project::showStep(EditScope scope)
{
    QWidget* part = nullptr;
    switch (scope) {
    case EditScope::InputFiles:      part = ui->groupBoxInputFiles;      break;
    case EditScope::CanvasProfiles:  part = ui->groupBoxCanvasProfiles;  break;
    case EditScope::OutputProfile:   part = ui->groupBoxOutputProfile;   break;
    case EditScope::OutputDirectory: part = ui->groupBoxOutputDirectory; break;
    case EditScope::StripEditor:     return;
    }
    // The tab first: the part is laid out, and outlined, only once its tab is in front.
    ui->tabWidget->setCurrentWidget(ui->tabInput);
    showPartAttention(part);
}

void Project::addView(QWidget* view, const QString& title)
{
    ui->tabWidget->addTab(view, title);
    emit pagesChanged();
}

void Project::showView(QWidget* view)
{
    const int at = ui->tabWidget->indexOf(view);
    ui->tabWidget->setTabVisible(at, true);
    ui->tabWidget->setCurrentIndex(at);
    emit pagesChanged();
}

void Project::hideView(QWidget* view)
{
    if (ui->tabWidget->currentWidget() == view)
        ui->tabWidget->setCurrentWidget(ui->tabInput);
    ui->tabWidget->setTabVisible(ui->tabWidget->indexOf(view), false);
    emit pagesChanged();
}

QTabWidget* Project::pages() const
{
    return ui->tabWidget;
}

QList<QWidget*> Project::ownPages() const
{
    QList<QWidget*> own{ui->tabInput, ui->tabWorkflow};
    if (m_storyboardPage)
        own.prepend(m_storyboardPage);
    return own;
}

void Project::setPageTabsShown(bool shown)
{
    ui->tabWidget->tabBar()->setVisible(shown);
}

bool Project::isViewShown(const QWidget* view) const
{
    const int at = ui->tabWidget->indexOf(const_cast<QWidget*>(view));
    return at >= 0 && ui->tabWidget->isTabVisible(at);
}

bool Project::showsOwnPage() const
{
    const QWidget* front = ui->tabWidget->currentWidget();
    return front && ownPages().contains(front);
}

void Project::setStoryboardPage(QWidget* page)
{
    page->setObjectName(QLatin1StringView(k_storyboardPage));
    QWidget* const front = ui->tabWidget->currentWidget();
    m_storyboardPage           = page;
    ui->tabWidget->insertTab(0, page, tr("Storyboard"));
    ui->tabWidget->setCurrentWidget(front);
    refreshWorkflowMap();
    emit pagesChanged();
}

QWidget* Project::frontPage() const
{
    return ui->tabWidget->currentWidget();
}

void Project::showOwnPage(const QString& name)
{
    for (QWidget* own : ownPages())
        if (own->objectName() == name)
            ui->tabWidget->setCurrentWidget(own);
}

namespace {

//! The uids an overlay-scope step moves between @p from and @p to — added, or changed in placement or in
//! what they say. Only uids that exist in @p to, because a uid the step removes is nothing to point at.
//! The compositions are compared as well as the overlays: an edit to a bubble's text rewrites its asset,
//! and reading that as "changed" through the placement alone would depend on the hash having settled.
[[nodiscard]] QStringList movedUids(const OverlayState& from, const OverlayState& to)
{
    QStringList uids;
    for (const auto& after : to.overlays) {
        const QString uid = QString::fromStdString(after.uid);
        const auto it = std::find_if(from.overlays.begin(), from.overlays.end(),
                                     [&](const auto& b) { return b.uid == after.uid; });
        if (it == from.overlays.end() || *it != after
            || from.compositions.value(uid) != to.compositions.value(uid))
            uids << uid;
    }
    return uids;
}

} // namespace

OverlayState Project::overlayState() const
{
    const auto& item = m_workspace.projectItems[m_projectIndex];
    return {item.getStripOverlays(), m_compositions, item.getOverlayGroups()};
}

void Project::restoreOverlayState(const OverlayState& recorded)
{
    // A step recorded before a Save As names the folder the workspace has since left. Bring what it
    // needs into this one first, so undo never points the workspace back there — nor, through
    // rewriteOverlayAssets() below, writes into it. Nothing to do, and nothing done, for a step
    // recorded here.
    OverlayState state = recorded;
    if (mayWrite()) {
        const QString dir = CompositionStore::ensureOverlaysDir(m_workspacePath);
        if (!dir.isEmpty())
            (void)collectOverlayFiles(state.overlays, state.compositions, dir);
    }

    // Asked while the old state is still here, because it is the difference between the two that says
    // what the artist just watched change.
    const QStringList touched = movedUids(overlayState(), state);
    // A bubble's file is made from its composition: one the step only moved keeps the file it has.
    QStringList rewritten;
    for (const QString& uid : std::as_const(touched))
        if (m_compositions.value(uid) != state.compositions.value(uid))
            rewritten << uid;

    // A group's fold is how the stack is viewed, not history: each keeps the one it has now.
    for (auto& g : state.groups)
        for (const auto& now : m_workspace.projectItems[m_projectIndex].getOverlayGroups())
            if (now.uid == g.uid)
                g.collapsed = now.collapsed;
    m_workspace.projectItems[m_projectIndex].getStripOverlays() = state.overlays;
    m_workspace.projectItems[m_projectIndex].getOverlayGroups() = state.groups;
    m_compositions = state.compositions;

    // Ahead of the views, not after them: this arms the editor to select what the step touched, and the
    // feed two lines down is what consumes the arming.
    emit historyStepApplied(EditScope::StripEditor, touched);

    // The compositions are back; the files on disk still hold what the step being undone wrote. They are made
    // from the state, which is already right whatever the disk says.
    rewriteOverlayAssets(rewritten);
    emit compositionsChanged(m_compositions);

    refreshLetteringViews();
    emit projectModified();
}

void Project::commitOverlayEdit(const QString& text, const std::function<void()>& mutate)
{
    m_history->edit(text, {{History::k_lettering}}, mutate);
}

void Project::commitEdit(const QString& text, const std::function<void()>& mutate, EditScope scope)
{
    // The operation does its own populate()/projectModified(); a no-op one (re-sorting sorted inputs)
    // records nothing.
    m_history->edit(text, {{History::k_project, int(scope)}}, mutate);
    // Any edit may put pages out of sync (a profile unlinked, a page moved) or back in, and the tiles show
    // it at once, as an undo of it does through populate(). In memory: no file is read.
    refreshTileStatuses();
}

void Project::commitWorkspaceEdit(const QString& text, const std::function<void()>& mutate)
{
    // A workspace-level edit triggered from this dock (canvas-profile content edit, output-format
    // edit): on the workspace's timeline, as profiles are shared; MainWindow refreshes every open dock.
    if (m_workspaceHistory && m_workspaceHistory->edit(text, {{History::k_workspace}}, mutate))
        emit workspaceEdited();
}

void Project::populate()
{
    // Populate the UI with the current state of the project, including input files, canvas profiles, output profile selection, format controls, output directory display, and output tiles.
    ui->listInputImageTile->clear();

    auto& inputs = m_workspace.projectItems[m_projectIndex].getInputImages();

    // Sort the input files by their order field to ensure they are displayed in the correct order in the UI.
    std::vector<const InputFile*> sorted;
    sorted.reserve(inputs.size());
    for (const auto& f : inputs)
        sorted.push_back(&f);
    std::sort(sorted.begin(), sorted.end(),
              [](const InputFile* a, const InputFile* b){ return a->order < b->order; });

    // Add each input file to the UI as an ImageTile widget, which displays the file's information and status.
    for (const InputFile* f : sorted)
        addImageTile(*f);

    // Refresh the canvas profiles list, output profile combo box, format controls, output directory display, and output tiles to reflect the current state of the project.
    refreshCanvasProfilesList();
    refreshOutputProfileCombo();
    refreshFormatControls();
    refreshOutputDirectoryDisplay();
    refreshOutputTiles();
    refreshTileStatuses();
    refreshWorkflowMap();
}

void Project::applyColourCorrection(const ColourCorrection& cc, const QString& undoText)
{
    // Undone on the strip, wherever it was made: the grade is seen there and its controls live there,
    // so taking the artist to the workflow card would show them nothing of what changed.
    commitEdit(undoText, [this, &cc] {
        m_workspace.projectItems[m_projectIndex].colourCorrection = cc;
        emit projectModified();
        populate(); // refresh the workflow map (CC on/off, exclusions) and the rest of the views
    }, EditScope::StripEditor);
}


void Project::storeContents()
{
    // The workspace keeps what the editor shows: each overlay's content is its composition's, written whenever the
    // compositions are (an overlay without a composition, a flat asset, keeps what it has, which is none).
    for (auto& o : m_workspace.projectItems[m_projectIndex].getStripOverlays())
        if (const auto it = m_compositions.constFind(QString::fromStdString(o.uid)); it != m_compositions.constEnd())
            o.content = Svg::contentOf(it.value()).toStdString();
}

void Project::refreshLetteringViews()
{
    // The lettering shows in this dock in two places only: the workflow map's Text & bubbles card, and the
    // outputs' staleness (the overlays are a processing step). populate() would rebuild every page's tile
    // as well, which no lettering edit changes, at a cost an edit is felt by.
    refreshWorkflowMap();
    refreshTileStatuses();
}

void Project::refreshWorkflowMap()
{
    if (!m_workflowGrid) // built in the ctor; guard in case populate() runs earlier
        return;

    // Clear the previous cards. deleteLater (not delete): activating an optional step repopulates
    // the map from inside a card's own clicked() handler, so the emitting card may be one of these — and
    // deleting the sender synchronously mid-signal would crash.
    auto* sheet = static_cast<WorkflowSheet*>(m_workflowGrid->parentWidget());
    sheet->clearJoins();
    while (QLayoutItem* item = m_workflowGrid->takeAt(0)) {
        if (QWidget* w = item->widget())
            w->deleteLater();
        delete item;
    }

    const auto& project = m_workspace.projectItems[m_projectIndex];
    const int  nInputs   = static_cast<int>(project.getInputImages().size());
    const int  nOutputs  = static_cast<int>(project.getOutputImages().size());
    // Active because there *is* a grade — the same rule the card next door uses for bubbles, and the
    // same rule the render uses. Nothing can say "on" while the values say otherwise.
    const bool ccOn      = !Platemaker::Models::isNeutral(project.colourCorrection);
    const int  nExcluded = static_cast<int>(project.colourCorrection.excludedInputUids.size());
    const int  nOverlays = static_cast<int>(project.getStripOverlays().size());

    // Stage actions. Fixed stages jump to the tab where they're configured. The optional stages carry
    // their own buttons: "+" activates in place (no navigation), Edit / double-click open the editor,
    // "−" deactivates.
    const auto goPages    = [this]{ ui->tabWidget->setCurrentWidget(ui->tabInput); };
    // Each optional card opens the editor on the tool that makes what the card is about.
    const auto openEditor = [this](const QString& toolId) {
        return [this, toolId] { emit viewStripRequested(m_projectIndex, toolId); };
    };
    // Every adjustment off, the page exclusions kept: those are each page's own decision, and they apply
    // again the moment the strip is graded again.
    const auto resetCC = [this] {
        ColourCorrection neutral;
        neutral.excludedInputUids =
            m_workspace.projectItems[m_projectIndex].colourCorrection.excludedInputUids;
        applyColourCorrection(neutral, tr("Remove colour correction"));
    };
    const auto clearOverlays = [this] {
        auto& item = m_workspace.projectItems[m_projectIndex];
        if (item.getStripOverlays().empty()) return;
        commitOverlayEdit(tr("Clear text & bubbles"), [this, &item]{
            while (!item.getStripOverlays().empty()) {
                const std::string uid = item.getStripOverlays().front().uid; // copy: removeOverlay erases it
                item.removeOverlay(uid);
            }
            emit projectModified();
            refreshLetteringViews();
        });
    };

    // Each card at its row and column, centred; between two cards of a column, a row that only the line
    // joining them crosses.
    auto place = [this](QWidget* w, int row, int column) {
        m_workflowGrid->addWidget(w, row, column, Qt::AlignHCenter);
    };
    auto gap = [this](int row) { m_workflowGrid->setRowMinimumHeight(row, k_workflowGap); };
    auto addFixed = [this, place](const QString& title, const QString& subtitle, const std::function<void()>& jump,
                                  int row, int column, const QString& name) {
        auto* c = new StageCard;
        c->setObjectName(name);
        c->setKind(StageCard::Kind::Fixed);
        c->setTitle(title);
        c->setSubtitle(subtitle);
        c->setActions(false, false, false);
        connect(c, &StageCard::clicked, this, jump);
        place(c, row, column);
        return c;
    };

    // The storyboard (optional), before the pages it is drawn to: the script's panels laid out on a strip.
    StageCard* storyboard = nullptr;
    if (m_storyboardPage) {
        storyboard = new StageCard;
        storyboard->setObjectName(QStringLiteral("card-storyboard"));
        storyboard->setKind(StageCard::Kind::Optional);
        storyboard->setTitle(tr("Storyboard"));
        storyboard->setActive(m_scriptPanels > 0);
        storyboard->setSubtitle(m_scriptPanels > 0 ? tr("%n panel(s)", nullptr, m_scriptPanels) : tr("optional"));
        storyboard->setActions(/*add*/false, /*edit*/true, /*remove*/false);
        const auto openStoryboard = [this] { ui->tabWidget->setCurrentWidget(m_storyboardPage); };
        connect(storyboard, &StageCard::editRequested, this, openStoryboard);
        connect(storyboard, &StageCard::clicked,       this, openStoryboard);
        place(storyboard, 0, StoryboardColumn);
    }

    // The pages, down their column.
    int row = 0;
    StageCard* const inputs = addFixed(tr("Inputs"), tr("%1 pages").arg(nInputs), goPages, row++, PagesColumn, QStringLiteral("card-inputs"));
    gap(row++);
    const int cropRow = row;
    StageCard* const crop = addFixed(tr("Margin crop"), tr("trim scan edges"), goPages, row++, PagesColumn, QStringLiteral("card-crop"));
    gap(row++);

    // Colour correction (optional), with exactly the grammar of Text & bubbles: greyed while there
    // is nothing in it, no in-place "+" because a grade is made in the editor, Edit / click to go there,
    // and "−" to take it back out. What "−" removes is the grade itself — there is no switch that could
    // leave a grade parked where the render will not run it.
    auto* const grade = new StageCard;
    grade->setObjectName(QStringLiteral("card-grade"));
    {
        StageCard* const c = grade;
        c->setKind(StageCard::Kind::Optional);
        c->setTitle(tr("Colour correction"));
        c->setActive(ccOn);
        c->setSubtitle(ccOn ? (nExcluded > 0 ? tr("on, %1 excluded").arg(nExcluded) : tr("on"))
                            : tr("optional"));
        c->setActions(/*add*/false, /*edit*/true, /*remove*/ccOn);
        connect(c, &StageCard::editRequested,   this, openEditor(QStringLiteral("grade")));
        connect(c, &StageCard::clicked,         this, openEditor(QStringLiteral("grade")));
        connect(c, &StageCard::removeRequested, this, resetCC);
        place(c, row++, PagesColumn);
    }
    gap(row++);

    StageCard* const resize = addFixed(tr("Resize"), tr("fit canvas width"), goPages, row++, PagesColumn, QStringLiteral("card-resize"));
    gap(row++);
    StageCard* const slice = addFixed(tr("Slice"), tr("cut to slices"), goPages, row++, PagesColumn, QStringLiteral("card-slice"));

    // Text & bubbles (optional), what the strip editor makes. A bubble only exists once authored in the
    // editor, so there is no in-place "+" — Edit / click / double-click open the editor; "−" clears the
    // overlays once there are any.
    const bool tbOn = nOverlays > 0;
    auto* lettering = new StageCard;
    lettering->setObjectName(QStringLiteral("card-lettering"));
    lettering->setKind(StageCard::Kind::Optional);
    lettering->setTitle(tr("Text & bubbles"));
    lettering->setActive(tbOn);
    lettering->setSubtitle(tbOn ? tr("%1 objects").arg(nOverlays) : tr("optional"));
    lettering->setActions(/*add*/false, /*edit*/true, /*remove*/tbOn);
    connect(lettering, &StageCard::editRequested,   this, openEditor(QStringLiteral("bubble")));
    connect(lettering, &StageCard::clicked,         this, openEditor(QStringLiteral("bubble")));
    connect(lettering, &StageCard::removeRequested, this, clearOverlays);
    place(lettering, 0, LetteringColumn);

    // The script (optional), in its own editor, which offers to make one while there is none.
    const bool scriptOn = m_scriptPages >= 0;
    auto* script = new StageCard;
    script->setObjectName(QStringLiteral("card-script"));
    script->setKind(StageCard::Kind::Optional);
    script->setTitle(tr("Script"));
    script->setActive(scriptOn);
    script->setSubtitle(scriptOn ? tr("%1 pages").arg(m_scriptPages) : tr("optional"));
    script->setActions(/*add*/false, /*edit*/true, /*remove*/false);
    const auto openScript = [this] { emit scriptRequested(m_projectIndex); };
    connect(script, &StageCard::editRequested, this, openScript);
    connect(script, &StageCard::clicked,       this, openScript);
    place(script, 0, ScriptColumn);

    // Sync strip (optional): the strip editor comparing the bubbles with the script. Nothing to compare
    // until there is a script.
    auto* sync = new StageCard;
    sync->setObjectName(QStringLiteral("card-sync"));
    sync->setKind(StageCard::Kind::Optional);
    sync->setTitle(tr("Sync strip"));
    sync->setActive(scriptOn);
    sync->setSubtitle(scriptOn ? tr("with the script") : tr("optional"));
    sync->setActions(/*add*/false, /*edit*/scriptOn, /*remove*/false);
    if (scriptOn) {
        const auto openSync = [this] { emit syncRequested(m_projectIndex); };
        connect(sync, &StageCard::editRequested, this, openSync);
        connect(sync, &StageCard::clicked,       this, openSync);
    }
    place(sync, cropRow, LetteringColumn);

    // Overlay: where both lines meet, the bubbles drawn onto the slices.
    StageCard* const overlay =
        addFixed(tr("Overlay"), tr("bubbles onto slices"), openEditor(QStringLiteral("bubble")), row++, LetteringColumn, QStringLiteral("card-overlay"));
    gap(row++);
    StageCard* const output = addFixed(tr("Output"), tr("%1 slices").arg(nOutputs), goPages, row++, LetteringColumn, QStringLiteral("card-output"));
    m_workflowGrid->setRowStretch(row, 1);   // the map at the top of a tall panel

    if (storyboard)
        sheet->join(storyboard, inputs);
    sheet->join(inputs, crop);
    sheet->join(crop, grade);
    sheet->join(grade, resize);
    sheet->join(resize, slice);
    sheet->join(overlay, output);
    sheet->join(lettering, sync);
    sheet->join(script, sync);
    sheet->join(slice, overlay);
    sheet->join(sync, overlay);
}

void Project::setScriptFacts(int pages, int panels)
{
    if (pages == m_scriptPages && panels == m_scriptPanels)
        return;
    m_scriptPages  = pages;
    m_scriptPanels = panels;
    refreshWorkflowMap();
}

void Project::refreshProfileViews()
{
    // Rebuild only the views derived from the workspace's profile palettes, after a workspace-level
    // profile edit (Manage/New/Edit, done in MainWindow). Deliberately a subset of populate(): it
    // rebuilds no tile (no thumbnail churn) and never runs sanitize() (so it can't disturb the live
    // render statuses or re-scan inputs), which is exactly what a palette change needs.
    refreshCanvasProfilesList();
    refreshOutputProfileCombo();
    refreshFormatControls();
    // A profile edit is exactly what puts files out of sync without touching them, so the tiles follow
    // it here, in place.
    refreshTileStatuses();
}

// ---------------------------------------------------------------------------
// Drag & drop of files / folders onto the input list
// ---------------------------------------------------------------------------

bool Project::eventFilter(QObject* watched, QEvent* event)
{
#if DRAGNDROP_DEBUG_ENABLE
    // With the app-wide filter installed, this runs for every widget. Log where a drag/drop actually
    // lands (skip DragMove — it fires continuously).
    if (const auto t = event->type(); t == QEvent::DragEnter || t == QEvent::Drop) {
        const auto* de = static_cast<const QDropEvent*>(event); // DragEnter/Drop are QDropEvent-derived
        qDebug().nospace() << "[DND] " << (t == QEvent::DragEnter ? "DragEnter" : "Drop")
            << " -> " << watched->metaObject()->className()
            << " '" << watched->objectName() << "'"
            << " hasUrls=" << hasLocalFileUrls(de->mimeData())
            << (watched == ui->listInputImageTile->viewport() ? "  [input-list viewport]" : "");
    }
#endif

    // Only the input list's viewport is filtered for the ACTION (installed in the constructor).
    // Everything else, and any event type we don't care about, defers to the base implementation.
    if (watched == ui->listInputImageTile->viewport()) {
        switch (event->type()) {
        case QEvent::DragEnter:
        case QEvent::DragMove: {
            // The list's own reorder (item-model MIME) falls through to InternalMove; every other drag is
            // an external drop we accept (Copy) — NOT gated on hasUrls(), which flickers false mid-drag
            // on Windows and would otherwise let the drop be rejected. See isInternalReorder().
            auto* de = static_cast<QDragMoveEvent*>(event);
            if (isInternalReorder(de->mimeData()))
                return false;
            de->setDropAction(Qt::CopyAction);
            de->accept();
            return true;
        }
        case QEvent::Drop: {
            auto* de = static_cast<QDropEvent*>(event);
            if (isInternalReorder(de->mimeData()))
                return false;                       // reorder drop — let the list handle it
            // Read the URLs ONCE: on Windows, mimeData()->urls() re-queries the OLE data object per
            // call and can return different results, so a separate hasUrls() check could disagree with
            // this read. Decide and add from the same snapshot.
            const QList<QUrl> urls = de->mimeData()->urls();
            if (std::any_of(urls.cbegin(), urls.cend(),
                            [](const QUrl& u){ return u.isLocalFile(); })) {
                de->setDropAction(Qt::CopyAction);
                de->accept();
                addDroppedUrls(urls);
                return true;
            }
            return false; // external drag with nothing droppable
        }
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// --- Whole-widget drop target (everything on the panel except the input list, which eventFilter
//     already covers). Accept only external file/folder drags; anything else propagates normally. ---

void Project::dragEnterEvent(QDragEnterEvent* event)
{
#if DRAGNDROP_DEBUG_ENABLE
    qDebug() << "[DND] Project::dragEnterEvent  hasUrls=" << hasLocalFileUrls(event->mimeData())
             << " internalReorder=" << isInternalReorder(event->mimeData());
#endif
    // A hosted view (the strip, the script) is not the input list: a drag it does not take itself bubbles up to
    // here, and must not become new pages.
    if (!showsOwnPage()) {
        event->ignore();
        return;
    }
    // Accept any external drag (Copy) — NOT gated on hasUrls(), which flickers false mid-drag on Windows
    // and would let the drop be rejected. Only the list's own reorder is left to the default handler; the
    // add itself gates on hasLocalFileUrls() at Drop. Force Copy so we never signal the source to delete.
    if (!isInternalReorder(event->mimeData())) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        QWidget::dragEnterEvent(event);
    }
}

void Project::dragMoveEvent(QDragMoveEvent* event)
{
    // Same as dragEnterEvent: keep accepting the whole drag so a mid-drag hasUrls() flicker can't drop us
    // out of the "accepting" state before release. The add gates on hasLocalFileUrls() at Drop.
    if (!isInternalReorder(event->mimeData())) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        QWidget::dragMoveEvent(event);
    }
}

void Project::dropEvent(QDropEvent* event)
{
    // Read the URLs ONCE (Windows OLE re-queries mimeData()->urls() per call and can return different
    // results — see the list-viewport Drop case in eventFilter). Decide and add from the same snapshot.
    const QList<QUrl> urls = event->mimeData()->urls();
    const bool hasFiles = std::any_of(urls.cbegin(), urls.cend(),
                                      [](const QUrl& u){ return u.isLocalFile(); });
#if DRAGNDROP_DEBUG_ENABLE
    qDebug() << "[DND] Project::dropEvent  hasFiles=" << hasFiles << " urlCount=" << urls.size();
#endif
    if (hasFiles) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
        addDroppedUrls(urls);
    } else {
        QWidget::dropEvent(event);
    }
}

void Project::addDroppedUrls(const QList<QUrl>& urls)
{
    // Turn the dropped URLs into a flat list of image file paths: a dropped folder is scanned the same
    // way Add-from-directory scans (non-recursive, by name, image extensions only); a dropped file is
    // taken only if it is a supported image, so stray non-images are silently ignored.
#if DRAGNDROP_DEBUG_ENABLE
    qDebug() << "[DND] addDroppedUrls: got" << urls.size() << "url(s)";
#endif
    QStringList paths;
    QString lastDir;
    for (const QUrl& url : urls) {
#if DRAGNDROP_DEBUG_ENABLE
        const QFileInfo dbgFi(url.toLocalFile());
        qDebug().nospace() << "[DND]   url=" << url.toString()
            << " local=" << url.isLocalFile() << " path='" << url.toLocalFile() << "'"
            << " exists=" << dbgFi.exists() << " file=" << dbgFi.isFile()
            << " dir=" << dbgFi.isDir() << " img=" << isSupportedImage(dbgFi);
#endif
        if (!url.isLocalFile()) continue;
        const QFileInfo fi(url.toLocalFile());
        if (fi.isDir()) {
            const auto entries = QDir(fi.absoluteFilePath())
                                     .entryInfoList(kImageNameFilters, QDir::Files, QDir::Name);
            for (const auto& e : entries)
                paths << e.absoluteFilePath();
            lastDir = fi.absoluteFilePath();
        } else if (fi.isFile() && isSupportedImage(fi)) {
            paths << fi.absoluteFilePath();
        }
    }

#if DRAGNDROP_DEBUG_ENABLE
    qDebug() << "[DND] addDroppedUrls: collected" << paths.size() << "image path(s):" << paths;
#endif
    if (paths.isEmpty()) return;

    // One undo step for the whole drop. If a folder was dropped, remember it as the project's input
    // directory (same as Add-from-directory) so the next scan re-opens there; the assignment is inside
    // the bracket so it is captured in the snapshot.
    auto& item = m_workspace.projectItems[m_projectIndex];
#if DRAGNDROP_DEBUG_ENABLE
    const auto beforeCount = item.getInputImages().size();
#endif
    commitEdit(tr("Add files"), [&]{
        if (!lastDir.isEmpty())
            item.inputDirectory = lastDir.toStdString();
        addInputPaths(paths);
    }, EditScope::InputFiles);
#if DRAGNDROP_DEBUG_ENABLE
    qDebug() << "[DND] addDroppedUrls: input count" << beforeCount << "->"
             << m_workspace.projectItems[m_projectIndex].getInputImages().size()
             << "(no change = dropped file(s) already in the list -> dedup)";
#endif
}

// ---------------------------------------------------------------------------
// Text & bubble overlays
//
// Two layers meet here: the SVG asset on disk — which is both the artwork and the composition —
// and the library's inventory entry. The library owns uid minting, hashing and content dedup, so
// creation always goes through addOverlay(); everything else is a straight write of what the editor
// sends.
// ---------------------------------------------------------------------------

namespace {

/**
 * What an overlay drawn from @p c does to the strip, set on @p o after its placement: a mask object hides the overlays
 * below it; a censor that obscures pixelates or blurs what is below it, by its size. A Solid censor is an ordinary
 * overlay.
 */
void stampRole(Platemaker::Models::StripOverlay& o, const Composition& c)
{
    using Platemaker::Models::OverlayRole;
    const bool obscures = isObscuring(c);
    o.role              = isMaskObject(c) ? OverlayRole::Mask : obscures ? OverlayRole::Censor : OverlayRole::Overlay;
    o.censor            = obscures && c.censor->effect == Censor::Effect::Blur ? Platemaker::Models::CensorEffect::Blur
                                                                              : Platemaker::Models::CensorEffect::Pixelate;
    // The size at the overlay's scale (its width on the strip over the file's), over the target width.
    const qreal fileWidth = Geometry::bounds(c).width();
    o.censorSizeFrac      = obscures && fileWidth > 0.0 ? c.censor->size * o.wFrac / fileWidth : 0.0;
}

} // namespace

void Project::setCompositions(Composition::Map compositions)
{
    m_compositions = std::move(compositions);
}

void Project::createOverlay(const Composition& composition, double xFrac, double yFrac, double wFrac,
                            const QString& anchorInputUid)
{
    if (!mayWrite())
        return;
    // A duplicate holds its original's ids: what this project holds already is given fresh ones, before the file.
    Composition     created = composition;
    QSet<ElementId> taken   = idsOf(m_compositions);
    reissueIds(created, taken);
    const QString dir = CompositionStore::ensureOverlaysDir(m_workspacePath);
    if (dir.isEmpty()) {
        tellUnwritten(tr("Save the workspace first — bubbles are stored next to the workspace "
                         "file, in an 'overlays' folder."));
        return;
    }

    const QString asset = Svg::writeFile(dir, created);
    if (asset.isEmpty()) {
        tellUnwritten(tr("Could not write the bubble to:\n%1").arg(dir));
        return;
    }

    commitOverlayEdit(tr("Add bubble"), [&] {
        auto& item = m_workspace.projectItems[m_projectIndex];
        // The library mints the uid, hashes the file and reuses an existing path for identical content.
        const std::string uid =
            item.addOverlay(asset.toStdString(), xFrac, yFrac, wFrac,
                            Platemaker::Models::BlendMode::Over, anchorInputUid.toStdString());
        for (auto& o : item.getStripOverlays())
            if (o.uid == uid)
                stampRole(o, created);
        m_compositions.insert(QString::fromStdString(uid), created);
        storeContents();
        emit compositionsChanged(m_compositions);
        emit projectModified();
        refreshLetteringViews();
    });
}

void Project::rewriteOverlayAssets(const QStringList& uids)
{
    if (!mayWrite())
        return;
    const QString dir = CompositionStore::overlaysDir(m_workspacePath);
    if (dir.isEmpty())
        return;

    QStringList failed;
    for (const auto& o : m_workspace.projectItems[m_projectIndex].getStripOverlays()) {
        const QString uid = QString::fromStdString(o.uid);
        const auto    it  = m_compositions.constFind(uid);
        if (it == m_compositions.constEnd() || o.assetPath.empty())
            continue;   // a flat asset has no composition to re-emit from, and must be left exactly as it is
        const QString asset = QString::fromStdString(o.assetPath);
        if (!uids.contains(uid) && QFileInfo::exists(asset))
            continue;   // untouched by the step, and its file is there: leave it exactly as it is
        // The path cannot move: a balloon keeps its own file, and a lettered picture's wrapper is named by
        // its content, which the restored composition reproduces.
        if (Svg::writeFile(dir, it.value(), asset).isEmpty())
            failed << QDir::toNativeSeparators(asset);
    }
    warnUnwritten(failed);
}

void Project::warnUnwritten(const QStringList& files)
{
    // The edit stands: the composition is right, and the file is made from it again by the next edit or undo
    // that touches it. Until then the render reads what the file still holds, which the artist must know.
    if (files.isEmpty())
        return;
    tellUnwritten(tr("Could not write %n bubble file(s); the strip may render them as they were:\n%1", "",
                     int(files.size()))
                      .arg(files.join(QLatin1Char('\n'))));
}

void Project::tellUnwritten(const QString& why)
{
    emit filesUnwritten(why);
    if (!m_unwrittenBox) {
        m_unwrittenBox = new QMessageBox(QMessageBox::Warning, tr("Text & bubbles"), {}, QMessageBox::Ok, this);
        m_unwrittenBox->setAttribute(Qt::WA_DeleteOnClose);
        m_unwrittenBox->setModal(false);
    }
    m_unwrittenBox->setText(why);
    m_unwrittenBox->show();
}

void Project::importOverlayPicture(const QString& sourceFile, double xFrac, double yFrac,
                                   double wFrac, QSize naturalSize, const QString& anchorInputUid)
{
    if (!mayWrite())
        return;
    const QString dir = CompositionStore::ensureOverlaysDir(m_workspacePath);
    if (dir.isEmpty()) {
        QMessageBox::warning(this, tr("Import artwork"),
                             tr("Save the workspace first — artwork is stored next to the workspace "
                                "file, in an 'overlays' folder."));
        return;
    }

    QFile src(sourceFile);
    if (!src.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Import artwork"),
                             tr("Could not read:\n%1").arg(sourceFile));
        return;
    }
    const QByteArray bytes = src.readAll();
    src.close();

    // Ask the renderer that will have to draw it, rather than trusting the extension. An SVG using
    // features it cannot handle, or one whose visible result is empty, is better refused here than
    // placed as an invisible rectangle the author then has to hunt for.
    const QFileInfo fi(sourceFile);
    if (fi.suffix().compare(QLatin1String("svg"), Qt::CaseInsensitive) == 0) {
        const auto probe =
            Platemaker::Core::StripOverlayCompositor{}.rasterizeSvgRgba(bytes.toStdString(), 1.0);
        if (!probe.isValid()) {
            QMessageBox::warning(this, tr("Import artwork"),
                                 tr("This SVG could not be rendered, so it would not appear in the "
                                    "output either:\n%1").arg(sourceFile));
            return;
        }
    }

    const QString sha = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()).left(16);
    const QString dest = dir + QStringLiteral("/art-") + sha + QLatin1Char('.') + fi.suffix().toLower();

    // **An SVG we wrote comes home as a balloon.** Our own files carry the parameters they were drawn
    // from, in a namespace no renderer looks at, and `Svg::read()` reads them back — so a bubble
    // shared with a collaborator, or copied out of another chapter, arrives re-typable instead of being
    // filed as a picture of itself. A foreign SVG has no such recipe and stays artwork, which is the
    // honest answer: its paths are not something our ten silhouettes can express.
    bool        ours    = false;
    Composition adopted = Svg::read(bytes, &ours);
    // Its ids may be ones this project holds already (the same bubble imported twice, one exported from here). Given
    // fresh ones, it is written as it now is, to a file of its own, rather than copied.
    QString         asset = dest;
    QSet<ElementId> taken = idsOf(m_compositions);
    if (ours && reissueIds(adopted, taken)) {
        asset = Svg::writeFile(dir, adopted);
        if (asset.isEmpty()) {
            QMessageBox::warning(this, tr("Import artwork"), tr("Could not write the artwork to:\n%1").arg(dir));
            return;
        }
    } else if (!QFile::exists(dest)) {   // identical artwork imported twice keeps one copy
        QFile out(dest);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(bytes) < 0) {
            QMessageBox::warning(this, tr("Import artwork"),
                                 tr("Could not write the artwork to:\n%1").arg(dir));
            return;
        }
    }

    commitOverlayEdit(ours ? tr("Import bubble") : tr("Import artwork"), [&] {
        auto& item = m_workspace.projectItems[m_projectIndex];
        const std::string uid =
            item.addOverlay(asset.toStdString(), xFrac, yFrac, wFrac,
                            Platemaker::Models::BlendMode::Over, anchorInputUid.toStdString());
        if (ours) {
            // The composition is what makes it an object we author rather than one we merely place. The file
            // beside it already matches, so nothing is rewritten until the first edit.
            m_compositions.insert(QString::fromStdString(uid), adopted);
        } else {
            // **A picture gets a composition too**: a picture, and words seated on it. It
            // carries no geometry of ours, and knows which file the object is without asking the overlay.
            // Its size is the picture's own pixels, as the side that could still see the original read them —
            // through the one loader that knows to ask an SVG rather than the image plugin. It is what
            // `Svg::write()` writes as the wrapper's width, height and viewBox once the picture is lettered,
            // so a guess here is a wrong aspect ratio in the render.
            m_compositions.insert(QString::fromStdString(uid), pictureObject(QFileInfo(dest).fileName(), naturalSize));
        }
        storeContents();
        emit compositionsChanged(m_compositions);
        emit projectModified();
        refreshLetteringViews();
    });
}

void Project::deleteOverlays(const QStringList& uids, const QString& undoText)
{
    if (uids.isEmpty())
        return;

    auto kept = m_workspace.projectItems[m_projectIndex].getStripOverlays();   // a copy, to edit
    kept.erase(std::remove_if(kept.begin(), kept.end(),
                              [&uids](const Platemaker::Models::StripOverlay& o) {
                                  return uids.contains(QString::fromStdString(o.uid));
                              }),
               kept.end());

    // The compositions go with their overlays. A composition left behind would describe a bubble that no longer
    // exists, and would come back to life if an overlay ever reused its uid.
    Composition::Map compositions = m_compositions;
    for (const QString& uid : uids)
        compositions.remove(uid);

    applyOverlays(std::move(kept), std::move(compositions),
                  m_workspace.projectItems[m_projectIndex].getOverlayGroups(), undoText);
}

void Project::restoreMissingGroups(const QString& undoText)
{
    const auto& item   = m_workspace.projectItems[m_projectIndex];
    auto        groups = item.getOverlayGroups();   // a copy, to edit
    if (StripEdit::Document::restoreMissing(groups, item.getStripOverlays(), tr("Restored group %1")) == 0)
        return;
    applyOverlays(item.getStripOverlays(), m_compositions, std::move(groups), undoText);
}

void Project::applyOverlays(std::vector<Platemaker::Models::StripOverlay> overlays,
                            Composition::Map                                  compositions,
                            std::vector<Platemaker::Models::OverlayGroup>    groups,
                            const QString&                               undoText,
                            const QList<Composition>&                    created)
{
    // Refused whole rather than applied without its files: a composition saying one thing while the file the
    // render reads says another is worse than an edit that did not happen.
    if (!mayWrite())
        return;

    // No undo text: only how the stack is viewed changed (a group folded). Kept with the workspace, as a splitter
    // is, but not a step and not a change to save on its own.
    if (undoText.isEmpty()) {
        m_workspace.projectItems[m_projectIndex].getOverlayGroups() = std::move(groups);
        return;
    }

    const QString dir = CompositionStore::ensureOverlaysDir(m_workspacePath);
    QStringList   failed;

    // The new ones first: without its file, a new overlay is not made, and the step it belongs to neither.
    const auto isNew = [](const Platemaker::Models::StripOverlay& o) { return o.uid.empty(); };
    if (std::count_if(overlays.begin(), overlays.end(), isNew) != created.size())
        return;   // a caller that lost count; registering half of it is worse
    // A piece of a split holds ids of the balloon it came from (the balloon's own, its mask's): what another holds is
    // given fresh ones, before the files.
    QList<Composition> pieces = created;
    QSet<ElementId>    taken  = idsOf(compositions);
    for (Composition& c : pieces)
        reissueIds(c, taken);
    QStringList assets;
    for (const Composition& c : std::as_const(pieces)) {
        assets << (dir.isEmpty() ? QString{} : Svg::writeFile(dir, c));
        if (assets.last().isEmpty()) {
            tellUnwritten(tr("Could not write the bubble to:\n%1").arg(dir));
            return;
        }
    }

    // Re-write only what actually changed. A move or a reorder touches no artwork, so the common
    // gesture writes no files at all; a text or styling edit rewrites exactly one bubble.
    for (auto& o : overlays) {
        if (isNew(o))
            continue;
        const QString uid = QString::fromStdString(o.uid);
        const auto    it  = compositions.constFind(uid);
        if (it == compositions.constEnd())
            continue;                                   // flat asset: no parameters, nothing to re-emit
        stampRole(o, it.value());
        if (m_compositions.contains(uid) && m_compositions.value(uid) == it.value())
            continue;                                   // unchanged content

        // Overwrite the file this overlay owns — unless another overlay shares it, which happens when
        // addOverlay() deduped two identical bubbles onto one path at creation. Writing through that
        // would silently re-letter the other one, so fork to a fresh file instead.
        const QString owned  = QString::fromStdString(o.assetPath);
        const bool    shared = std::count_if(overlays.begin(), overlays.end(),
                                             [&o](const Platemaker::Models::StripOverlay& other) {
                                                 return other.assetPath == o.assetPath;
                                             }) > 1;
        const QString asset = dir.isEmpty()
            ? QString{}
            : Svg::writeFile(dir, it.value(), shared ? QString{} : owned);
        if (asset.isEmpty()) {
            failed << QDir::toNativeSeparators(owned);
            continue;                                   // keep the previous asset rather than lose it
        }

        o.assetPath = asset.toStdString();
        try {
            // The hash is what the staleness signature watches: without updating it, a re-written
            // bubble would look changed on screen and render as the old one.
            o.sha256 = Platemaker::Infrastructure::FileMetaData::computeFileSha256(o.assetPath);
        } catch (const std::exception&) {
            o.sha256.clear();
        }
    }
    warnUnwritten(failed);

    commitOverlayEdit(undoText, [&] {
        auto& item = m_workspace.projectItems[m_projectIndex];
        m_compositions = std::move(compositions);
        item.getOverlayGroups() = std::move(groups);
        // The library mints each new uid; addOverlay() appends, so each is then put back at its place.
        std::vector<Platemaker::Models::StripOverlay> kept;
        std::copy_if(overlays.begin(), overlays.end(), std::back_inserter(kept), [&](const auto& o) { return !isNew(o); });
        item.getStripOverlays() = kept;
        qsizetype next = 0;
        for (auto& o : overlays) {
            if (!isNew(o))
                continue;
            const std::string uid = item.addOverlay(assets.at(next).toStdString(), o.xFrac, o.yFrac, o.wFrac, o.blend,
                                                    o.anchorInputUid);
            const bool        enabled = o.enabled;
            const std::string group   = o.groupUid;   // a piece stays in the group its balloon was in
            o                         = item.getStripOverlays().back();
            o.enabled                 = enabled;
            o.groupUid                = group;
            stampRole(o, pieces.at(next));
            m_compositions.insert(QString::fromStdString(uid), pieces.at(next++));
        }
        item.getStripOverlays() = std::move(overlays);
        storeContents();
        emit compositionsChanged(m_compositions);
        emit projectModified();
        refreshLetteringViews();
    });
}
