/**
 * \file advisories.cpp
 * \brief The conditions this window can observe, and the status bar that reports them.
 *
 * Every condition here is derived from the workspace, so it is re-evaluated rather than remembered:
 * `raise()` replaces its own entry under a fixed key, and the condition going away is what withdraws
 * it. Nothing has to remember to clear anything, which is the property that keeps a badge from
 * outliving the problem it describes.
 */

#include "mainwindow.hpp"
#include "history.hpp"
#include "ui_mainwindow.h"

#include "advisories.hpp"
#include "advisorybar.hpp"
#include "templatesdialog.hpp"
#include "geometry.hpp"
#include "editor.hpp"
#include "project.hpp"

#include <QFileInfo>
#include <QMessageBox>
#include <QDockWidget>
#include <QUndoGroup>
#include <QWidget>

#include <algorithm>
#include <set>

namespace {

// Key prefixes. One per condition, suffixed with the project's uid — an index would move under the
// advisory the moment a lower-numbered project was removed.
const QString k_unanchoredKey   = QStringLiteral("unanchored/");
const QString k_missingFontsKey = QStringLiteral("missingFonts/");
const QString k_templatesKey    = QStringLiteral("templates/");
const QString k_duplicatesKey   = QStringLiteral("duplicateProfiles/");
const QString k_missingGroupsKey = QStringLiteral("missingGroups/");
const QString k_missingFilesKey = QStringLiteral("missingFiles/");

//! The uids of this project's overlays that have no page under them, in composite order.
[[nodiscard]] QStringList unanchoredUids(const Platemaker::Models::ProjectItem& project)
{
    // Membership, not order: the strip is the input list laid out in `order`, and whether a page is in
    // it does not depend on where in it the page sits.
    std::set<std::string> pages;
    for (const auto& input : project.getInputImages())
        pages.insert(input.uid);

    QStringList out;
    for (const auto& overlay : project.getStripOverlays()) {
        // An empty anchor names no page, so it can never be placed — unanchored by construction rather
        // than by a page going missing, and the artist needs to hear about it the same way.
        if (overlay.anchorInputUid.empty() || !pages.count(overlay.anchorInputUid))
            out << QString::fromStdString(overlay.uid);
    }
    return out;
}

//! The uids of this project's overlays that name a group it does not hold (the render draws them in none), and in
//! @p groups the groups they name.
[[nodiscard]] QStringList inMissingGroups(const Platemaker::Models::ProjectItem& project, QStringList* groups)
{
    QStringList out;
    for (const auto& overlay : project.getStripOverlays()) {
        if (overlay.groupUid.empty() || Platemaker::Models::groupOf(overlay, project.getOverlayGroups()))
            continue;
        out << QString::fromStdString(overlay.uid);
        if (const QString g = QString::fromStdString(overlay.groupUid); !groups->contains(g))
            *groups << g;
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// Raising and withdrawing
// ---------------------------------------------------------------------------

void MainWindow::refreshAdvisoriesFor(int projectIndex)
{
    if (!m_advisories || projectIndex < 0
        || projectIndex >= static_cast<int>(m_workspace.projectItems.size()))
        return;

    const auto& project = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    const QString uid   = QString::fromStdString(project.uid);
    const QString name  = QString::fromStdString(project.name);

    // No advisory for a grade the render would not run: a neutral grade is no grade and any other always runs,
    // so there is no state in between for anyone to be warned about.

    // --- objects with no page under them ------------------------------------
    const QStringList stranded = unanchoredUids(project);
    if (stranded.isEmpty()) {
        m_advisories->clear(k_unanchoredKey + uid);
    } else {
        Advisory a;
        a.level      = Advisory::Level::Error;
        a.text       = tr("%n object(s) unanchored", "", stranded.size());
        a.detail     = tr("%1: %2 of this chapter's objects are anchored to a page that is not in the "
                          "strip, so a render leaves them out. Nothing is deleted — each one comes back "
                          "the moment its page does.").arg(name).arg(stranded.size());
        a.actionText = tr("Show them");
        a.projectUid = uid;
        a.action     = [this, uid, stranded] { showObjects(uid, stranded); };
        a.resolveText = tr("Delete the %n object(s)", "", stranded.size());
        a.resolve     = [this, uid] { deleteUnanchoredObjects(uid); };
        m_advisories->raise(k_unanchoredKey + uid, a);
    }

    // --- objects whose file is gone -----------------------------------------
    // What a render could not make again (restoreMissingOverlays()). The editor draws an object from its
    // composition, so it looks right there: this is the one place the artist hears of it. One turned off, itself
    // or by its group, is in no render and in no danger.
    const Composition::Map compositions = m_overlayCompositions.compositions(uid);
    QStringList            gone;
    QStringList            goneNames;
    bool                   uncovered = false;
    for (const auto& overlay : project.getStripOverlays()) {
        const auto*   group = Platemaker::Models::groupOf(overlay, project.getOverlayGroups());
        const QString asset = QString::fromStdString(overlay.assetPath);
        if (!overlay.enabled || (group && !group->enabled) || asset.isEmpty() || QFileInfo::exists(asset))
            continue;
        const QString object = QString::fromStdString(overlay.uid);
        const auto    rec    = compositions.constFind(object);
        const QString file   = QFileInfo(asset).fileName();
        gone << object;
        goneNames << (rec == compositions.constEnd() || rec->picture
                          ? file : QStringLiteral("%1 — %2").arg(objectLabel(*rec), file));
        uncovered = uncovered || overlay.role == Platemaker::Models::OverlayRole::Censor;
    }
    if (gone.isEmpty()) {
        m_advisories->clear(k_missingFilesKey + uid);
    } else {
        Advisory a;
        a.level  = Advisory::Level::Error;
        a.text   = tr("%n object file(s) missing", "", gone.size());
        a.detail = tr("%1: the files of these objects are missing, so a render leaves the objects out:\n%2\n\n"
                      "Put the files back, or delete the objects and make them again. An object whose font is "
                      "missing gets its file back once the font is added.")
                       .arg(name, goneNames.join(QStringLiteral("\n")));
        if (uncovered)
            a.detail += QStringLiteral("\n\n") + tr("There is a censor among them: what it covers would be shown.");
        a.actionText = tr("Show them");
        a.projectUid = uid;
        a.action     = [this, uid, gone] { showObjects(uid, gone); };
        m_advisories->raise(k_missingFilesKey + uid, a);
    }

    // --- lettering whose font is not installed ------------------------------
    // The render is unaffected — the words are outlines in the file — so this is a warning about editing:
    // until the font is installed, an edit sets the words in a stand-in. The same answer the SVG writer
    // gets (Geometry::fontFallback()), so the badge and the file can never disagree about what is missing.
    QStringList       families;
    const QStringList inStandIns = objectsInStandIns(project, &families);
    if (inStandIns.isEmpty()) {
        m_advisories->clear(k_missingFontsKey + uid);
    } else {
        Advisory a;
        a.level      = Advisory::Level::Warning;
        a.text       = tr("%n font(s) missing", "", families.size());
        a.detail     = tr("%1: %2 — used by %3 of this chapter's objects — not installed on this computer. "
                          "They render as they were last saved. Editing one sets its words in a stand-in "
                          "until the font is installed; the next open after that sets them back in their "
                          "own font.")
                           .arg(name, families.join(QStringLiteral(", ")))
                           .arg(inStandIns.size());
        a.actionText = tr("Show them");
        a.projectUid = uid;
        a.action     = [this, uid, inStandIns] { showObjects(uid, inStandIns); };
        m_advisories->raise(k_missingFontsKey + uid, a);
    }

    // --- objects naming a group the chapter does not have ------------------
    // A file written elsewhere, or edited by hand. The render draws them in no group, and so does the stack: a
    // mask among them now cuts everything below it, and a mute meant for them does not reach them.
    QStringList       missing;
    const QStringList orphans = inMissingGroups(project, &missing);
    if (orphans.isEmpty()) {
        m_advisories->clear(k_missingGroupsKey + uid);
    } else {
        Advisory a;
        a.level      = Advisory::Level::Warning;
        a.text       = tr("%n group(s) missing", "", missing.size());
        a.detail     = tr("%1: %2 of this chapter's objects are in groups the chapter does not have, so they "
                          "render as in no group: a mask among them cuts everything below it.")
                           .arg(name).arg(orphans.size());
        a.actionText = tr("Restore groups…");
        a.projectUid = uid;
        a.action     = [this, uid] { askToRestoreGroups(uid); };
        m_advisories->raise(k_missingGroupsKey + uid, a);
    }

    // --- this chapter's canvas profiles: their templates, and duplicates ----
    // The profiles a page of this chapter can match: its own, or every one when it names none.
    const auto& palette = m_workspace.canvasProfiles();
    std::vector<const Platemaker::Models::CanvasProfile*> profiles;
    for (const auto& cp : palette)
        if (project.canvasProfileIds().empty()
            || std::find(project.canvasProfileIds().begin(), project.canvasProfileIds().end(), cp.id)
                   != project.canvasProfileIds().end())
            profiles.push_back(&cp);

    // A template that was generated and no longer is what its profile asks for. One never generated is
    // not reported — not everybody draws over one.
    QStringList stale;
    if (!m_workspacePath.isEmpty()) {
        const QString dir = QFileInfo(m_workspacePath).absolutePath();
        for (const auto* cp : profiles) {
            const auto state = TemplatesDialog::stateOf(palette, *cp, dir);
            if (state.entry && state.status != TemplatesDialog::TemplateStatus::UpToDate)
                stale << QStringLiteral("%1: %2").arg(QString::fromStdString(cp->name),
                                                      TemplatesDialog::stateText(state));
        }
    }
    if (stale.isEmpty()) {
        m_advisories->clear(k_templatesKey + uid);
    } else {
        Advisory a;
        a.level      = Advisory::Level::Warning;
        a.text       = tr("%n template(s) outdated", "", stale.size());
        a.detail     = tr("%1: templates of its canvas profiles are not what the profiles ask for — a "
                          "drawing started on one would not match. Rendering is unaffected.\n\n%2")
                           .arg(name, stale.join(QStringLiteral("\n")));
        a.actionText = tr("Open templates");
        a.projectUid = uid;
        a.action     = [this] { onManageTemplates(); };
        m_advisories->raise(k_templatesKey + uid, a);
    }

    // A profile identical to another of its name: harmless to a render, confusing in every list.
    QStringList duplicates;
    for (const auto* cp : profiles)
        if (Platemaker::Models::distinguishProfile(palette, *cp).duplicate)
            duplicates << QString::fromStdString(cp->name);
    duplicates.removeDuplicates();
    if (duplicates.isEmpty()) {
        m_advisories->clear(k_duplicatesKey + uid);
    } else {
        Advisory a;
        a.level      = Advisory::Level::Info;
        a.text       = tr("Duplicate canvas profile");
        a.detail     = tr("%1: %2 — two or more profiles with this name are identical in every setting. A "
                          "page matches them the same way, so one is enough; the others only make lists "
                          "harder to read.").arg(name, duplicates.join(QStringLiteral(", ")));
        a.actionText = tr("Manage profiles");
        a.projectUid = uid;
        a.action     = [this] { onManageProfiles(); };
        m_advisories->raise(k_duplicatesKey + uid, a);
    }
    refreshStoryboardAdvisory(projectIndex);
}

QStringList MainWindow::objectsInStandIns(const Platemaker::Models::ProjectItem& project,
                                          QStringList*                         families) const
{
    const Composition::Map compositions = m_overlayCompositions.compositions(QString::fromStdString(project.uid));
    QStringList            out;
    for (const auto& overlay : project.getStripOverlays()) {
        const auto rec = compositions.constFind(QString::fromStdString(overlay.uid));
        if (rec == compositions.constEnd())
            continue;
        bool standsIn = false;
        for (const Words& w : rec->words) {
            if (Geometry::fontFallback(w).isEmpty())
                continue;
            standsIn = true;
            if (families && !families->contains(w.text.family))
                *families << w.text.family;
        }
        if (standsIn)
            out << QString::fromStdString(overlay.uid);
    }
    return out;
}

void MainWindow::refreshAllAdvisories()
{
    for (int i = 0; i < static_cast<int>(m_workspace.projectItems.size()); ++i)
        refreshAdvisoriesFor(i);
}

// ---------------------------------------------------------------------------
// The ways out that travel with them
// ---------------------------------------------------------------------------

void MainWindow::showObjects(const QString& projectUid, const QStringList& uids)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;

    openStripEditorDock(idx);   // raises it when it is already open

    QDockWidget* strip = dockForStripEditor(idx);
    auto* editor = strip ? qobject_cast<StripEdit::Editor*>(strip->widget()) : nullptr;
    if (!editor)
        return;

    // Armed and then fed, the same handshake an undo uses: the objects only exist in the editor once
    // the feed builds them. An object that is not on the strip (unanchored) is not selectable in the
    // scene, so for it what this reaches is its row in the object stack, where it can be acted on.
    editor->selectAfterFeed(uids);
    refreshStripEditor(strip);
}

void MainWindow::deleteUnanchoredObjects(const QString& projectUid)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;
    const QStringList stranded =
        unanchoredUids(m_workspace.projectItems[static_cast<std::size_t>(idx)]);
    if (stranded.isEmpty())
        return;

    // Through the project, so it lands on that chapter's history as one undoable step. The dock is
    // opened because the history's commands act on its widget — and an edit this large should end with
    // the artist looking at the chapter it happened to.
    openProjectDock(idx);
    if (Project* pw = projectWidget(idx))
        pw->deleteOverlays(stranded, tr("Delete %n unanchored object(s)", "", stranded.size()));
}

void MainWindow::askToRestoreGroups(const QString& projectUid)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;
    QStringList       missing;
    const QStringList orphans = inMissingGroups(m_workspace.projectItems[static_cast<std::size_t>(idx)], &missing);
    if (orphans.isEmpty())
        return;

