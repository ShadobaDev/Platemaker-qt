#include "project.hpp"
#include "placename.hpp"
#include "history.hpp"
#include "profileimpact.hpp"
#include "ui_project.h"
#include "imagetile.hpp"
#include "flash.hpp"
#include "canvasprofiledialog.hpp"
#include "profiledistinction.hpp"
#include "outputformatoptionswidget.hpp"

#include <platemaker/infrastructure/project_editor/project_editor.hpp>
#include <platemaker/infrastructure/workspace_editor/workspace_editor.hpp>

#include <QCheckBox>
#include <QCollator>
#include <QComboBox>
#include <QDateTime>
#include <QSpinBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QAction>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMessageBox>
#include <QAbstractButton>
#include <QPushButton>
#include <set>
#include <QSet>
#include <QSettings>
#include <QToolButton>

#include <algorithm>
#include <utility>

using namespace Platemaker::Models;

namespace {
// Sort keys stored in comboBoxSortingOpt item data.
enum SortKey { SortByName = 0, SortByCreated = 1, SortByModified = 2 };

// Input tiles are keyed by file path (stored in the list item's UserRole); ProjectEditor works in the
// stable input uids. Map one to the other via the model.
std::string uidForPath(const ProjectItem& pi, const QString& filePath)
{
    const std::string p = filePath.toStdString();
    for (const auto& f : pi.getInputImages())
        if (f.filePath == p)
            return f.uid;
    return {};
}

} // namespace

void Project::addImageTile(const InputFile& file)
{
    // Create a new QListWidgetItem for the image tile and store the file path in its UserRole data.
    auto* listItem = new QListWidgetItem(ui->listInputImageTile);
    listItem->setData(Qt::UserRole, QString::fromStdString(file.filePath));

    // Create a new ImageTile widget, set its file info, and connect its move up/down signals to the Project's slots.
    // A Processed input with no recorded canvas profile was rendered implicitly (no margins) — flag it
    // so the tile shows cyan "Processed (no canvas profile)" rather than a plain green "Processed".
    const bool noProfile = (file.status == FileStatus::Processed) && file.canvasProfileId.empty();
    auto* tile = new ImageTile(this);
    tile->setFileInfo(QString::fromStdString(file.filePath), file.status, m_cacheDir, noProfile);
    connect(tile, &ImageTile::moveUpRequested,   this, &Project::onTileMoveUp);
    connect(tile, &ImageTile::moveDownRequested, this, &Project::onTileMoveDown);

    // Set the size hint of the list item to match the tile's size and set the tile as the widget for the list item.
    listItem->setSizeHint(tile->sizeHint());
    ui->listInputImageTile->setItemWidget(listItem, tile);
}

void Project::setInputTileStatus(const QString& filePath, FileStatus status, bool renderedWithoutProfile)
{
    // Live per-input update during a render: find the tile whose stored path matches and repaint
    // just its status label + border (no thumbnail reload). Each tile keeps its file path in the
    // list item's UserRole (see addImageTile). Matched by path because inputs are reported by path
    // in phase 1, before any slice — there is no positional index to key on as there is for outputs.
    auto* list = ui->listInputImageTile;
    for (int i = 0; i < list->count(); ++i) {
        QListWidgetItem* item = list->item(i);
        if (item->data(Qt::UserRole).toString() != filePath)
            continue;
        if (auto* tile = qobject_cast<ImageTile*>(list->itemWidget(item)))
            tile->setStatus(status, renderedWithoutProfile);
        return;
    }
}

