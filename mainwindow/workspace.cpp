#include "mainwindow.hpp"
#include "ui_mainwindow.h"
#include "project.hpp"
#include "canvasprofiledialog.hpp"
#include "managecanvasprofilesdialog.hpp"
#include "manageoutputprofilesdialog.hpp"
#include "outputprofiledialog.hpp"
#include "templatesdialog.hpp"
#include "renderworker.hpp"
#include "compositionstore.hpp"
#include "svg.hpp"
#include "workspacefolder.hpp"
#include "workspacelock.hpp"
#include "editor.hpp"
#include "geometry.hpp"

#include <platemaker/infrastructure/file/file_meta_data.hpp>
#include <platemaker/models/output_profile.hpp>

#include <QCryptographicHash>
#include <QCloseEvent>
#include <QCollator>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidgetItem>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QStatusBar>
#include <QSettings>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// File menu slots
// ---------------------------------------------------------------------------

void MainWindow::onOpenWorkspace()
{
    // Skip if a render is in progress
    if (m_rendering) { setProjectStatus(tr("Stop the current render first.")); return; }
    // Prompt to save changes if the current workspace is modified
    if (!maybeSave()) return;

    // Open a file dialog to select a workspace file (JSON) to load. If the user selects a file, load the workspace.
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open Workspace"), defaultDialogDir(),
        tr("Platemaker Workspace (*.platemaker.json);;All files (*)"));
    if (!path.isEmpty())
        loadWorkspace(path);
}

void MainWindow::onNewWorkspace()
{
    // Skip if a render is in progress
    if (m_rendering) { setProjectStatus(tr("Stop the current render first.")); return; }
    // Prompt to save changes if the current workspace is modified
    if (!maybeSave()) return;

    // Prompt the user to select a file path for the new workspace — in a folder no other workspace uses.
    // If the user selects a path, create a new workspace and save it to that path.
    const QString path = askWorkspaceFile(tr("New Workspace"), defaultDialogDir());
    if (path.isEmpty()) return;
    std::unique_ptr<WorkspaceLock> lock = holdsFolderOf(path) ? std::move(m_lock) : lockFolderOf(path);
    if (!lock) return;

    // Create a new workspace with a default output profile and save it to the selected path.
    closeWorkspace();

    // A new workspace starts with no output profiles of its own: presets are code-defined,
    // never persisted, and always available from the catalogue (so rendering has at least one
    // profile without this file storing anything about what a preset contains). The user's own
    // profiles are added later via Manage → New / Duplicate. This matches the CLI's
    // `workspace create`, which also stores nothing until the settings diverge from a preset.
    m_workspace = Platemaker::Models::Workspace{};
    m_workspacePath = path;
    m_lock = std::move(lock);

    try {
        m_serializer.save(m_workspace, path.toStdString());
    } catch (const std::exception &e) {
        QMessageBox::critical(this, tr("Error"),
            tr("Cannot create workspace:\n%1").arg(e.what()));
        closeWorkspace();
        return;
    }

    // Update the UI to reflect the new workspace,
    // capture a snapshot for change tracking, 
    // and add the new workspace to the recent workspaces list.
    captureSnapshot();
    watchScripts();   // the folder, to see `scripts/` made
    addToRecentWorkspaces(path);
    applyWorkspaceToUi();
}

void MainWindow::onSave()
{
    // Skip if no workspace is loaded
    if (m_workspacePath.isEmpty()) { onSaveAs(); return; }
    // Nothing is written over a folder another computer has taken over.
    if (!canWriteWorkspace()) return;

    // Save the current workspace to disk. If the save operation fails, show an error message to the user.
    try {
        m_serializer.save(m_workspace, m_workspacePath.toStdString());
        // No companion file to write: a bubble's authoring parameters live inside the SVG the library
        // already references, and that was written when the edit settled. The scripts are files of their
        // own, written when they changed or their project was renamed.
        const bool scriptsSaved = saveScripts();
        captureSnapshot();
        if (!scriptsSaved)
            setDirty(true);
    } catch (const std::exception &e) {
        QMessageBox::critical(this, tr("Error"),
            tr("Cannot save workspace:\n%1").arg(e.what()));
    }
}

void MainWindow::onSaveAs()
{
    // Prompt the user to select a file path to save the current workspace — in a folder no other workspace
    // uses, which includes this one's own folder under a different name.
    // If the user selects a path, save the workspace to that path and add it to the recent workspaces list.
    const QString path = askWorkspaceFile(
        tr("Save Workspace As"), m_workspacePath.isEmpty() ? defaultDialogDir() : m_workspacePath);
    if (path.isEmpty()) return;

    // A new folder is claimed before anything is written to it; the old one is let go once the workspace
    // has left it (at the end of this function, whether or not the save succeeded — the path has moved).
    std::unique_ptr<WorkspaceLock> previous;
    if (!holdsFolderOf(path)) {
        std::unique_ptr<WorkspaceLock> next = lockFolderOf(path);
        if (!next) return;
        previous = std::move(m_lock);
        m_lock   = std::move(next);
    }

    // Everything the workspace made comes along, before a byte of it is saved there. On failure the
    // workspace stays where it was, still holding its own folder.
    if (!collectWorkspaceFiles(path)) {
        if (previous)
            m_lock = std::move(previous);
        return;
    }

    // Save the current workspace to the selected path.
    // If the save operation fails, show an error message to the user.
    m_workspacePath = path;
    rememberWorkspaceLayout();   // the copy opens as it is laid out now
    // New bubbles are written next to the workspace file, so every open project has to learn where that
    // is now. (Input pages keep the absolute paths they were added with — they are the user's files.)
    for (QDockWidget* dock : std::as_const(m_openProjectDocks))
        if (auto* pw = qobject_cast<Project*>(dock->widget()))
            pw->setWorkspacePath(m_workspacePath);
    // An open strip editor holds its own copy of the overlays; left with the old paths, its next edit
    // would write them back into the model.
    for (QDockWidget* strip : std::as_const(m_openStripDocks))
        refreshStripEditor(strip);

    onSave();
    if (!isWorkspaceModified())   // save succeeded
        addToRecentWorkspaces(path);
}