    // Objects in groups that are not there. Asked, not done on open: restoring adds to the file.
    const QString question = tr("There are %n object(s) referencing %1 group(s) this chapter does not have.",
                                "", orphans.size()).arg(missing.size())
                           + QStringLiteral("\n\n") + tr("Do you want to restore the groups?");
    if (QMessageBox::question(this, tr("Missing groups"), question) != QMessageBox::Yes)
        return;

    // Through the project, as one undoable step. Its tab is opened only when it is not: asked from the strip, the
    // artist stays on the strip, where the groups come back.
    if (!projectWidget(idx))
        openProjectDock(idx);
    if (Project* pw = projectWidget(idx))
        pw->restoreMissingGroups(tr("Restore %n group(s)", "", missing.size()));
}

int MainWindow::projectIndexForUid(const QString& projectUid) const
{
    for (int i = 0; i < static_cast<int>(m_workspace.projectItems.size()); ++i)
        if (QString::fromStdString(m_workspace.projectItems[static_cast<std::size_t>(i)].uid)
            == projectUid)
            return i;
    return -1;
}

bool MainWindow::isProjectOpen(int projectIndex) const
{
    // A tab behind another is not hidden — Qt only moves it off screen — so it counts as open, as its tab
    // on screen says it is. The strip and the script are pages of that tab.
    const QDockWidget* dock = dockForProject(projectIndex);
    return dock && !dock->isHidden();
}