void Project::refreshCanvasProfilesList()
{
    // Clear the current list of canvas profiles in the UI.
    ui->listWidgetCanvasProfiles->clear();

    const auto& project = m_workspace.projectItems[m_projectIndex];
    const auto& wsProfiles = m_workspace.canvasProfiles();

    // If the project has no assigned canvas profiles, display a placeholder item indicating that all workspace profiles are used.
    if (project.canvasProfileIds().empty()) {
        auto* placeholder = new QListWidgetItem(tr("Any (none selected)"));
        placeholder->setFlags(Qt::ItemIsEnabled);
        ui->listWidgetCanvasProfiles->addItem(placeholder);
        return;
    }

    // Iterate through the project's assigned canvas profile IDs and find the corresponding profiles in the workspace. For each matched profile, create a list item with a remove button to allow unassigning the profile.
    for (const auto& id : project.canvasProfileIds()) {
        for (const auto& cp : wsProfiles) {
            // Match the profile by ID. If it matches, create a list item with a remove button.
            if (cp.id != id) continue;

            // Create a new QListWidgetItem for the canvas profile and store its ID in the UserRole data.
            auto* item = new QListWidgetItem();
            item->setData(Qt::UserRole, QString::fromStdString(cp.id));
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            ui->listWidgetCanvasProfiles->addItem(item);
        
            // Create a custom widget for the list item that includes the profile name and a remove button.
            auto* row = new QWidget;
            auto* layout = new QHBoxLayout(row);
            layout->setContentsMargins(4, 1, 2, 1);
            layout->setSpacing(4);

            // Create a label for the profile name and a remove button. The remove button will emit a signal to unassign the profile when clicked.
            auto* nameLabel = new QLabel(QString::fromStdString(cp.name));
            nameLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

            // Create a remove button with a tooltip and connect its clicked signal to a lambda that removes the profile from the project's assigned profiles and refreshes the list.
            row->setObjectName(QStringLiteral("profile-") + QString::fromStdString(cp.id));
            row->setAccessibleName(QString::fromStdString(cp.name));
            auto* removeBtn = new QToolButton;
            removeBtn->setObjectName(QStringLiteral("unlink"));
            removeBtn->setText(QStringLiteral("×"));
            removeBtn->setAutoRaise(true);
            removeBtn->setFixedSize(16, 16);
            removeBtn->setToolTip(tr("Remove assignment"));

            // Add the name label and remove button to the layout of the custom row widget, set the size hint of the list item to match the row's size, and set the row as the widget for the list item.
            layout->addWidget(nameLabel);
            // A name may repeat: what sets this profile apart from its namesakes, or that it is a duplicate.
            for (const Badge& chip : profileDistinctionBadges(wsProfiles, cp, palette()))
                layout->addWidget(makeBadge(chip, row));
            layout->addWidget(removeBtn);

            // Set the size hint of the list item to match the custom row widget's size and set the row as the widget for the list item.
            item->setSizeHint(row->sizeHint());
            ui->listWidgetCanvasProfiles->setItemWidget(item, row);

            // Connect the remove button's clicked signal to a lambda that removes the profile from the project's assigned profiles and refreshes the list. 
            //The lambda captures the profile ID and uses it to find and remove the profile from the project's canvasProfileIds vector.
            const std::string profileId = cp.id;
            connect(removeBtn, &QToolButton::clicked, this, [this, profileId]() {
                commitEdit(tr("Unlink canvas profile"), [&]{
                    auto& proj = m_workspace.projectItems[m_projectIndex];
                    Platemaker::Infrastructure::WorkspaceEditor(m_workspace)
                        .removeCanvasProfileFromProject(proj, profileId);
                    refreshCanvasProfilesList();
                    emit projectModified();
                }, EditScope::CanvasProfiles);
            });
            break;
        }
    }
}
void Project::onAssignCanvasProfiles()
{
    // Assign a canvas profile to the project. Opens a dialog to select from available workspace profiles that are not already assigned to this project.
    const auto& project = m_workspace.projectItems[m_projectIndex];
    const auto& wsProfiles = m_workspace.canvasProfiles();

    // Guard: if there are no workspace profiles, inform the user and return.
    if (wsProfiles.empty()) {
        QMessageBox::information(this, tr("Canvas Profiles"),
            tr("No canvas profiles in workspace. Create one via the Workspace menu."));
        return;
    }

    // Build a list of available profiles that are not already assigned to this project. 
    // If all profiles are already assigned, inform the user and return.
    // Each entry says what sets it apart from a profile of the same name ("3p-m — 2000×8080"), and the
    // choice is resolved by its position, not its name: a name may repeat.
    QStringList available;
    std::vector<std::string> availableIds;
    for (const auto& cp : wsProfiles) {
        const bool linked = std::find(
            project.canvasProfileIds().begin(),
            project.canvasProfileIds().end(),
            cp.id) != project.canvasProfileIds().end();
        if (linked) continue;
        const QString distinction = profileDistinctionText(wsProfiles, cp);
        available << (distinction.isEmpty() ? QString::fromStdString(cp.name)
                                            : QString::fromStdString(cp.name) + QStringLiteral(" — ") + distinction);
        availableIds.push_back(cp.id);
    }

    // Guard: if there are no available profiles to assign, inform the user and return.
    if (available.isEmpty()) {
        QMessageBox::information(this, tr("Canvas Profiles"),
            tr("All workspace canvas profiles are already assigned to this project."));
        return;
    }

    // Prompt the user to select a profile from the available list using a QInputDialog. If the user cancels or selects nothing, return.
    bool ok;
    const QString chosen = QInputDialog::getItem(
        this, tr("Assign Canvas Profile"),
        tr("Select a profile to assign:"),
        available, 0, false, &ok);
    if (!ok || chosen.isEmpty()) return;

    // The chosen entry's profile, by position (two entries may read alike — a duplicate and its twin —
    // and then either is the same profile in every setting).
    // If a conflict occurs (e.g., a linked profile already has the same canvas dimensions), inform the user and return.
    const auto chosenAt = available.indexOf(chosen);
    if (chosenAt < 0) return;
    const std::string profileId = availableIds[static_cast<std::size_t>(chosenAt)];

    // Do the guarded link inside the undo bracket; only a successful add changes the project (and so
    // records a step). A dimension conflict leaves the project untouched → no undo step + a warning.
    auto& proj = m_workspace.projectItems[m_projectIndex];
    bool linked = false;
    commitEdit(tr("Link canvas profile"), [&]{
        linked = Platemaker::Infrastructure::WorkspaceEditor(m_workspace)
                     .addCanvasProfileToProject(proj, profileId);
        if (linked) {
            refreshCanvasProfilesList();
            emit projectModified();
        }
    }, EditScope::CanvasProfiles);
    if (!linked) {
        QMessageBox::warning(this, tr("Conflict"),
            tr("Cannot assign \"%1\": a linked profile already has the same canvas dimensions.")
                .arg(chosen));
    }
}