void MainWindow::onCloseWorkspace()
{
    // Skip if a render is in progress
    if (m_rendering) { setProjectStatus(tr("Stop the current render first.")); return; }
    // Prompt to save changes if the current workspace is modified
    if (!maybeSave()) return;

    closeWorkspace();
}

void MainWindow::onRevealInExplorer()
{
    // Skip if no workspace is loaded
    if (m_workspacePath.isEmpty()) return;

    // Open the system file explorer at the directory containing the current workspace file.
    QDesktopServices::openUrl(
        QUrl::fromLocalFile(QFileInfo(m_workspacePath).absolutePath()));
}

// ---------------------------------------------------------------------------
// One workspace per folder (see workspacefolder.hpp for why)
// ---------------------------------------------------------------------------

namespace {

//! Paints a selected row in the accent colour. The windows11 style marks a selection with a faint tint,
//! which is enough where a selection is a cursor — but here the selected row is the file that survives,
//! and the others go to the Recycle Bin, so which one it is must not be a matter of squinting. The
//! Active colours are used whatever the window's state, so it stays as clear while a message box is up.
class AccentSelectionDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        if (opt.state & QStyle::State_Selected) {
            painter->fillRect(opt.rect, opt.palette.brush(QPalette::Active, QPalette::Highlight));
            opt.state &= ~QStyle::State_Selected;   // or the style draws its own tint over ours
            opt.palette.setColor(QPalette::Text, opt.palette.color(QPalette::Active, QPalette::HighlightedText));
        }
        QStyledItemDelegate::paint(painter, opt, index);
    }
};

} // namespace

QString MainWindow::askWorkspaceFile(const QString &title, QString startAt)
{
    for (;;) {
        const QString path = QFileDialog::getSaveFileName(
            this, title, startAt, tr("Platemaker Workspace (*.platemaker.json);;All files (*)"));
        if (path.isEmpty())
            return {};

        const QStringList others = otherWorkspacesBeside(path);
        if (others.isEmpty())
            return path;

        // The folder is taken. A subfolder named after the new file is the answer that needs no further
        // thought, so it is the one offered first; the name drops the ".platemaker.json" the file carries.
        const QFileInfo chosen(path);
        const QString   folderName = chosen.baseName().isEmpty() ? tr("Workspace") : chosen.baseName();

        QMessageBox box(QMessageBox::Warning, title,
                        tr("This folder already holds a workspace:\n%1\n\n"
                           "Each workspace keeps its bubbles, artwork and templates in the folder it is "
                           "saved in, so two in one folder would share — and eventually delete — each "
                           "other's files.")
                            .arg(QFileInfo(others.first()).fileName()),
                        QMessageBox::NoButton, this);
        QPushButton *createBtn = box.addButton(
            tr("Create folder \"%1\" here and save inside it").arg(folderName), QMessageBox::AcceptRole);
        QPushButton *elsewhereBtn = box.addButton(tr("Choose another location…"), QMessageBox::ActionRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(createBtn);
        box.exec();

        if (box.clickedButton() == elsewhereBtn) {
            startAt = chosen.absolutePath();
            continue;
        }
        if (box.clickedButton() != createBtn)
            return {};

        const QString folder = QDir(chosen.absolutePath()).filePath(folderName);
        if (!QDir().mkpath(folder)) {
            QMessageBox::warning(this, title, tr("Could not create the folder:\n%1").arg(folder));
            return {};
        }
        const QString inside = QDir(folder).filePath(chosen.fileName());
        if (otherWorkspacesBeside(inside).isEmpty())
            return inside;
        // That subfolder already belongs to a workspace of the same name — back to the dialog, there.
        startAt = inside;
    }
}

QString MainWindow::resolveSharedFolder(const QString &path, QString *failure)
{
    const QStringList all = workspacesInFolder(QFileInfo(path).absolutePath());
    if (all.size() <= 1)
        return path;
    if (failure) {
        *failure = tr("The folder of %1 holds %n workspaces, which share one set of files: the author opens it once "
                      "and chooses the one to keep.", "", static_cast<int>(all.size()))
                       .arg(QDir::toNativeSeparators(path));
        return {};
    }

    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("SharedFolderDialog"));
    dlg.setWindowTitle(tr("Several workspaces in one folder"));
    auto *layout = new QVBoxLayout(&dlg);

    auto *intro = new QLabel(
        tr("This folder holds %n workspaces. Each workspace keeps its bubbles, artwork and templates in "
           "the folder it is saved in, so these share one set of files, and nothing that tidies or copies "
           "them can be safe.\n\n"
           "Choose the workspace to keep. The others are moved to the Recycle Bin, where they can be "
           "restored from — into a folder of their own.", "", static_cast<int>(all.size())),
        &dlg);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *list = new QTreeWidget(&dlg);
    list->setObjectName(QStringLiteral("workspaces"));
    list->setRootIsDecorated(false);
    list->setItemDelegate(new AccentSelectionDelegate(list));
    list->setHeaderLabels({tr("Workspace"), tr("Last saved"), tr("Projects"), tr("Objects")});
    for (const QString &ws : all) {
        auto *row = new QTreeWidgetItem(list);
        const QFileInfo fi(ws);
        row->setText(0, fi.fileName());
        row->setToolTip(0, QDir::toNativeSeparators(ws));
        row->setData(0, Qt::UserRole, ws);
        row->setText(1, QLocale().toString(fi.lastModified(), QLocale::ShortFormat));
        // What is inside is what tells two copies apart — a Drive conflict copy has the same name plus
        // " (1)" and may differ in exactly this. A file that will not load says so rather than guessing.
        try {
            const auto loaded = m_serializer.load(ws.toStdString());
            std::size_t objects = 0;
            for (const auto &project : loaded.projectItems)
                objects += project.getStripOverlays().size();
            row->setText(2, QString::number(loaded.projectItems.size()));
            row->setText(3, QString::number(objects));
        } catch (const std::exception &e) {
            row->setText(2, tr("unreadable"));
            row->setToolTip(2, QString::fromUtf8(e.what()));
        }
        if (QFileInfo(ws) == QFileInfo(path))
            list->setCurrentItem(row);
    }
    for (int c = 0; c < list->columnCount(); ++c)
        list->resizeColumnToContents(c);
    layout->addWidget(list);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Keep selected, move the others to the Recycle Bin"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(list, &QTreeWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted || !list->currentItem())
        return {};

    const QString keep = list->currentItem()->data(0, Qt::UserRole).toString();
    QStringList stuck;
    for (const QString &ws : all)
        if (QFileInfo(ws) != QFileInfo(keep) && !QFile::moveToTrash(ws))
            stuck << QDir::toNativeSeparators(ws);

    // Opening while one is left behind would be opening the folder this dialog exists to refuse.
    if (!stuck.isEmpty()) {
        QMessageBox::warning(this, tr("Several workspaces in one folder"),
                             tr("Could not move to the Recycle Bin:\n%1\n\nMove or delete it yourself, then "
                                "open the workspace again.").arg(stuck.join(QLatin1Char('\n'))));
        return {};
    }
    return keep;
}