int MainWindow::currentProjectIndex() const
{
    // Nothing is done to a project nobody can see: a closed one is never current, however recently raised.
    return isProjectOpen(m_activeProjectIndex) ? m_activeProjectIndex : -1;
}

QString MainWindow::activeProjectUid() const
{
    const int index = currentProjectIndex();
    if (index < 0)
        return {};
    return QString::fromStdString(m_workspace.projectItems[static_cast<std::size_t>(index)].uid);
}

void MainWindow::retargetActiveProject(int preferred)
{
    // Closing a window must not leave "the window raised last" naming a project nobody can see. Another
    // open project takes over; with none, nothing is current.
    m_activeProjectIndex = -1;
    if (isProjectOpen(preferred)) {
        m_activeProjectIndex = preferred;
    } else {
        for (int i = 0; i < static_cast<int>(m_workspace.projectItems.size()); ++i)
            if (isProjectOpen(i)) { m_activeProjectIndex = i; break; }
    }
    // Ctrl+Z follows: the project in front, or with none the workspace — never a project out of sight.
    // A tab brought to the front has claimed it already (Qt shows the new tab before it hides the old
    // one, and a project behind a tab still counts as open), so only the history of the window going
    // away is handed on.
    QUndoStack* leaving = preferred >= 0 ? historyFor(preferred)->stack() : nullptr;
    if (!leaving || m_undoGroup->activeStack() == leaving)
        m_undoGroup->setActiveStack(m_activeProjectIndex >= 0 ? historyFor(m_activeProjectIndex)->stack()
                                                              : m_workspaceHistory->stack());
    refreshProjectActions();
    retargetStatusAdvisories();
}

// ---------------------------------------------------------------------------
// The status bar
// ---------------------------------------------------------------------------

void MainWindow::retargetStatusAdvisories()
{
    // The strip keeps itself in step with the registry; the one thing it cannot work out alone is which
    // chapter it is speaking about. One at a time — a bar showing every open chapter's problems at once
    // would make "3 objects unanchored" a sentence with no subject.
    if (m_statusAdvisories)
        m_statusAdvisories->setProjectUid(activeProjectUid());
}