void Project::onCanvasProfileDoubleClicked(QListWidgetItem* item)
{
    // Edit the selected canvas profile. Opens the CanvasProfileDialog for editing. 
    // If the user accepts, update the profile in the workspace and refresh the list.
    const QString id = item->data(Qt::UserRole).toString();
    if (id.isEmpty()) return;

    // Find the profile in a copy of the palette by ID (the vectors are private — edit a copy and
    // hand it back through the editor). If not found, return.
    auto wsProfiles = std::vector<CanvasProfile>(
        m_workspace.canvasProfiles().begin(), m_workspace.canvasProfiles().end());
    auto it = std::find_if(wsProfiles.begin(), wsProfiles.end(),
        [&](const CanvasProfile& p){ return p.id == id.toStdString(); });
    if (it == wsProfiles.end()) return;

    // Open the CanvasProfileDialog for editing the selected profile. It hands back the profile it was
    // given with its fields applied, so the id and templates survive — the kept fingerprint lets the
    // Templates dialog still detect a now-outdated template.
    CanvasProfileDialog dlg(this);
    dlg.setProfile(*it);
    dlg.setExistingProfiles(wsProfiles);
    dlg.setSaveCheck([this, &dlg, &wsProfiles](const CanvasProfile& cp) {
        return confirmCanvasPalette(&dlg, m_workspace, withProfile(wsProfiles, cp));
    });
    if (dlg.exec() != QDialog::Accepted) return;
    *it = dlg.profile();

    // Editing a canvas profile changes a *workspace* palette (shared by every project), so it goes on
    // the workspace undo timeline, not this project's.
    commitWorkspaceEdit(tr("Edit canvas profile"), [&]{
        Platemaker::Infrastructure::WorkspaceEditor(m_workspace).replaceCanvasProfiles(std::move(wsProfiles));
        refreshCanvasProfilesList();
        emit projectModified();
    });
}