bool MainWindow::collectWorkspaceFiles(const QString &newWorkspacePath)
{
    if (m_workspacePath.isEmpty())
        return true;
    const QString oldDir = QFileInfo(m_workspacePath).absolutePath();
    const QString newDir = QFileInfo(newWorkspacePath).absolutePath();
    if (QFileInfo(oldDir) == QFileInfo(newDir))
        return true;   // same folder, same files

    const auto refuse = [this](const QString &file) {
        QMessageBox::warning(this, tr("Save Workspace As"),
                             tr("Could not copy into the new folder:\n%1\n\n"
                                "The workspace was not saved there.")
                                 .arg(QDir::toNativeSeparators(file)));
        return false;
    };

    // Overlays, per project — computed on copies, committed only once everything has made it.
    const QString overlaysDir = CompositionStore::ensureOverlaysDir(newWorkspacePath);
    std::vector<std::vector<Platemaker::Models::StripOverlay>> collected;
    collected.reserve(m_workspace.projectItems.size());
    for (const auto &project : m_workspace.projectItems) {
        auto    overlays = project.getStripOverlays();
        QString failed;
        if (!overlays.empty()) {
            if (overlaysDir.isEmpty())
                return refuse(CompositionStore::overlaysDir(newWorkspacePath));
            if (!collectOverlayFiles(overlays,
                                     m_overlayCompositions.compositions(QString::fromStdString(project.uid)),
                                     overlaysDir, &failed))
                return refuse(failed);
        }
        collected.push_back(std::move(overlays));
    }

    // Templates are stored relative to the workspace folder, so without their files the copy would point
    // at templates it does not have.
    for (const auto &profile : m_workspace.canvasProfiles()) {
        for (const auto &tpl : profile.templates) {   // a PNG and a PSD are both the user's
            const QString rel = QString::fromStdString(tpl.path);
            if (rel.isEmpty() || QDir::isAbsolutePath(rel))
                continue;
            const QString source = QDir(oldDir).filePath(rel);
            if (!QFileInfo::exists(source))
                continue;   // already missing: nothing to carry, and nothing a copy would fix
            const QString dest = QDir(newDir).filePath(rel);
            if (!QDir().mkpath(QFileInfo(dest).absolutePath()) || !copyUnlessIdentical(source, dest))
                return refuse(source);
        }
    }

    // The storyboards' pages to draw on: a script names them by where they are under the folder.
    const QString pagesDir = Storyboard::k_templatesFolder + QStringLiteral("/%1");
    for (const auto &project : m_workspace.projectItems)
        for (const Script::Page &page : m_scripts.document(QString::fromStdString(project.uid)).pages) {
            const QString file = Storyboard::templateOf(page);
            for (const QString &rel : {file, QFileInfo(file).path() + u'/' + Storyboard::k_records}) {
                const QString source = QDir(oldDir).filePath(pagesDir.arg(rel)), dest = QDir(newDir).filePath(pagesDir.arg(rel));
                if (file.isEmpty() || !QFileInfo::exists(source))
                    continue;
                if (!QDir().mkpath(QFileInfo(dest).absolutePath()) || !copyUnlessIdentical(source, dest))
                    return refuse(source);
            }
        }

    // The scripts, whole: copies the author kept beside a script are theirs too.
    const QDir oldScripts(Script::scriptsDir(m_workspacePath));
    const QDir newScripts(Script::scriptsDir(newWorkspacePath));
    const QFileInfoList scripts = oldScripts.entryInfoList(QDir::Files, QDir::Name);
    if (!scripts.isEmpty() && !QDir().mkpath(newScripts.path()))
        return refuse(newScripts.path());
    for (const QFileInfo &script : scripts)
        if (!copyUnlessIdentical(script.absoluteFilePath(), newScripts.filePath(script.fileName())))
            return refuse(script.absoluteFilePath());

    // The scenes, whole: one no panel shows yet is the author's too.
    const QDir oldScenes(QDir(oldDir).filePath(Storyboard::k_scenesFolder)), newScenes(QDir(newDir).filePath(Storyboard::k_scenesFolder));
    for (QDirIterator scene(oldScenes.path(), {QStringLiteral("*.glb")}, QDir::Files, QDirIterator::Subdirectories); scene.hasNext();) {
        const QString source = scene.next(), dest = newScenes.filePath(oldScenes.relativeFilePath(source));
        if (!QDir().mkpath(QFileInfo(dest).absolutePath()) || !copyUnlessIdentical(source, dest))
            return refuse(source);
    }

    // The workspace's own fonts, whole — a licence beside a font travels with it.
    const QDir oldFonts(QDir(oldDir).filePath(QString::fromLatin1(k_workspaceFontsFolder)));
    const QDir newFonts(QDir(newDir).filePath(QString::fromLatin1(k_workspaceFontsFolder)));
    const QFileInfoList fonts = oldFonts.entryInfoList(QDir::Files, QDir::Name);
    if (!fonts.isEmpty() && !QDir().mkpath(newFonts.path()))
        return refuse(newFonts.path());
    for (const QFileInfo &font : fonts)
        if (!copyUnlessIdentical(font.absoluteFilePath(), newFonts.filePath(font.fileName())))
            return refuse(font.absoluteFilePath());

    for (std::size_t i = 0; i < collected.size(); ++i)
        m_workspace.projectItems[i].getStripOverlays() = std::move(collected[i]);
    return true;
}