void Project::addInputPaths(const QStringList& newPaths)
{
    // Skip if no new paths are provided.
    if (newPaths.isEmpty()) return;

    auto& item = m_workspace.projectItems[m_projectIndex];

    // Existing inputs in current display order.
    auto& inputs = item.getInputImages();
    std::vector<const InputFile*> ordered;
    ordered.reserve(inputs.size());
    for (const auto& f : inputs)
        ordered.push_back(&f);
    std::sort(ordered.begin(), ordered.end(),
              [](const InputFile* a, const InputFile* b){ return a->order < b->order; });

    // Dedup set (Windows paths are case-insensitive — normalise to lower-case).
    QSet<QString> seen;
    std::vector<std::string> unionPaths;
    unionPaths.reserve(inputs.size() + static_cast<std::size_t>(newPaths.size()));

    // Helper lambda to push a path into the union list if it hasn't been seen yet. Normalizes the path to lower-case for case-insensitive comparison.
    const auto pushUnique = [&](const QString& absPath) {
        const QString key = absPath.toLower();
        if (seen.contains(key)) return;
        seen.insert(key);
        unionPaths.push_back(absPath.toStdString());
    };

    // Add existing inputs in order, then new paths. This ensures that existing inputs are preserved and new inputs are appended.
    for (const InputFile* f : ordered)
        pushUnique(QString::fromStdString(f->filePath));
    for (const QString& p : newPaths)
        pushUnique(QFileInfo(p).absoluteFilePath());

    // Additive merge: existing kept (status/hash preserved), new appended Pending.
    Platemaker::Infrastructure::ProjectEditor{item}.mergeFileScan(unionPaths);
    populate();
    emit projectModified();
}

void Project::onAddFromDirectory()
{
    auto& item = m_workspace.projectItems[m_projectIndex];

    // Pre-open where the user last scanned: the project's stored inputDirectory (written below on
    // every scan). If it is empty (project never scanned a folder, e.g. built via Add files…), fall
    // back to the folder of an existing input, else the platform default. Saves re-navigating the
    // tree to re-scan the same folder or add a sibling.
    QString startDir = QString::fromStdString(item.inputDirectory);
    if (startDir.isEmpty() && !item.getInputImages().empty())
        startDir = QFileInfo(QString::fromStdString(item.getInputImages().front().filePath)).absolutePath();

    // Prompt the user to select a directory containing input images. If a directory is selected, scan it for image files and add them to the project.
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Input Directory"), startDir);
    if (dir.isEmpty()) return;

    // Store the selected directory in the project's inputDirectory field, so the next scan re-opens
    // here and the CLI can match this project by its directory.
    item.inputDirectory = dir.toStdString();

    // Scan the selected directory for image files with specific extensions and add them to the project.
    const QStringList filters = {"*.jpg","*.jpeg","*.png","*.webp","*.tif","*.tiff"};
    const auto entries = QDir(dir).entryInfoList(filters, QDir::Files, QDir::Name);

    // If no image files are found in the selected directory, inform the user and return.
    QStringList paths;
    paths.reserve(entries.size());
    for (const auto& e : entries)
        paths << e.absoluteFilePath();

    // If no image files were found, addInputPaths() no-ops (and commitEdit records nothing).
    commitEdit(tr("Add from directory"), [&]{ addInputPaths(paths); }, EditScope::InputFiles);
}

namespace {

//! The image types an input can be, for every dialog that picks one — adding and replacing must never
//! disagree about what a page is allowed to be.
[[nodiscard]] QString imageFileFilter()
{
    return QObject::tr("Images (*.jpg *.jpeg *.png *.webp *.tif *.tiff);;All files (*)");
}

} // namespace

void Project::onAddFiles()
{
    // Prompt the user to select one or more input image files. If files are selected, add them to the project.
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Add Input Files"), {}, imageFileFilter());
    if (files.isEmpty()) return;
    addPages(files);
}

void Project::addPages(const QStringList& files)
{
    commitEdit(tr("Add files"), [&]{ addInputPaths(files); }, EditScope::InputFiles);
}

bool Project::reorderPages(const std::vector<std::string>& uids)
{
    bool done = false;
    commitEdit(tr("Reorder inputs"), [&]{
        if (!(done = Platemaker::Infrastructure::ProjectEditor(m_workspace.projectItems[m_projectIndex]).setInputOrder(uids)))
            return;
        populate();
        emit projectModified();
    }, EditScope::InputFiles);
    return done;
}

void Project::flashPages(const QStringList& uids, const QColor& colour, int frameMs)
{
    const auto& pi   = m_workspace.projectItems[m_projectIndex];
    auto*       list = ui->listInputImageTile;
    bool        first = true;
    for (int i = 0; i < list->count(); ++i) {
        QListWidgetItem* item = list->item(i);
        if (!uids.contains(QString::fromStdString(uidForPath(pi, item->data(Qt::UserRole).toString()))))
            continue;
        if (std::exchange(first, false))
            list->scrollToItem(item);
        if (QWidget* tile = list->itemWidget(item))
            Flash::overWidget(tile, colour, frameMs);
    }
}

void Project::onClearInputs()
{
    // Skip if there are no input images to clear.
    auto& item = m_workspace.projectItems[m_projectIndex];
    if (item.getInputImages().empty()) return;

    // Nothing remains: every page goes, and with it every anchor.
    removeInputs({}, tr("Clear Inputs"), tr("Remove all input files from this project?"),
                 tr("Clear inputs"));
}

void Project::onApplySort()
{
    // Sort the input images based on the selected sorting option in the UI. The sorting can be by name, creation date, or modification date.
    const int key = ui->comboBoxSortingOpt->currentData().toInt();

    // Guard: if there are fewer than 2 input images, sorting is not applicable, so return early.
    auto& inputs = m_workspace.projectItems[m_projectIndex].getInputImages();
    if (inputs.size() < 2) return;

    // Create a vector of pointers to the input files for sorting. 
    // This allows us to sort the inputs without modifying the original vector until we finalize the new order.
    std::vector<InputFile*> order;
    order.reserve(inputs.size());
    for (auto& f : inputs)
        order.push_back(&f);

    // Sort the input files based on the selected sorting key. 
    // If sorting by name, use a QCollator for case-insensitive and numeric-aware comparison. 
    // If sorting by creation or modification date, use QFileInfo to retrieve the appropriate timestamps for comparison.
    if (key == SortByName) {
        QCollator collator;
        collator.setNumericMode(true);
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        std::stable_sort(order.begin(), order.end(),
            [&](const InputFile* a, const InputFile* b) {
                return collator.compare(
                    QFileInfo(QString::fromStdString(a->filePath)).fileName(),
                    QFileInfo(QString::fromStdString(b->filePath)).fileName()) < 0;
            });
    } else {
        // Date created (birthTime, fallback to lastModified) or date modified.
        const auto keyTime = [key](const InputFile* f) {
            const QFileInfo fi(QString::fromStdString(f->filePath));
            if (key == SortByModified)
                return fi.lastModified();
            const QDateTime born = fi.birthTime();
            return born.isValid() ? born : fi.lastModified();
        };
        std::stable_sort(order.begin(), order.end(),
            [&](const InputFile* a, const InputFile* b) {
                return keyTime(a) < keyTime(b);
            });
    }

    // Apply the new order (rewrites only the InputFile::order fields) as one undo step. If the inputs
    // were already in this order, commitEdit sees no change and records nothing.
    commitEdit(tr("Sort inputs"), [&]{
        for (int i = 0; i < static_cast<int>(order.size()); ++i)
            order[static_cast<std::size_t>(i)]->order = i;

        populate();
        emit projectModified();
    }, EditScope::InputFiles);
}

void Project::onRowsMoved()
{
    // Drag-and-drop finished: the QListWidget is already in the new visual order. Push that order into
    // the model through ProjectEditor, which rewrites each input's `order` field (the stored vector is
    // never physically moved). Statuses are refreshed at the next sanitize (Refresh / render / reopen).
    auto& pi = m_workspace.projectItems[m_projectIndex];
    std::vector<std::string> orderedUids;
    orderedUids.reserve(static_cast<std::size_t>(ui->listInputImageTile->count()));
    for (int i = 0; i < ui->listInputImageTile->count(); ++i)
        orderedUids.push_back(
            uidForPath(pi, ui->listInputImageTile->item(i)->data(Qt::UserRole).toString()));

    commitEdit(tr("Reorder inputs"), [&]{
        Platemaker::Infrastructure::ProjectEditor(pi).setInputOrder(orderedUids);
        emit projectModified();
    }, EditScope::InputFiles);
}