QStringList MainWindow::referencedWorkspaceFiles() const
{
    QStringList used;
    const QString folder = QFileInfo(m_workspacePath).absolutePath();
    for (const auto &project : m_workspace.projectItems) {
        const Composition::Map compositions = m_overlayCompositions.compositions(QString::fromStdString(project.uid));
        for (const auto &overlay : project.getStripOverlays()) {
            const QString asset = QString::fromStdString(overlay.assetPath);
            used << asset;
            // A lettered picture's overlay is its wrapper; the picture sits beside it, named by its composition.
            const auto rec = compositions.constFind(QString::fromStdString(overlay.uid));
            if (rec != compositions.constEnd() && rec->picture)
                used << QDir(QFileInfo(asset).absolutePath()).filePath(rec->picture->file);
        }
    }
    for (const auto &profile : m_workspace.canvasProfiles())
        for (const auto &tpl : profile.templates)   // every format: a PNG beside a PSD stays
            if (!tpl.path.empty())
                used << QDir(folder).filePath(QString::fromStdString(tpl.path));
    return used;
}

void MainWindow::sweepWorkspaceFolder()
{
    const QString folder = QFileInfo(m_workspacePath).absolutePath();
    // The other guarantee (the lock is the caller's): a folder another workspace shares has files this one
    // cannot see the use of.
    if (workspacesInFolder(folder).size() != 1)
        return;   // cannot happen after resolveSharedFolder() at open, and must not proceed if it somehow does

    const QStringList unused = unusedWorkspaceFiles(folder, referencedWorkspaceFiles());
    if (unused.isEmpty())
        return;

    const QDir  root(folder);
    int         moved = 0;
    QStringList refused;
    for (const QString &file : unused) {
        if (QFile::moveToTrash(file)) {
            ++moved;
            logAction(LogLevel::Info,
                tr("Moved unused file to the Recycle Bin: %1").arg(root.relativeFilePath(file)));
        } else {
            refused << file;
        }
    }
    if (moved > 0)
        statusBar()->showMessage(
            tr("Moved %n unused file(s) to the Recycle Bin.", "", moved), k_noticeMs);

    // No trash here (a network share, removable media): ask once, and ask again next time on Keep.
    if (refused.isEmpty())
        return;
    const auto answer = QMessageBox::question(
        this, tr("Unused files"),
        tr("%n unused file(s) in this workspace's folder could not be moved to the Recycle Bin.\n\n"
           "Delete them permanently? Nothing in the workspace uses them.", "", static_cast<int>(refused.size())),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;
    for (const QString &file : std::as_const(refused))
        if (QFile::remove(file))
            logAction(LogLevel::Info, tr("Deleted unused file: %1").arg(root.relativeFilePath(file)));
}

namespace {

//! @p overlay's file is now @p written: its path and its hash.
void setOverlayFile(Platemaker::Models::StripOverlay &overlay, const QString &written)
{
    overlay.assetPath = written.toStdString();
    try {
        overlay.sha256 = Platemaker::Infrastructure::FileMetaData::computeFileSha256(overlay.assetPath);
    } catch (const std::exception &) {
        overlay.sha256.clear();
    }
}

} // namespace

void MainWindow::restoreMissingOverlays(int projectIndex)
{
    auto                  &project      = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    const Composition::Map compositions = m_overlayCompositions.compositions(QString::fromStdString(project.uid));

    int  restored = 0;
    bool changed  = false;
    for (auto &overlay : project.getStripOverlays()) {
        const auto    rec   = compositions.constFind(QString::fromStdString(overlay.uid));
        const QString asset = QString::fromStdString(overlay.assetPath);
        if (rec == compositions.constEnd() || asset.isEmpty() || QFileInfo::exists(asset))
            continue;
        // Its lettering would be baked in a stand-in, unasked: left to the advisory until its font is here.
        if (std::any_of(rec->words.cbegin(), rec->words.cend(),
                        [](const Words &w) { return !Geometry::fontFallback(w).isEmpty(); }))
            continue;
        const QString dir = CompositionStore::ensureOverlaysDir(m_workspacePath);
        if (dir.isEmpty())
            return;
        const bool    here    = QFileInfo(asset).absolutePath() == QFileInfo(dir).absoluteFilePath();
        const QString written = Svg::writeFile(dir, *rec, here ? asset : QString{});
        if (written.isEmpty() || !QFileInfo::exists(written))
            continue;   // cannot be written, or a picture, which is its own file: the advisory says so
        const std::string pathBefore = overlay.assetPath;
        const std::string hashBefore = overlay.sha256;
        setOverlayFile(overlay, written);
        changed = changed || overlay.assetPath != pathBefore || overlay.sha256 != hashBefore;
        ++restored;
        logAction(LogLevel::Info, tr("Made again, its file was missing: %1 (%2)")
                                      .arg(objectLabel(*rec), QFileInfo(written).fileName()));
    }
    if (restored == 0)
        return;
    refreshAdvisoriesFor(projectIndex);
    if (!changed)
        return;
    setDirty(true);
    // Open strip editors hold their own copy of the overlays (see healFontFallbacks()).
    for (QDockWidget *strip : std::as_const(m_openStripDocks))
        refreshStripEditor(strip);
}

void MainWindow::rewriteReissuedOverlays(const QStringList &uids)
{
    if (uids.isEmpty())
        return;
    const QString   dir = CompositionStore::overlaysDir(m_workspacePath);
    const QFileInfo home(dir);

    int rewritten = 0;
    for (auto &project : m_workspace.projectItems) {
        const Composition::Map compositions = m_overlayCompositions.compositions(QString::fromStdString(project.uid));
        auto                  &overlays     = project.getStripOverlays();
        for (auto &overlay : overlays) {
            const auto rec = compositions.constFind(QString::fromStdString(overlay.uid));
            if (rec == compositions.constEnd() || !uids.contains(rec.key()))
                continue;
            const QString asset  = QString::fromStdString(overlay.assetPath);
            const bool    shared = std::count_if(overlays.cbegin(), overlays.cend(), [&overlay](const auto &other) {
                                       return other.assetPath == overlay.assetPath;
                                   }) > 1;
            const bool    inPlace = !shared && QFileInfo(QFileInfo(asset).absolutePath()) == home;
            const QString written = Svg::writeFile(dir, *rec, inPlace ? asset : QString{});
            if (written.isEmpty())
                continue;   // left as it was; its ids are given again at the next open
            setOverlayFile(overlay, written);
            ++rewritten;
        }
    }
    if (rewritten == 0)
        return;
    setDirty(true);
    // Open strip editors hold their own copy of the overlays (see healFontFallbacks()).
    for (QDockWidget *strip : std::as_const(m_openStripDocks))
        refreshStripEditor(strip);
    logAction(LogLevel::Info, tr("%n object(s) given element ids of their own; their files rewritten.", "", rewritten));
}

void MainWindow::healFontFallbacks()
{
    for (int i = 0; i < static_cast<int>(m_workspace.projectItems.size()); ++i)
        restoreMissingOverlays(i);

    const QString   dir = CompositionStore::overlaysDir(m_workspacePath);
    const QFileInfo home(dir);
    const QDir      root(QFileInfo(m_workspacePath).absolutePath());

    int         healed = 0;
    QStringList families;
    for (auto &project : m_workspace.projectItems) {
        const Composition::Map compositions = m_overlayCompositions.compositions(QString::fromStdString(project.uid));
        for (auto &overlay : project.getStripOverlays()) {
            const auto rec = compositions.constFind(QString::fromStdString(overlay.uid));
            if (rec == compositions.constEnd())
                continue;
            // Re-set once every lettered words has its font: one still missing would bake the stand-in again.
            QStringList installed;
            bool        missing = false;
            for (const Words &w : rec->words) {
                if (w.text.body.isEmpty() || w.text.family.isEmpty())
                    continue;
                if (!QFontDatabase::hasFamily(w.text.family))
                    missing = true;
                else if (!installed.contains(w.text.family))
                    installed << w.text.family;
            }
            if (missing || installed.isEmpty())
                continue;   // nothing lettered in a font of its own, or one still missing — nothing to re-set it in
            const QString asset = QString::fromStdString(overlay.assetPath);
            if (QFileInfo(QFileInfo(asset).absolutePath()) != home)
                continue;   // not this folder's file — never written from here
            QFile file(asset);
            if (!file.open(QIODevice::ReadOnly) || Svg::bakedFontFallback(file.readAll()).isEmpty())
                continue;   // baked in its own font already
            file.close();

            const QString written = Svg::writeFile(dir, *rec, asset);
            if (written.isEmpty())
                continue;   // left as it was; it heals at the next open that can write
            setOverlayFile(overlay, written);
            ++healed;
            for (const QString &family : std::as_const(installed))
                if (!families.contains(family))
                    families << family;
            logAction(LogLevel::Info, tr("Re-set in %1, now installed: %2")
                                          .arg(installed.join(QStringLiteral(", ")), root.relativeFilePath(written)));
        }
    }
    if (healed == 0)
        return;
    setDirty(true);
    // Open strip editors hold their own copy of the overlays; left with the old paths, their next edit
    // would write them back. (At open there are none yet.)
    for (QDockWidget *strip : std::as_const(m_openStripDocks))
        refreshStripEditor(strip);
    statusBar()->showMessage(tr("%n object(s) re-set in %1, now installed.", "", healed)
                                 .arg(families.join(QStringLiteral(", "))),
                             k_noticeMs);
}

// ---------------------------------------------------------------------------
// The workspace lock (see workspacelock.hpp)
// ---------------------------------------------------------------------------

bool MainWindow::holdsFolderOf(const QString &workspacePath)
{
    return m_lock && QFileInfo(m_lock->folder()) == QFileInfo(QFileInfo(workspacePath).absolutePath())
        && m_lock->stillOurs();
}

std::unique_ptr<WorkspaceLock> MainWindow::lockFolderOf(const QString &workspacePath, QString *failure)
{
    const QString folder = QFileInfo(workspacePath).absolutePath();
    // Our own hold on this folder, lost to a takeover, would otherwise answer "open in another window".
    if (m_lock && QFileInfo(m_lock->folder()) == QFileInfo(folder))
        m_lock.reset();

    // The process lock lives with the application, not with the workspace: it must never travel on a
    // synced drive (see WorkspaceLock).
    auto lock = std::make_unique<WorkspaceLock>(
        folder, QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                    .filePath(QStringLiteral("locks")));
    const QString name = QFileInfo(workspacePath).fileName();

    switch (lock->acquire()) {
    case WorkspaceLock::Outcome::Acquired:
        return lock;

    case WorkspaceLock::Outcome::Unavailable:
        // Read-only media or a full disk: better opened unguarded than not at all.
        setProjectStatus(tr("The workspace folder could not be marked as in use — "
                            "another Platemaker could open it at the same time."));
        return lock;

    case WorkspaceLock::Outcome::OpenHere:
        if (failure) {
            *failure = tr("%1 is already open in another Platemaker window.").arg(name);
            return nullptr;
        }
        QMessageBox::information(this, tr("Workspace already open"),
                                 tr("%1 is already open in another Platemaker window.").arg(name));
        return nullptr;

    case WorkspaceLock::Outcome::OpenElsewhere: {
        const WorkspaceLock::Holder holder = lock->holder();
        if (failure) {
            *failure = tr("%1 is open in Platemaker on %2 since %3: taking it over is the author's to decide.")
                           .arg(name, holder.host, QLocale().toString(holder.since, QLocale::ShortFormat));
            return nullptr;
        }
        QMessageBox box(QMessageBox::Warning, tr("Workspace open on another computer"),
                        tr("%1 is open in Platemaker on %2 since %3.\n\n"
                           "If that computer is off, or Platemaker there has crashed, you can take the "
                           "workspace over. If it is still open there, it will stop saving to this folder "
                           "and say so.")
                            .arg(name, holder.host,
                                 QLocale().toString(holder.since, QLocale::ShortFormat)),
                        QMessageBox::NoButton, this);
        QPushButton *takeBtn = box.addButton(tr("Take over"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != takeBtn)
            return nullptr;
        if (!lock->takeOver()) {
            QMessageBox::warning(this, tr("Workspace open on another computer"),
                                 tr("Could not take %1 over — the folder cannot be written.").arg(name));
            return nullptr;
        }
        return lock;
    }
    }
    return nullptr;
}

bool MainWindow::canWriteWorkspace()
{
    if (!m_lock || m_lock->stillOurs())
        return true;
    // Asked from inside whatever was about to write — an edit settling on mouse release, a save — so the
    // prompt waits for that to unwind rather than opening a Save As in the middle of it.
    QTimer::singleShot(0, this, &MainWindow::onWorkspaceTakenOver);
    return false;
}

void MainWindow::onWorkspaceTakenOver()
{
    if (m_takeoverPromptOpen || !m_lock || m_lock->stillOurs())
        return;
    m_takeoverPromptOpen = true;

    const WorkspaceLock::Holder holder = m_lock->holder();
    QMessageBox box(QMessageBox::Warning, tr("Workspace taken over"),
                    tr("%1 was taken over by Platemaker on %2 at %3.\n\n"
                       "Nothing more is saved to its folder from this window. Your unsaved changes can "
                       "still be saved to another folder; closing the workspace discards them.")
                        .arg(QFileInfo(m_workspacePath).fileName(), holder.host,
                             QLocale().toString(holder.since, QLocale::ShortFormat)),
                    QMessageBox::NoButton, this);
    QPushButton *saveAsBtn = box.addButton(tr("Save As…"), QMessageBox::AcceptRole);
    QPushButton *closeBtn  = box.addButton(tr("Close workspace"), QMessageBox::DestructiveRole);
    box.setDefaultButton(saveAsBtn);
    box.exec();
    m_takeoverPromptOpen = false;

    if (box.clickedButton() == saveAsBtn)
        onSaveAs();
    else if (box.clickedButton() == closeBtn)
        closeWorkspace();   // no maybeSave(): saving here is exactly what can no longer be done
}

// ---------------------------------------------------------------------------
// Recent workspaces (advisory — purely a convenience, never required)
// ---------------------------------------------------------------------------

QStringList MainWindow::recentWorkspaces() const
{
    // Absent/corrupt settings simply yield an empty list — never an error.
    return QSettings().value(QStringLiteral("recentWorkspaces")).toStringList();
}

void MainWindow::addToRecentWorkspaces(const QString &path)
{
    // Skip if the path is empty
    if (path.isEmpty()) return;

    const QString canonical = QFileInfo(path).absoluteFilePath();

    QStringList list = recentWorkspaces();
    // Case-insensitive de-dupe so the same file can't appear twice on Windows.
    list.removeIf([&](const QString &p){
        return QString::compare(p, canonical, Qt::CaseInsensitive) == 0;
    });
    list.prepend(canonical);
    while (list.size() > k_maxRecentWorkspaces)
        list.removeLast();

    QSettings().setValue(QStringLiteral("recentWorkspaces"), list);
    rebuildRecentMenu();
}

// ---------------------------------------------------------------------------
// Workspace layout (per machine, per workspace file)
// ---------------------------------------------------------------------------

namespace {

const QString k_layoutGroup = QStringLiteral("workspaceLayouts");
//! What a project's front page is remembered as when it is a hosted view; its own pages go by their names.
const QString k_frontStrip  = QStringLiteral("strip");
const QString k_frontScript = QStringLiteral("script");

//! The settings key of a workspace's layout. A path has slashes, which QSettings reads as groups, so the
//! key is a digest of it; case-folded, as Windows paths are.
QString layoutKey(const QString &workspacePath)
{
    const QByteArray path = QFileInfo(workspacePath).absoluteFilePath().toCaseFolded().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(path, QCryptographicHash::Sha1).toHex());
}

} // namespace

void MainWindow::rememberWorkspaceLayout()
{
    if (m_workspacePath.isEmpty())
        return;

    // Open means what isProjectOpen() means: not hidden, a tab behind another included.
    QStringList projects, strips, scripts;
    for (const QDockWidget *dock : std::as_const(m_openProjectDocks))
        if (!dock->isHidden())
            projects << dock->property("projectUid").toString();
    for (const QDockWidget *dock : std::as_const(m_openStripDocks))
        if (isViewOpen(dock))
            strips << dock->property("projectUid").toString();
    for (const QDockWidget *dock : std::as_const(m_openScriptDocks))
        if (isViewOpen(dock))
            scripts << dock->property("projectUid").toString();
    // Each open project's page in front: reopening its views brings each forward, so it is said apart.
    QVariantMap fronts;
    for (const QString &uid : std::as_const(projects)) {
        const int      idx   = projectIndexForUid(uid);
        const QWidget *front = projectWidget(idx) ? projectWidget(idx)->frontPage() : nullptr;
        if (!front)
            continue;
        fronts[uid] = front == dockForStripEditor(idx)    ? k_frontStrip
                    : front == dockForScriptEditor(idx)   ? k_frontScript
                                                          : front->objectName();
    }

    // Each open strip's zoom, by project.
    QVariantMap zooms;
    for (const QString &uid : std::as_const(strips))
        if (const QDockWidget *dock = dockForStripEditor(projectIndexForUid(uid)))
            if (const auto *editor = qobject_cast<const StripEdit::Editor *>(dock->widget()))
                zooms[uid] = editor->zoom();

    QSettings settings;
    settings.beginGroup(k_layoutGroup);
    settings.beginGroup(layoutKey(m_workspacePath));
    settings.setValue(QStringLiteral("projects"), projects);
    settings.setValue(QStringLiteral("strips"), strips);
    settings.setValue(QStringLiteral("scripts"), scripts);
    settings.setValue(QStringLiteral("fronts"), fronts);
    settings.setValue(QStringLiteral("zooms"), zooms);
    settings.setValue(QStringLiteral("state"), saveState());
    settings.endGroup();

    // Only recent workspaces keep a layout, so the entries cannot pile up.
    QStringList keep{layoutKey(m_workspacePath)};
    for (const QString &recent : recentWorkspaces())
        keep << layoutKey(recent);
    for (const QString &key : settings.childGroups())
        if (!keep.contains(key))
            settings.remove(key);
    settings.endGroup();
}

void MainWindow::restoreWorkspaceLayout()
{
    QSettings settings;
    settings.beginGroup(k_layoutGroup);
    settings.beginGroup(layoutKey(m_workspacePath));

    // The docks first, by project uid: restoreState() places only docks that exist, by object name. A
    // project removed since is simply not there.
    for (const QString &uid : settings.value(QStringLiteral("projects")).toStringList())
        if (const int idx = projectIndexForUid(uid); idx >= 0)
            openProjectDock(idx);
    for (const QString &uid : settings.value(QStringLiteral("strips")).toStringList())
        if (const int idx = projectIndexForUid(uid); idx >= 0)
            openStripEditorDock(idx);
    const QVariantMap zooms = settings.value(QStringLiteral("zooms")).toMap();
    for (auto it = zooms.cbegin(); it != zooms.cend(); ++it)
        if (const QDockWidget *dock = dockForStripEditor(projectIndexForUid(it.key())))
            if (auto *editor = qobject_cast<StripEdit::Editor *>(dock->widget()))
                editor->applyZoom(it.value().toDouble());
    for (const QString &uid : settings.value(QStringLiteral("scripts")).toStringList())
        if (const int idx = projectIndexForUid(uid); idx >= 0)
            openScriptEditorDock(idx);
    // Then each project's page in front, through the project alone: which project is in front is the state's.
    const QVariantMap fronts = settings.value(QStringLiteral("fronts")).toMap();
    for (auto it = fronts.cbegin(); it != fronts.cend(); ++it) {
        const int idx = projectIndexForUid(it.key());
        Project  *pw  = projectWidget(idx);
        if (!pw)
            continue;
        const QString front = it.value().toString();
        if (front == k_frontStrip || front == k_frontScript) {
            if (QDockWidget *view = front == k_frontStrip ? dockForStripEditor(idx) : dockForScriptEditor(idx))
                pw->showView(view);
        } else {
            pw->showOwnPage(front);
        }
    }

    const QByteArray state = settings.value(QStringLiteral("state")).toByteArray();
    if (!state.isEmpty())
        restoreState(state);
}

QString MainWindow::recentLabel(const QString &path)
{
    const QFileInfo file(path);
    return tr("%1 — %2").arg(file.fileName(), file.dir().dirName());
}

void MainWindow::rebuildRecentMenu()
{
    // Skip if the recent menu is not initialized
    if (!m_recentMenu) return;

    m_recentMenu->clear();

    // If there are no recent workspaces, show a disabled menu item indicating that.
    // Otherwise, populate the menu with the recent workspaces, allowing the user to open them or clear the list.
    const QStringList list = recentWorkspaces();
    if (list.isEmpty()) {
        QAction *none = m_recentMenu->addAction(tr("(No recent workspaces)"));
        none->setEnabled(false);
        return;
    }

    // Populate the recent workspaces menu with the list of recent workspaces,
    // allowing the user to open them or clear the list.
    int n = 1;
    for (const QString &path : list) {
        QAction *act = m_recentMenu->addAction(
            tr("&%1  %2").arg(QString::number(n++), recentLabel(path)));
        act->setData(path);
        act->setToolTip(path);
        connect(act, &QAction::triggered, this, [this, path]{
            openRecentWorkspace(path);
        });
    }

    // Add a separator and a "Clear recent list" action to the recent workspaces menu.
    m_recentMenu->addSeparator();
    connect(m_recentMenu->addAction(tr("Clear recent list")),
            &QAction::triggered, this, [this]{
        QSettings().remove(QStringLiteral("recentWorkspaces"));
        rebuildRecentMenu();
    });
}

void MainWindow::openRecentWorkspace(const QString &path)
{
    // Skip if a render is in progress
    if (m_rendering) { setProjectStatus(tr("Stop the current render first.")); return; }
    // Prompt to save changes if the current workspace is modified
    if (!maybeSave()) return;

    // If the selected recent workspace file does not exist, show a warning and remove it from the recent list.
    // Otherwise, load the workspace from the selected path.
    if (!QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("Workspace Not Found"),
            tr("The workspace no longer exists:\n%1\n\n"
               "It has been removed from the recent list.").arg(path));
        QStringList list = recentWorkspaces();
        list.removeAll(path);
        QSettings().setValue(QStringLiteral("recentWorkspaces"), list);
        rebuildRecentMenu();
        return;
    }

    // Load the workspace from the selected recent workspace path.
    loadWorkspace(path);
}

QString MainWindow::defaultDialogDir() const
{
    // Return the default directory for file dialogs.
    // If there are recent workspaces, return the directory of
    // the most recent one; otherwise, return the user's home directory.
    const QStringList list = recentWorkspaces();
    return list.isEmpty() ? QString{}
                          : QFileInfo(list.first()).absolutePath();
}

QString MainWindow::workspaceCacheDir() const
{
    // The per-workspace cache folder next to the workspace file (thumbnails, render logs). Empty when
    // no workspace is loaded — callers treat that as "nowhere to cache" and skip. Single definition,
    // reused by openProjectDock (thumbnails) and persistRenderLog (logs).
    if (m_workspacePath.isEmpty()) return {};
    return QFileInfo(m_workspacePath).absolutePath() + "/.platemaker-cache";
}