void Project::onTileMoveUp(const QString& filePath)
{
    // Move one step up via ProjectEditor (rewrites only the `order` field), then repopulate + mark
    // the project modified. A no-op move (already at the top) records no undo step.
    commitEdit(tr("Move input up"), [&]{
        auto& pi = m_workspace.projectItems[m_projectIndex];
        if (Platemaker::Infrastructure::ProjectEditor(pi).moveInput(uidForPath(pi, filePath), -1)) {
            populate();
            emit projectModified();
        }
    }, EditScope::InputFiles);
}

void Project::onTileMoveDown(const QString& filePath)
{
    commitEdit(tr("Move input down"), [&]{
        auto& pi = m_workspace.projectItems[m_projectIndex];
        if (Platemaker::Infrastructure::ProjectEditor(pi).moveInput(uidForPath(pi, filePath), +1)) {
            populate();
            emit projectModified();
        }
    }, EditScope::InputFiles);
}

void Project::onInputContextMenu(const QPoint& pos)
{
    // Right-clicking a tile outside the current selection targets just that tile.
    if (QListWidgetItem* under = ui->listInputImageTile->itemAt(pos);
        under && !under->isSelected()) {
        ui->listInputImageTile->clearSelection();
        under->setSelected(true);
    }

    // Guard: if there are no selected items, return early.
    const auto selected = ui->listInputImageTile->selectedItems();
    if (selected.isEmpty()) return;

    const int n = static_cast<int>(selected.size());

    // Show a context menu with an option to remove the selected input files from the project. 
    //If the user confirms the action, remove the selected files from the project's input images and repopulate the UI.
    QMenu menu(this);
    // Replace first: it is the gesture for "a newer scan of this page", which is what most people
    // reaching for Remove on a single page actually want — and it strands nothing.
    QAction* replaceAction = named(menu.addAction(tr("Replace file…")), "replaceFile");
    replaceAction->setEnabled(n == 1);
    QAction* removeAction = named(menu.addAction(tr("Remove %n file(s) from list", nullptr, n)), "removeFiles");
    const QAction* chosen = menu.exec(ui->listInputImageTile->viewport()->mapToGlobal(pos));
    if (chosen == replaceAction) {
        replaceInput(selected.first()->data(Qt::UserRole).toString());
        return;
    }
    if (chosen != removeAction)
        return;

    // Set of paths to drop.
    QSet<QString> drop;
    for (const QListWidgetItem* it : selected)
        drop.insert(it->data(Qt::UserRole).toString());

    // Rebuild the ordered path list without the dropped files, then merge-scan it
    // (handles removal + marks outputs desynchronised).
    auto& item = m_workspace.projectItems[m_projectIndex];
    auto& inputs = item.getInputImages();
    std::vector<const InputFile*> ordered;
    ordered.reserve(inputs.size());
    for (const auto& f : inputs) ordered.push_back(&f);
    std::sort(ordered.begin(), ordered.end(),
              [](const InputFile* a, const InputFile* b){ return a->order < b->order; });

    // Build a list of remaining file paths after removing the selected ones. This will be used to update the project's input images.
    std::vector<std::string> remaining;
    remaining.reserve(ordered.size());
    for (const InputFile* f : ordered)
        if (!drop.contains(QString::fromStdString(f->filePath)))
            remaining.push_back(f->filePath);

    removeInputs(remaining, tr("Remove Inputs"),
                 tr("Remove %n file(s) from this project?", nullptr, n), tr("Remove inputs"));
}

void Project::removeInputs(const std::vector<std::string>& remainingPaths, const QString& title,
                           const QString& question, const QString& undoText)
{
    const QStringList stranded = objectsOnPagesGone(remainingPaths);
    const QString onDisk = tr("Files on disk are not deleted.");
    bool deleteThem = false;

    if (stranded.isEmpty()) {
        if (QMessageBox::question(this, title, question + QStringLiteral("\n\n") + onDisk)
            != QMessageBox::Yes)
            return;
    } else {
        // Said at the moment that causes it, not an hour later at render time. The render gate still
        // stands behind this — the artist may keep them now and decide later — but the first mention of
        // the problem belongs to the click that made it.
        QMessageBox box(QMessageBox::Warning, title, question, QMessageBox::NoButton, this);
        box.setInformativeText(
            tr("%n object(s) of text and bubbles are anchored to the page(s) being removed.", "",
               stranded.size())
            + QStringLiteral(" ")
            + tr("Kept, they are unanchored: nothing is deleted, a render leaves them out, and each one "
                 "comes back when it is re-anchored to a page.")
            + QStringLiteral("\n\n") + onDisk);
        QPushButton* const keep =
            box.addButton(tr("Remove, keep them"), QMessageBox::AcceptRole);
        const QAbstractButton* drop =
            box.addButton(tr("Remove with the %n object(s)", "", stranded.size()),
                          QMessageBox::DestructiveRole);
        box.setDefaultButton(keep);   // keeping loses nothing; deleting is the one to choose on purpose
        box.addButton(QMessageBox::Cancel);
        box.exec();

        if (box.clickedButton() == drop)
            deleteThem = true;
        else if (box.clickedButton() != keep)
            return;
    }

    removePages(remainingPaths, undoText, deleteThem);
}

QStringList Project::objectsOnPagesGone(const std::vector<std::string>& remainingPaths) const
{
    const auto& item = m_workspace.projectItems[m_projectIndex];
    // Which pages go, by uid — anchors name uids, not files.
    const std::set<std::string> kept(remainingPaths.begin(), remainingPaths.end());
    std::set<std::string> going;
    for (const auto& f : item.getInputImages())
        if (!kept.count(f.filePath))
            going.insert(f.uid);

    QStringList stranded;
    for (const auto& o : item.getStripOverlays())
        if (going.count(o.anchorInputUid))
            stranded << QString::fromStdString(o.uid);
    return stranded;
}

void Project::removePages(const std::vector<std::string>& remainingPaths, const QString& undoText, bool deleteThem)
{
    auto&             item     = m_workspace.projectItems[m_projectIndex];
    const QStringList stranded = objectsOnPagesGone(remainingPaths);
    // One click is one undo step, though underneath it is two scopes: the pages (Project) and the
    // lettering (Lettering). The edits inside this one join it, so a single Ctrl+Z puts back both.
    m_history->edit(undoText, {}, [&] {
        commitEdit(undoText, [&] {
            Platemaker::Infrastructure::ProjectEditor{item}.mergeFileScan(remainingPaths);
            populate();
            emit projectModified();
        }, EditScope::InputFiles);
        if (deleteThem && !stranded.isEmpty())
            deleteOverlays(stranded, tr("Delete %n object(s)", "", stranded.size()));
    });
}

void Project::replaceInput(const QString& currentPath)
{
    auto& item = m_workspace.projectItems[m_projectIndex];
    const auto& inputs = item.getInputImages();
    const auto it = std::find_if(inputs.begin(), inputs.end(), [&](const InputFile& f) {
        return QString::fromStdString(f.filePath) == currentPath;
    });
    if (it == inputs.end())
        return;
    const std::string uid = it->uid;

    const QFileInfo current(currentPath);
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Replace %1").arg(current.fileName()), current.absolutePath(), imageFileFilter());
    if (file.isEmpty() || file == currentPath)
        return;

    // Case-insensitively, the way adding files de-duplicates: on Windows these are the same file, and
    // two pages on one file would be folded into one by the next rescan. The library refuses an exact
    // match too; this is the check that also knows about case.
    const bool taken = std::any_of(inputs.begin(), inputs.end(), [&](const InputFile& f) {
        return f.uid != uid && QString::fromStdString(f.filePath).compare(file, Qt::CaseInsensitive) == 0;
    });
    if (taken) {
        QMessageBox::information(this, tr("Replace File"),
                                 tr("%1 is already a page in this project.").arg(QFileInfo(file).fileName()));
        return;
    }

    // Stored exactly as adding a file stores it, so every path in the project has one form.
    commitEdit(tr("Replace file"), [&] {
        Platemaker::Infrastructure::ProjectEditor{item}.replaceInputFile(uid, file.toStdString());
        populate();
        emit projectModified();
    }, EditScope::InputFiles);
}
