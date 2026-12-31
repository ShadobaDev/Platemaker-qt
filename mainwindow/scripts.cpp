// The chapters' manuscripts: read with the workspace, saved with it, carried by Save As, and watched for edits made in
// another program.

#include "mainwindow.hpp"
#include "mcpplaces.hpp"
#include "ui_mainwindow.h"

#include "composition.hpp"
#include "cutting.hpp"
#include "diffview.hpp"
#include "editor.hpp"
#include "scenestore.hpp"
#include "storyboard.hpp"
#include "storyboardpage.hpp"
#include "project.hpp"
#include "retext.hpp"
#include "importdiff.hpp"
#include "objects/document.hpp"
#include "scripteditor.hpp"
#include "history.hpp"

#include <QDockWidget>
#include <QDropEvent>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QToolTip>
#include <QUndoGroup>
#include <QUndoStack>

namespace {

//! How long notifications are gathered before the files are looked at: Drive reports a save late, or twice.
constexpr int k_scriptSettleMs = 500;
constexpr int k_toldLetters = 60;   //!< Of a text a tip names.

//! How far down its page a balloon made by ← for text-box @p text of page-box @p page stands: as far as the text-box
//! is down its page-box.
double levelOf(const ScriptEdit::Editor &editor, int page, int text)
{
    const auto box = editor.pageSpan(page);
    return box.second > 0 ? double(editor.textSpan(page, text).first - box.first) / box.second : 0.0;
}

//! The text of text-box @p at of @p script.
const QString &textAt(const Script::Document &script, const Script::Address &at)
{
    return script.pages[at.page].texts[at.text].text;
}

QByteArray contentsOf(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

//! The script editor in @p dock: the left side of its diff view.
ScriptEdit::Editor* editorOf(const QDockWidget* dock)
{
    const auto* view = dock ? qobject_cast<Diff::View*>(dock->widget()) : nullptr;
    return view ? qobject_cast<ScriptEdit::Editor*>(view->left()) : nullptr;
}

//! Why the import's text-box @p text of page-box @p page cannot go where it was asked: where its order lets it.
QString orderRefusal(const Script::Document& working, const Script::Document& imported, int page, int text)
{
    // A pair's own place does not count: it is the text-box that would move.
    Script::Document          without = working;
    const Script::ImportPair  pair    = Script::compareImport(working, imported).texts.value(page).value(text);
    if (!pair.project.isNull())
        without.pages[pair.project.page].texts.removeAt(pair.project.text);
    const auto [first, last] = Script::landing(without, imported, page, text);
    const QString copy = MainWindow::tr("Copy to… puts a copy anywhere.");
    if (first < 0)
        return MainWindow::tr("The order of the file's texts leaves this one no page-box here.") + QLatin1Char(' ') + copy;
    if (first == last)
        return MainWindow::tr("To keep the file's order, this text can go only onto the script's page-box %1: the "
                              "file's texts before and after it already stand there.").arg(first + 1)
               + QLatin1Char(' ') + copy;
    return MainWindow::tr("To keep the file's order, this text can go only onto the script's page-boxes %1 to %2: "
                          "the file's texts before and after it already stand there.").arg(first + 1).arg(last + 1)
           + QLatin1Char(' ') + copy;
}

//! Whether the import's text-box paired as @p pair is hidden by *Differences only* (@p only): in step.
bool hiddenBy(const Script::ImportPair& pair, bool only)
{
    return only && !pair.textDiffers && !pair.pageDiffers;
}

/**
 * \brief How far down the script's side the imported text-box landing at @p at would stand: below the last text-box
 *        shown above that place in its page-box, or at the page-box's top.
 */
int landingPoint(const ScriptEdit::Editor* script, const Script::ImportComparison& c, const Script::Address& at,
                 bool only)
{
    for (int k = at.text - 1; k >= 0; --k) {
        const Script::Address theirs = c.project[at.page][k];
        if (theirs.isNull() || !hiddenBy(c.texts[theirs.page][theirs.text], only)) {
            const auto [top, height] = script->textSpan(at.page, k);
            return top + height;
        }
    }
    return script->pageSpan(at.page).first;
}

/**
 * \brief An import's two sides laid level (Script::pageRows()): a pair of page-boxes each as tall as the taller, a
 *        page-box alone with room of its height on the other side, where it would land. Within a pair the script
 *        stays as it stands and the file's text-boxes make room: each level with its pair, or with where it would
 *        land (Script::landsAt()), so no two joins cross. A file with no pages (Script::noPages()) pairs across the
 *        whole script: its one page-box stands as tall as the script, beside all of it. @p only: *Differences only*.
 */
void levelImport(ScriptEdit::Editor* script, ScriptEdit::Editor* file, const Script::Document& working,
                 const Script::Document& imported, bool only)
{
    ScriptEdit::Editor::Levels left, right;
    const Script::ImportComparison c     = Script::compareImport(working, imported);
    const bool                     whole = Script::noPages(imported) && !working.pages.isEmpty();
    for (int p = 0; p < imported.pages.size(); ++p) {
        QList<int> targets(imported.pages[p].texts.size(), -1);
        const int  onto = whole ? 0 : c.pages.value(p, -1);   // whole: what the targets are measured from
        for (int t = 0; onto >= 0 && t < targets.size(); ++t) {
            const Script::ImportPair& pair = c.texts[p][t];
            const Script::Address     at =
                pair.project.isNull() ? Script::landsAt(working, imported, p, t) : Script::Address{};
            if (!pair.project.isNull() && (whole || pair.project.page == onto))
                targets[t] = script->textSpan(pair.project.page, pair.project.text).first;
            else if (!at.isNull() && (whole || at.page == onto))
                targets[t] = landingPoint(script, c, at, only);
            if (targets[t] >= 0)
                targets[t] -= script->pageSpan(onto).first;
        }
        right.texts << targets;
    }
    left.pages.resize(working.pages.size());
    right.pages.resize(imported.pages.size());
    left.rooms.resize(working.pages.size() + 1);
    right.rooms.resize(imported.pages.size() + 1);
    if (whole) {   // no rows: nothing stands alone on either side
        const auto [last, height] = script->pageSpan(int(working.pages.size()) - 1);
        right.pages[0]            = last + height - script->pageSpan(0).first;
        script->setLevels(left);
        file->setLevels(right);
        return;
    }
    QList<int> leftRoom, rightRoom;   // the other side's page-boxes alone, above the next page-box of this side
    for (const Script::PageRow& row : Script::pageRows(working, imported)) {
        if (row.project >= 0 && row.imported >= 0)
            left.pages[row.project] = right.pages[row.imported] =
                std::max(script->naturalHeight(row.project), file->naturalHeight(row.imported));
        if (row.project >= 0)
            left.rooms[row.project] = std::exchange(leftRoom, {});
        else
            leftRoom << file->pageSpan(row.imported).second;
        if (row.imported >= 0)
            right.rooms[row.imported] = std::exchange(rightRoom, {});
        else
            rightRoom << script->pageSpan(row.project).second;
    }
    left.rooms.last()  = leftRoom;
    right.rooms.last() = rightRoom;
    script->setLevels(left);
    file->setLevels(right);
}

/**
 * \brief The strip's words no text-box carries, each with where the script shows it: in the page-box bound or lined up
 *        with its page, before the first text-box whose words come after it in reading order. Words whose page has no
 *        page-box are not shown.
 */
QList<std::pair<int, ScriptEdit::Editor::Absent>> absentOf(const Script::Comparison &c, const Script::Strip &strip)
{
    QList<std::pair<int, ScriptEdit::Editor::Absent>> out;
    for (const int w : c.stripOnly) {
        const int page = int(strip.pages.indexOf(strip.words[w].page));
        for (int p = 0; page >= 0 && p < c.pages.size(); ++p) {
            if (c.pages[p].page != page)
                continue;   // shown in a free page-box lined up with it too: its → still makes the page's own
            int before = int(c.texts[p].size());
            for (int t = 0; t < c.texts[p].size(); ++t)
                if (c.texts[p][t].words > w) {
                    before = t;
                    break;
                }
            out.append({w, {p, before, strip.words[w].text}});
            break;
        }
    }
    return out;
}

}  // namespace

/**
 * \brief A project's script, on the project's own history: undoing a reload puts the script back as it was, and an
 *        edit that changes both the strip and the script is one step.
 */
class MainWindow::ScriptScope : public ScopeOf<Script::Document>
{
public:
    ScriptScope(MainWindow& window, const QString& projectUid) : m_window(window), m_uid(projectUid) {}
    [[nodiscard]] QString id() const override { return QLatin1String(History::k_script); }

protected:
    [[nodiscard]] Script::Document state() const override { return m_window.m_scripts.document(m_uid); }
    void install(const Script::Document&, const Script::Document& to, const QVariant&) override
    {
        m_window.m_scripts.setDocument(m_uid, to);
        m_window.setDirty(m_window.isWorkspaceModified());
        m_window.refreshScriptEditor(m_window.dockForScriptEditor(m_window.projectIndexForUid(m_uid)));
    }

private:
    MainWindow& m_window;
    QString     m_uid;
};

/**
 * \brief The script an import's arrows make, on the import's own history: each arrow is undone alone while the diff
 *        is open, and *Apply* hands the result to the project's history as one step.
 */
struct MainWindow::ScriptImport
{
    class Scope : public ScopeOf<Script::Document>
    {
    public:
        Scope(MainWindow& window, const QString& projectUid, ScriptImport& open)
            : m_window(window), m_uid(projectUid), m_open(open)
        {
        }
        [[nodiscard]] QString id() const override { return QLatin1String(History::k_script); }

    protected:
        [[nodiscard]] Script::Document state() const override { return m_open.working; }
        void install(const Script::Document&, const Script::Document& to, const QVariant&) override
        {
            m_open.working = to;
            m_window.refreshScriptEditor(m_window.dockForScriptEditor(m_window.projectIndexForUid(m_uid)));
        }

    private:
        MainWindow&   m_window;
        QString       m_uid;
        ScriptImport& m_open;
    };

    QString          path;       //!< The file, only read.
    Script::Document imported;   //!< What it says.
    Script::Document working;    //!< The project's script as the arrows leave it, following the strip's pages.
    History          history;
    std::unique_ptr<Scope> scope;
};

void MainWindow::attachScript(History* history, const QString& projectUid)
{
    const auto scope = std::make_shared<ScriptScope>(*this, projectUid);
    history->add(scope.get());
    m_scriptScopes.insert(projectUid, scope);
}

QList<Script::Store::Project> MainWindow::scriptProjects() const
{
    QList<Script::Store::Project> out;
    for (int index = 0; index < static_cast<int>(m_workspace.projectItems.size()); ++index) {
        const auto&            p = m_workspace.projectItems[static_cast<std::size_t>(index)];
        Script::Store::Project project{QString::fromStdString(p.uid), QString::fromStdString(p.name), {}, {}};
        project.strip = scriptStripOf(index, &project.files);
        out.append(project);
    }
    return out;
}

void MainWindow::loadScripts()
{
    m_scripts.clear();
    for (const QString& file : m_scripts.load(m_workspacePath, scriptProjects()))
        logAction(LogLevel::Warning, tr("Script could not be read: %1").arg(QDir::toNativeSeparators(file)));
    for (const Script::Store::Project& p : scriptProjects())
        if (const auto [error, line] = m_scripts.error(p.uid); !error.isEmpty())
            warnScriptNotRead(m_scripts.pathOf(m_workspacePath, p.uid), error, line,
                              tr("Its script is empty here until the file is mended, and the file is left as it is."));
    watchScripts();
}

bool MainWindow::saveScripts()
{
    const QStringList failed = m_scripts.save(m_workspacePath, scriptProjects());
    watchScripts();
    if (failed.isEmpty())
        return true;
    QStringList shown;
    for (const QString& file : failed)
        shown << QDir::toNativeSeparators(file);
    QMessageBox::warning(this, tr("Script not saved"),
                         tr("The workspace was saved, but not these scripts:\n%1").arg(shown.join(QLatin1Char('\n'))));
    return false;
}

void MainWindow::watchScripts()
{
    if (!m_scriptWatcher) {
        m_scriptWatcher = new QFileSystemWatcher(this);
        m_scriptSettle  = new QTimer(this);
        m_scriptSettle->setSingleShot(true);
        m_scriptSettle->setInterval(k_scriptSettleMs);
        connect(m_scriptSettle, &QTimer::timeout, this, &MainWindow::checkScriptsOnDisk);
        const auto settle = [this] { m_scriptSettle->start(); };   // each notification restarts the wait
        connect(m_scriptWatcher, &QFileSystemWatcher::fileChanged, this, settle);
        connect(m_scriptWatcher, &QFileSystemWatcher::directoryChanged, this, settle);
    }
    const QStringList watched = m_scriptWatcher->files() + m_scriptWatcher->directories();
    if (!watched.isEmpty())
        m_scriptWatcher->removePaths(watched);
    if (m_workspacePath.isEmpty())
        return;

    // The workspace's folder too: it tells when `scripts/` is made.
    QStringList paths{QFileInfo(m_workspacePath).absolutePath()};
    const QString dir = Script::scriptsDir(m_workspacePath);
    if (QFileInfo::exists(dir))
        paths << dir;
    for (const auto& p : scriptProjects()) {
        const QString file = m_scripts.pathOf(m_workspacePath, p.uid);
        if (!file.isEmpty() && QFileInfo::exists(file))
            paths << file;
    }
    m_scriptWatcher->addPaths(paths);
}

void MainWindow::checkScriptsOnDisk()
{
    if (m_workspacePath.isEmpty())
        return;
    const QString dir = Script::scriptsDir(m_workspacePath);
    for (int index = 0; index < static_cast<int>(m_workspace.projectItems.size()); ++index) {
        const auto&   project = m_workspace.projectItems[static_cast<std::size_t>(index)];
        const QString uid     = QString::fromStdString(project.uid);
        const QString file    = Script::findFile(dir, uid, Script::fileName(QString::fromStdString(project.name), uid));
        if (file.isEmpty())
            continue;   // a file deleted outside: the script stays, and the next save writes it again
        if (const QDockWidget *dock = dockForScriptEditor(index)) {
            const auto *editor = editorOf(dock);
            if ((editor && editor->editing()) || m_scriptImports.contains(uid)) {
                m_scriptSettle->start();   // never under the author's hands: looked at again after the pause
                continue;
            }
        }
        const QByteArray bytes = contentsOf(QDir(dir).filePath(file));

        const auto reload = [&] {
            historyFor(index)->edit(tr("Script changed on disk"), {{History::k_script}},
                                    [&] { m_scripts.reload(uid, file, bytes); });
            refreshScriptEditor(dockForScriptEditor(index));
        };
        if (m_scripts.onDisk(uid, bytes) != Script::Store::OnDisk::Same) {
            if (const Script::Reading reading = Script::read(bytes); !reading.error.isEmpty()) {
                m_scripts.reload(uid, file, bytes);   // known, and the script here kept
                warnScriptNotRead(QDir(dir).filePath(file), reading.error, reading.errorLine,
                                  tr("The script here is kept, and the file is left as it is."));
                continue;
            }
        }
        switch (m_scripts.onDisk(uid, bytes)) {
        case Script::Store::OnDisk::Same:
            break;
        case Script::Store::OnDisk::Reload:
            reload();
            logAction(LogLevel::Info, tr("Script changed on disk, read again: %1").arg(QDir::toNativeSeparators(file)));
            break;
        case Script::Store::OnDisk::Conflict: {
            QMessageBox box(QMessageBox::Question, tr("Script changed on disk"),
                            tr("The script of \"%1\" was changed in another program, and it has changes here that "
                               "are not saved. Which one do you keep?")
                                .arg(QString::fromStdString(project.name)),
                            QMessageBox::NoButton, this);
            box.setInformativeText(tr("The other one is saved beside it as a copy, so nothing is lost."));
            QPushButton* const mine   = box.addButton(tr("Keep the one here"), QMessageBox::AcceptRole);
            QPushButton* const theirs = box.addButton(tr("Take the file"), QMessageBox::DestructiveRole);
            box.setDefaultButton(mine);
            box.exec();
            if (box.clickedButton() == theirs) {
                const QString copy = Script::writeCopy(dir, file, Script::write(m_scripts.document(uid)));
                if (!copy.isEmpty()) {
                    reload();
                } else {
                    QMessageBox::warning(this, tr("Script changed on disk"),
                                         tr("The copy could not be written, so the script here was kept."));
                    m_scripts.acknowledge(uid, bytes);
                }
            } else {
                // The file's version is kept as a copy; what is on disk is now known, so it is not asked again.
                if (Script::writeCopy(dir, file, bytes).isEmpty())
                    logAction(LogLevel::Warning, tr("The changed script could not be copied: %1")
                                                     .arg(QDir::toNativeSeparators(file)));
                m_scripts.acknowledge(uid, bytes);
            }
            break;
        }
        }
    }
    setDirty(isWorkspaceModified());
    watchScripts();
}

Script::Strip MainWindow::scriptStripOf(int projectIndex, QStringList *fileNames, bool words) const
{
    Script::Strip strip;
    if (projectIndex < 0 || projectIndex >= static_cast<int>(m_workspace.projectItems.size()))
        return strip;
    for (const auto &input : m_workspace.projectItems[static_cast<std::size_t>(projectIndex)].inputsInOrder()) {
        strip.pages << QString::fromStdString(input.uid);
        if (fileNames)
            *fileNames << QFileInfo(QString::fromStdString(input.filePath)).fileName();
    }
    // The words only for the strip's diff: the standalone editor compares no text.
    if (words) {
        const auto &project = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
        strip.words = Script::wordsOf(strip.pages, project.getStripOverlays(),
                                      m_overlayCompositions.compositions(QString::fromStdString(project.uid)));
    }
    return strip;
}

QDockWidget *MainWindow::dockForScriptEditor(int modelIndex) const
{
    const QString uid = projectUidAt(modelIndex);
    if (uid.isEmpty())
        return nullptr;
    for (QDockWidget *dock : m_openScriptDocks)
        if (dock->property("projectUid").toString() == uid)
            return dock;
    return nullptr;
}

void MainWindow::refreshScriptEditor(QDockWidget *dock)
{
    auto     *editor = editorOf(dock);
    const int idx    = projectIndexOf(dock);
    if (!editor || idx < 0)
        return;
    if (Diff::View *view = stripDiffOf(idx)) {
        showStripDiff(dock, view);
        return;
    }
    QStringList         files;
    const Script::Strip strip = scriptStripOf(idx, &files);
    const QString       uid   = dock->property("projectUid").toString();
    const auto          open  = m_scriptImports.value(uid);
    editor->setInDiff(open != nullptr);
    if (!open) {
        editor->setLevels({});   // beside no strip and no file: each page-box as tall as its texts, stacked
        Script::Document script = m_scripts.document(uid);
        // Shown as it follows the strip's pages; stored so only when the author edits it, so opening the editor
        // writes no file.
        Script::follow(script, strip);
        editor->setScript(script, strip, files, m_scripts.has(uid));
        editor->setMarks({});   // no diff: nothing marked
        return;
    }
    showScriptImport(dock, *open, strip, files);
}

void MainWindow::openScriptEditorDock(int projectIndex)
{
    if (projectIndex < 0 || projectIndex >= static_cast<int>(m_workspace.projectItems.size()))
        return;
    // Lent to the strip's diff, the editor comes back to its own dock: the comparison ends.
    if (stripDiffOf(projectIndex))
        endStripDiff(projectUidAt(projectIndex));
    if (QDockWidget *existing = dockForScriptEditor(projectIndex)) {
        showView(existing);
        refreshScriptEditor(existing);
        return;
    }
    openProjectDock(projectIndex);   // the tab the script is a page of

    const QString projectUid = projectUidAt(projectIndex);
    auto *dock = new QDockWidget;   // a page of the project's tab: no dock features, no title row
    dock->setWindowTitle(scriptDockTitle(QString::fromStdString(
        m_workspace.projectItems[static_cast<std::size_t>(projectIndex)].name)));
    dock->setProperty("projectUid", projectUid);
    dock->setProperty(McpPlaces::k_placeName, "scriptPage");
    // No object name: restoreState() looks for docks by name among all the window's descendants, and would
    // pull a page out of its project's tab into the dock area, where an older saved layout had it.
    dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    dock->setTitleBarWidget(new QWidget(dock));

    auto *editor = new ScriptEdit::Editor;
    // An edit is one step of the project's history, so Ctrl+Z in either editor undoes it in order; while an
    // import is open, one step of the import's.
    connect(editor, &ScriptEdit::Editor::edited, this,
            [this, projectUid](const Script::Document &script, const QString &undoText) {
        editShownScript(projectUid, undoText, [&](Script::Document &shown) { shown = script; });
    });
    // Beside the strip, an arrow goes either way; on the script's side of an import, it removes a text-box the file
    // does not have.
    connect(editor, &ScriptEdit::Editor::arrowClicked, this, [this, projectUid](int page, int text, bool right) {
        if (stripDiffOf(projectIndexForUid(projectUid))) {
            stripArrow(projectUid, page, text, right);
            return;
        }
        editShownScript(projectUid, tr("Remove a text the file does not have"),
                        [&](Script::Document &shown) { shown.pages[page].texts.removeAt(text); });
    });
    connect(editor, &ScriptEdit::Editor::absentClicked, this,
            [this, projectUid](int absent, bool keepOut) { stripAbsent(projectUid, absent, keepOut); });
    connect(editor, &ScriptEdit::Editor::createRequested, this, [this, projectUid] { createScript(projectUid); });
    connect(editor, &ScriptEdit::Editor::importRequested, this, [this, projectUid] { importScript(projectUid); });
    connect(editor, &ScriptEdit::Editor::exportRequested, this, [this, projectUid] { exportScript(projectUid); });
    connect(editor, &ScriptEdit::Editor::textFocused, this,
            [this, projectUid](int page, int text) { pickOnStrip(projectUid, page, text); });
    // The pointer on a box marks what the gutter joins it to on the strip: words hard to see are found.
    connect(editor, &ScriptEdit::Editor::textHovered, this,
            [this, projectUid](int page, int text) { hoverOnStrip(projectUid, page, text, -1); });
    connect(editor, &ScriptEdit::Editor::absentHovered, this,
            [this, projectUid](int absent) { hoverOnStrip(projectUid, -1, -1, absent); });
    // A text-box of the file dropped onto one of the script's page-boxes.
    connect(editor, &ScriptEdit::Editor::textDropped, this,
            [this, projectUid](int page, int text, int onto, int before) {
                takeFromImport(projectUid, page, text, onto, before);
            });
    connect(editor, &ScriptEdit::Editor::pageDropped, this, [this, projectUid](int page, int onto) { mergeFromImport(projectUid, page, onto); });
    auto *view = new Diff::View(editor, dock);
    connect(view, &Diff::View::allRequested, this, [this, projectUid] {
        const auto open = m_scriptImports.value(projectUid);
        if (!open)
            return;
        // Counted first, so the step says how many.
        Script::Document after   = open->working;
        const int        changed = Script::takeAll(after, open->imported);
        if (changed == 0) {
            QToolTip::showText(QCursor::pos(), tr("Nothing left to take: the script says what the file says, as "
                                                  "far as its order allows."));
            return;
        }
        editShownScript(projectUid, tr("Take all from the file (%n texts)", nullptr, changed),
                        [&](Script::Document &shown) { shown = after; });
    });
    connect(view, &Diff::View::sidesChanged, this,
            [this, dock] { refreshScriptEditor(dock); });
    connect(view, &Diff::View::applyRequested, this, [this, projectUid] { closeScriptImport(projectUid, true); });
    connect(view, &Diff::View::cancelRequested, this, [this, projectUid] { closeScriptImport(projectUid, false); });
    dock->setWidget(view);

    // Looking at a script is looking at its chapter: its history is the one Ctrl+Z targets.
    connect(dock, &QDockWidget::visibilityChanged, this, [this, dock](bool visible) {
        const int idx = projectIndexOf(dock);
        if (!visible) {
            if (idx == m_activeProjectIndex)
                retargetActiveProject(idx);
            return;
        }
        if (idx < 0 || idx >= int(m_workspace.projectItems.size()))
            return;
        m_undoGroup->setActiveStack(scriptUndoStack(idx));
        m_activeProjectIndex = idx;
        refreshProjectActions();
        retargetStatusAdvisories();
    });

    projectWidget(projectIndex)->addView(dock, tr("Script"));
    m_openScriptDocks.append(dock);
    refreshScriptEditor(dock);
    showView(dock);
}

void MainWindow::createScript(const QString &projectUid)
{
    // Only when the author asks, as one undoable step. Written ahead of the art, it starts on a page-box bound to no page.
    Script::Document script;
    if (scriptStripOf(projectIndexForUid(projectUid)).pages.isEmpty())
        Storyboard::addPanel(script, -1);
    replaceScript(projectUid, script, tr("Create script"));
}

void MainWindow::addStoryboardPage(Project *project, const QString &projectUid)
{
    if (!m_scenes)
        m_scenes = new SceneStore(this);
    auto *storyboard = new StoryboardPage(m_scenes);
    project->setStoryboardPage(storyboard);
    const auto refresh = [this, projectUid] {
        refreshStoryboard(projectIndexForUid(projectUid));
        refreshStoryboardAdvisory(projectIndexForUid(projectUid));
    };
    connect(storyboard, &StoryboardPage::shown, this, refresh);
    connect(storyboard, &StoryboardPage::createRequested, this, [this, projectUid] { createScript(projectUid); });
    connect(storyboard, &StoryboardPage::edited, this, [this, projectUid](const Script::Document &script, const QString &undoText) {
        editShownScript(projectUid, undoText, [&](Script::Document &shown) { shown = script; });
        // The Script page's editor holds a script of its own: given this one before it can say the old one.
        refreshScriptEditor(dockForScriptEditor(projectIndexForUid(projectUid)));
        refreshStoryboard(projectIndexForUid(projectUid));
    });
    // Every change of a script is a step of the project's history, done or undone, wherever it was made.
    connect(historyFor(projectIndexForUid(projectUid)), &History::changed, storyboard, refresh,
            Qt::QueuedConnection);   // after the edit: showing it may say what was typed, an edit of its own
    connect(this, &MainWindow::workspaceChanged, storyboard, refresh);   // a canvas profile gives the drawing's width
    connect(m_scenes, &SceneStore::filesChanged, storyboard, refresh);   // a page's file is made from its scenes too
    connect(storyboard, &StoryboardPage::filesRequested, this, [this, projectUid](const QList<int> &pages, bool apart) { makePageFiles(projectUid, pages, apart); });
    connect(storyboard, &StoryboardPage::sceneRequested, this, [this, storyboard](int panel) { addScene(storyboard, panel); });
    connect(storyboard, &StoryboardPage::markRequested, this, [this](const QString &file, const QString &thing, Storyboard::Mark mark, bool is) {
        if (!canWriteWorkspace())
            return;
        if (const QString problem = m_scenes->setMark(file, thing, mark, is); !problem.isEmpty())
            QMessageBox::warning(this, mark == Storyboard::Mark::Light ? tr("Light source") : tr("Character"), problem);
    });
    connect(storyboard, &StoryboardPage::folderRequested, this, [this, projectUid] { openPageFiles(projectUid); });
}

void MainWindow::refreshStoryboard(int projectIndex)
{
    const Project *project = projectWidget(projectIndex);
    auto          *storyboard = project ? project->findChild<StoryboardPage *>() : nullptr;
    if (!storyboard || !storyboard->isVisible())
        return;
    const QString       uid = projectUidAt(projectIndex);
    QStringList         files;
    const Script::Strip strip  = storyboardStripOf(projectIndex, &files);
    Script::Document    script = m_scripts.document(uid);
    Script::follow(script, strip);   // as the Script page shows it
    // While an import is reviewed the script is not the author's to change here: an edit would be the import's.
    const bool reviewed = m_scriptImports.contains(uid);
    storyboard->setEnabled(!reviewed);
    storyboard->setToolTip(reviewed ? tr("Apply or cancel the script's import first.") : QString());
    const auto [usual, canvases] = canvasesOf(projectIndex);
    m_scenes->setFolder(scenesFolder());
    storyboard->setScript(script, strip, files, m_scripts.has(uid), usual, canvases, pageFilesOf(projectIndex, script));
    const auto &item = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    storyboard->setPictures(item.inputsInOrder(), m_workspace.canvasProfiles(), item.canvasProfileIds());
}

Storyboard::Shape MainWindow::shapeOfCanvas(const Platemaker::Models::CanvasProfile &p)
{
    const auto &m = p.margins;
    return {p.canvasSize.width - m.left - m.right, p.canvasSize.height - m.top - m.bottom, m.top, m.right, m.bottom, m.left, int(std::lround(p.dpi))};
}

std::pair<Storyboard::Shape, QList<Storyboard::Canvas>> MainWindow::canvasesOf(int projectIndex) const
{
    using Platemaker::Models::CanvasProfile;
    Storyboard::Shape         usual;   // the project's first profile, or what a new chapter is usually drawn on
    QList<Storyboard::Canvas> canvases;
    const auto &project = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)].canvasProfileIds();
    std::size_t first   = project.size();
    for (const CanvasProfile &p : m_workspace.canvasProfiles()) {
        const Storyboard::Shape shape = shapeOfCanvas(p);
        if (shape.width <= 0 || shape.height <= 0)
            continue;
        canvases.append({QString::fromStdString(p.name), shape});
        const auto at = static_cast<std::size_t>(std::find(project.begin(), project.end(), p.id) - project.begin());
        if (at < first) {
            first = at;
            usual = shape;
        }
    }
    return {usual, canvases};
}

void MainWindow::replaceScript(const QString &projectUid, Script::Document script, const QString &undoText)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;   // the project was removed
    Script::follow(script, scriptStripOf(idx));
    historyFor(idx)->edit(undoText, {{History::k_script}}, [&] { m_scripts.setDocument(projectUid, script); });
    setDirty(isWorkspaceModified());
    refreshScriptEditor(dockForScriptEditor(idx));
}

void MainWindow::showScriptChange(int projectIndex, const QList<std::pair<int, int>> &texts, const QColor &colour,
                                  int frameMs)
{
    if (stripDiffOf(projectIndex))   // the script stands beside the strip: it stays there
        showView(dockForStripEditor(projectIndex));
    else
        openScriptEditorDock(projectIndex);
    if (auto *editor = editorOf(dockForScriptEditor(projectIndex)))
        editor->flash(texts, colour, frameMs);
}

void MainWindow::showStoryboardChange(int projectIndex, const QList<int> &panels, const QList<std::pair<int, int>> &texts,
                                      const QColor &colour, int frameMs)
{
    openProjectDock(projectIndex);
    Project *const project = projectWidget(projectIndex);
    project->showOwnPage(QLatin1StringView(Project::k_storyboardPage));
    refreshStoryboard(projectIndex);   // it may have been in front already, with the script as it was
    if (auto *storyboard = project->findChild<StoryboardPage *>())
        storyboard->flash(panels, texts, colour, frameMs);
}

void MainWindow::importScript(const QString &projectUid)
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Script"), defaultDialogDir(),
                                                      tr("Platemaker scripts (*.pmscript.xml);;XML files (*.xml);;All files (*)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Import Script"),
                             tr("The file could not be read:\n%1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    const Script::Reading reading = Script::read(file.readAll());
    if (!reading.error.isEmpty()) {
        warnScriptNotRead(path, reading.error, reading.errorLine, tr("Nothing was imported."));
        return;
    }

    openScriptImport(projectUid, path, reading.document);   // even into an empty script: nothing lands unasked
    logAction(LogLevel::Info, tr("Script imported: %1").arg(QDir::toNativeSeparators(path)));

    // What else the file has wrong is read all the same, and told with its line.
    const QStringList told = scriptProblems(reading.problems);
    if (!told.isEmpty()) {
        QMessageBox box(QMessageBox::Information, tr("Import Script"),
                        tr("The script was imported. Some lines of the file may not say what was meant."),
                        QMessageBox::Ok, this);
        box.setDetailedText(told.join(QLatin1Char('\n')));
        box.exec();
    }
}

QStringList MainWindow::scriptProblems(const QList<Script::Problem> &problems)
{
    using Kind = Script::Problem::Kind;
    QStringList told;
    for (const Script::Problem &p : problems) {
        QString what;
        switch (p.kind) {
        case Kind::Unknown: what = tr("something a script file does not have there: left out"); break;
        case Kind::DuplicateId: what = tr("an id another text has already: this text is the script's own"); break;
        case Kind::DuplicatePageId: what = tr("an id another page has already: this page is free"); break;
        case Kind::NotAMeasure: what = tr("a measure not written as the format has it (30%; a page-size 1600x7680): left out"); break;
        case Kind::NotAnId: what = tr("an id that is not a number in hex: this text is the script's own"); break;
        }
        told << tr("Line %1: %2").arg(p.line).arg(what);
    }
    return told;
}

void MainWindow::warnScriptNotRead(const QString &path, const QString &error, int line, const QString &consequence)
{
    const QString file = QDir::toNativeSeparators(path);
    logAction(LogLevel::Warning, tr("Not a script file Platemaker can read, at line %1: %2 (%3)").arg(line).arg(error, file));
    QMessageBox::warning(this, tr("Script not read"),
                         tr("%1 is not a script file Platemaker can read. %2 The line and the reason are in the "
                            "Action panel.").arg(file, consequence));
}

void MainWindow::exportScript(const QString &projectUid)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;
    const QString name = QString::fromStdString(m_workspace.projectItems[static_cast<std::size_t>(idx)].name);
    const QString path = QFileDialog::getSaveFileName(this, tr("Export a Copy of the Script"),
                                                      QDir(defaultDialogDir()).filePath(Script::exportName(name)),
                                                      tr("Platemaker scripts (*.pmscript.xml)"));
    if (path.isEmpty())
        return;

    QStringList         files;
    const Script::Strip strip  = scriptStripOf(idx, &files);
    Script::Document    script = m_scripts.document(projectUid);
    Script::follow(script, strip);
    const QByteArray bytes = Script::write(Script::labelled(script, strip, name, files));
    QSaveFile        out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
        QMessageBox::warning(this, tr("Export a Copy of the Script"),
                             tr("The copy could not be written:\n%1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    logAction(LogLevel::Info, tr("Script copy written: %1").arg(QDir::toNativeSeparators(path)));
}

void MainWindow::openScriptImport(const QString &projectUid, const QString &path, const Script::Document &imported)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;
    closeScriptImport(projectUid, false);
    auto open      = std::make_shared<ScriptImport>();
    open->path     = path;
    open->imported = imported;
    open->working  = m_scripts.document(projectUid);
    Script::follow(open->working, scriptStripOf(idx));
    open->scope = std::make_unique<ScriptImport::Scope>(*this, projectUid, *open);
    open->history.add(open->scope.get());
    m_scriptImports.insert(projectUid, open);
    m_undoGroup->addStack(open->history.stack());

    openScriptEditorDock(idx);   // shows it, and builds the diff
    if (QDockWidget *dock = dockForScriptEditor(idx); dock && dock->isVisible())
        m_undoGroup->setActiveStack(open->history.stack());
}

void MainWindow::closeScriptImport(const QString &projectUid, bool apply)
{
    const auto open = m_scriptImports.take(projectUid);
    if (!open)
        return;
    const bool active = m_undoGroup->activeStack() == open->history.stack();
    m_undoGroup->removeStack(open->history.stack());
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;
    if (apply) {
        historyFor(idx)->edit(tr("Import script"), {{History::k_script}},
                              [&] { m_scripts.setDocument(projectUid, open->working); });
        setDirty(isWorkspaceModified());
    }
    QDockWidget *dock = dockForScriptEditor(idx);
    if (auto *view = dock ? qobject_cast<Diff::View *>(dock->widget()) : nullptr)
        delete view->close();   // the file's side is the import's alone
    if (active)
        m_undoGroup->setActiveStack(historyFor(idx)->stack());
    refreshScriptEditor(dock);
}

QUndoStack *MainWindow::scriptUndoStack(int projectIndex)
{
    const auto open = m_scriptImports.value(projectUidAt(projectIndex));
    return open ? open->history.stack() : historyFor(projectIndex)->stack();
}

void MainWindow::editShownScript(const QString &projectUid, const QString &undoText,
                                 const std::function<void(Script::Document &)> &change)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;   // the project was removed: nothing left to edit
    if (const auto open = m_scriptImports.value(projectUid)) {
        open->history.edit(undoText, {{History::k_script}}, [&] {
            change(open->working);
            Script::follow(open->working, scriptStripOf(idx));
        });
        refreshScriptEditor(dockForScriptEditor(idx));
        return;
    }
    historyFor(idx)->edit(undoText, {{History::k_script}}, [&] {
        Script::Document script = m_scripts.document(projectUid);
        change(script);
        m_scripts.setDocument(projectUid, script);
    });
    setDirty(isWorkspaceModified());
    if (stripDiffOf(idx))   // beside the strip, its states follow the edit
        refreshScriptEditor(dockForScriptEditor(idx));
}

void MainWindow::takeFromImport(const QString &projectUid, int page, int text, int onto, int before)
{
    const auto open = m_scriptImports.value(projectUid);
    if (!open)
        return;
    if (text < 0) {   // a page-box only in the file, whole: its texts follow it
        editShownScript(projectUid, tr("Take a page from the file"), [&](Script::Document &shown) {
            Script::takePage(shown, open->imported, page, onto);
        });
        return;
    }
    const QString refusal = orderRefusal(open->working, open->imported, page, text);
    bool          done    = false;
    editShownScript(projectUid, tr("Take a text from the file"), [&](Script::Document &shown) {
        done = onto < 0 ? Script::take(shown, open->imported, page, text)
                        : Script::takeOnto(shown, open->imported, page, text, onto, before);
    });
    // An arrow may give a pair its text and still not move it: its page refused, as a drop is.
    const bool stillElsewhere =
        Script::compareImport(open->working, open->imported).texts.value(page).value(text).pageDiffers;
    if (!done || (onto < 0 && stillElsewhere))
        QToolTip::showText(QCursor::pos(), refusal);
}

void MainWindow::mergeFromImport(const QString &projectUid, int page, int onto)
{
    const auto open = m_scriptImports.value(projectUid);
    if (!open)
        return;
    Script::Document merged = open->working;
    if (const int text = Script::mergePage(merged, open->imported, page, onto); text >= 0) {
        QString said = open->imported.pages[page].texts[text].text.section(QLatin1Char('\n'), 0, 0);
        if (said.size() > k_toldLetters)
            said = said.left(k_toldLetters) + QChar(0x2026);
        QToolTip::showText(QCursor::pos(), tr("The page cannot go there: to keep the file's order, \"%1\" must stand elsewhere, as texts before or after it "
                                              "already do. Nothing was changed.").arg(said));
        return;
    }
    editShownScript(projectUid, tr("Merge a page from the file"), [&](Script::Document &shown) { shown = merged; });
}

void MainWindow::showScriptImport(QDockWidget *dock, const ScriptImport &open, const Script::Strip &strip,
                                  const QStringList &files)
{
    auto *view   = qobject_cast<Diff::View *>(dock->widget());
    auto *editor = editorOf(dock);
    const QString uid = dock->property("projectUid").toString();

    // The file's side: read only, its arrows take what it says into the script.
    auto      *file = view->isOpen() ? qobject_cast<ScriptEdit::Editor *>(view->right()) : nullptr;
    const bool made = !file;
    if (!file) {
        file = new ScriptEdit::Editor;
        file->setReadOnly(true);
        file->setInDiff(true);   // its page-boxes meet the gutter
        connect(file, &ScriptEdit::Editor::arrowClicked, this,
                [this, uid](int page, int text) { takeFromImport(uid, page, text, -1); });
        // Copy to…: a copy of the text, outside the file's order, onto the page-box chosen.
        connect(file, &ScriptEdit::Editor::copyRequested, this, [this, uid, editor](int page, int text) {
            const auto open = m_scriptImports.value(uid);
            if (!open)
                return;
            QMenu menu;
            menu.addSection(tr("Copy onto the script's page-box"));
            for (int p = 0; p < open->working.pages.size(); ++p)
                menu.addAction(editor->pageTitle(p))->setData(p);
            const QAction *chosen = menu.exec(QCursor::pos());
            if (!chosen)
                return;
            const int onto = chosen->data().toInt();
            editShownScript(uid, tr("Copy a text from the file"), [&](Script::Document &shown) {
                Script::copyOnto(shown, open->imported, page, text, onto);
            });
        });
        connect(file, &ScriptEdit::Editor::mergeRequested, this, [this, uid, editor](int page) {
            const auto open = m_scriptImports.value(uid);
            if (!open)
                return;
            QMenu menu;
            menu.addSection(tr("Merge into the script's page"));
            for (int p = 0; p < open->working.pages.size(); ++p)
                menu.addAction(editor->pageTitle(p))->setData(p);
            if (const QAction *chosen = menu.exec(QCursor::pos()))
                mergeFromImport(uid, page, chosen->data().toInt());
        });
        // Asked at each scroll, so the pairs follow every edit and every resize of either side.
        auto pairs = [this, uid, editor, file] {
            QList<Diff::PagePair> out;
            const auto            open = m_scriptImports.value(uid);
            if (!open)
                return out;
            const Script::ImportComparison c = Script::compareImport(open->working, open->imported);
            for (int i = 0; i < c.pages.size(); ++i) {
                if (c.pages[i] < 0)
                    continue;
                const auto [leftTop, leftHeight]   = editor->pageSpan(c.pages[i]);
                const auto [rightTop, rightHeight] = file->pageSpan(i);
                out.append({leftTop, leftHeight, rightTop, rightHeight});
            }
            return out;
        };
        // A difference gone to is framed on its side, nothing on the other.
        const auto picks = [](ScriptEdit::Editor *side, ScriptEdit::Editor *other, int p, int t) {
            return [side, other, p, t] {
                other->setSelected({});
                side->setSelected({{p, t}});
            };
        };
        // What differs, where it stands: the file's texts with an arrow, and the texts only the script has.
        auto differences = [this, uid, editor, file, picks] {
            QList<Diff::Stop> out;
            const auto        open = m_scriptImports.value(uid);
            if (!open)
                return out;
            const Script::ImportComparison c = Script::compareImport(open->working, open->imported);
            for (int p = 0; p < c.texts.size(); ++p)
                for (int t = 0; t < c.texts[p].size(); ++t) {
                    const Script::ImportPair &pair = c.texts[p][t];
                    if (pair.project.isNull() || pair.textDiffers || pair.pageDiffers)
                        out.append({false, file->textSpan(p, t).first, picks(file, editor, p, t),
                                    [file, p, t](bool right) { file->pressArrow(p, t, right); }});
                }
            for (int p = 0; p < c.project.size(); ++p)
                for (int t = 0; t < c.project[p].size(); ++t)
                    if (c.project[p][t].isNull())
                        out.append({true, editor->textSpan(p, t).first, picks(editor, file, p, t),
                                    [editor, p, t](bool right) { editor->pressArrow(p, t, right); }});
            return out;
        };
        // Each text joined to its pair. One only the script has points below the pair of the last text above it (on
        // the paired page, if its page has one; else the page's top); one only the file has, where ← puts it.
        auto links = [this, uid, editor, file, view] {
            using Link = Diff::View::Link;
            QList<Link> out;
            const auto  open = m_scriptImports.value(uid);
            if (!open)
                return out;
            const Script::ImportComparison c = Script::compareImport(open->working, open->imported);
            const auto bottom = [](std::pair<int, int> span) { return span.first + span.second; };
            // In step and hidden by Differences only: not drawn, and not a place to point at.
            const auto hidden = [&](const Script::ImportPair &pair) { return hiddenBy(pair, view->differencesOnly()); };
            for (int p = 0; p < c.texts.size(); ++p) {
                const int before = Script::pageLandsAt(open->working, open->imported, p), fills = Script::pageFills(open->working, open->imported, p);
                for (int t = 0; t < c.texts[p].size(); ++t) {
                    const Script::ImportPair &pair  = c.texts[p][t];
                    const auto [rightTop, rightHeight] = file->textSpan(p, t);
                    if (pair.project.isNull()) {
                        const Script::Address at = Script::landsAt(open->working, open->imported, p, t);
                        if (!at.isNull())
                            out.append({{landingPoint(editor, c, at, view->differencesOnly()), 0, rightTop, rightHeight},
                                        Link::State::Offered});
                        else if (fills >= 0)   // an empty page ← fills
                            out.append({{editor->pageSpan(fills).first, 0, rightTop, rightHeight}, Link::State::Offered});
                        // Its page-box only in the file: where ← on its header puts the page, after the page-box
                        // before it (or at the top).
                        else if (before >= 0)
                            out.append({{before > 0 ? bottom(editor->pageSpan(before - 1)) : 0, 0, rightTop, rightHeight},
                                        Link::State::Offered});
                        continue;
                    }
                    if (hidden(pair))
                        continue;
                    const auto left = editor->textSpan(pair.project.page, pair.project.text);
                    out.append({{left.first, left.second, rightTop, rightHeight},
                                pair.pageDiffers   ? Link::State::Moved
                                : pair.textDiffers ? Link::State::Differs
                                                   : Link::State::Same});
                }
            }
            for (int p = 0; p < c.project.size(); ++p) {
                const int filePage  = int(c.pages.indexOf(p));
                int       rightPoint = filePage >= 0 ? file->pageSpan(filePage).first : -1;
                for (int t = 0; t < c.project[p].size(); ++t) {
                    const Script::Address &pair = c.project[p][t];
                    if (!pair.isNull()) {
                        if ((filePage < 0 || pair.page == filePage) && !hidden(c.texts[pair.page][pair.text]))
                            rightPoint = bottom(file->textSpan(pair.page, pair.text));
                        continue;
                    }
                    const auto [leftTop, leftHeight] = editor->textSpan(p, t);
                    if (rightPoint >= 0)
                        out.append({{leftTop, leftHeight, rightPoint, 0}, Link::State::Alone});
                }
            }
            return out;
        };
        const Diff::View::Labels labels{
            tr("All from %1").arg(QFileInfo(open.path).fileName()), QString(),
            tr("Take what you want from the file with ←, or drag it onto a page-box, a whole page too, then Apply. Cancel "
               "leaves the script as it was.")};
        view->open({file, editor->scrollArea(), file->scrollArea(), pairs, differences, links}, labels);
    }

    // The script first: taking it says what was typed, which may change it; the marks are then of what is shown.
    editor->setDifferencesOnly(view->differencesOnly());
    file->setDifferencesOnly(view->differencesOnly());
    editor->setScript(open.working, strip, files, true);
    file->setScript(open.imported, Script::Strip{}, {}, true);

    const Script::ImportComparison c = Script::compareImport(open.working, open.imported);
    const auto differences = [](const Script::ImportPair& pair) {
        QStringList out;
        if (pair.textDiffers)
            out << tr("text differs");
        if (pair.pageDiffers)
            out << tr("page differs");
        return out.join(QStringLiteral(", "));
    };

    QList<QList<ScriptEdit::Editor::Mark>> fileMarks;
    QList<ScriptEdit::Editor::Header>      fileHeaders;
    for (int p = 0; p < c.texts.size(); ++p) {
        // Only in the file: ← takes the page-box whole; its texts have no ← of their own, but a text dragged onto one
        // of the script's page-boxes merges the two, which then pair by it.
        Script::Document probe  = open.working;
        const bool       placed = Script::takePage(probe, open.imported, p);
        const int        fills  = Script::pageFills(open.working, open.imported, p);
        ScriptEdit::Editor::Header header{
            Script::noPages(open.imported) ? tr("The file has no pages: its texts pair across the script")
            : c.pages[p] >= 0 ? tr("File page %1, beside the script's page-box %2").arg(p + 1).arg(c.pages[p] + 1)
            : fills >= 0      ? tr("File page %1, for the script's page-box %2, which is empty").arg(p + 1).arg(fills + 1)
                              : tr("File page %1, with no page-box of the script beside it").arg(p + 1)};
        if (placed)
            header.mark = {tr("only in the file"),
                           fills >= 0 ? tr("Take the whole page into the script's page-box %1, which is empty").arg(fills + 1)
                                      : tr("Take the whole page into the script, after the page the file's previous page is "
                                           "beside, or at the end"),
                           {}, true};
        fileHeaders << header;
        QList<ScriptEdit::Editor::Mark> row;
        for (const Script::ImportPair &pair : c.texts[p]) {
            if (pair.project.isNull() && placed)
                row.append({tr("only in the file, with its page"), {}, {}, true});
            else if (pair.project.isNull())
                row.append({tr("only in the file"), tr("Take it into the script"), {}, true});
            else if (pair.textDiffers || pair.pageDiffers)
                row.append({differences(pair), tr("Take what the file says")});
            else
                row.append(ScriptEdit::Editor::Mark{});
        }
        fileMarks << row;
    }

    QList<QList<ScriptEdit::Editor::Mark>> scriptMarks;
    for (const QList<Script::Address> &page : c.project) {
        QList<ScriptEdit::Editor::Mark> row;
        for (const Script::Address &pair : page) {
            if (pair.isNull())
                row.append({tr("only in the script"), tr("Remove it: the file does not have it")});
            else
                row.append({differences(c.texts[pair.page][pair.text]), {}});
        }
        scriptMarks << row;
    }

    editor->setMarks(scriptMarks);
    file->setMarks(fileMarks, fileHeaders);
    view->refresh();   // a pair's state may change with no side growing

    // Laid level once laid out, after every change shown (texts hidden may leave the heights the levels hold, and
    // the scroll range with them), and whenever either side changes height: a text typed, or a width changed. Not
    // scrolled together, each side stands as its texts make it, so any page can be scrolled beside any other.
    const auto level = [this, uid, editor, file, view] {
        const auto open = m_scriptImports.value(uid);
        if (open && view->scrollsTogether())
            levelImport(editor, file, open->working, open->imported, view->differencesOnly());
        else if (open) {
            editor->setLevels({});
            file->setLevels({});
        }
    };
    if (made)
        for (const ScriptEdit::Editor *side : {editor, file}) {
            connect(side->scrollArea()->verticalScrollBar(), &QScrollBar::rangeChanged, file, level);
            // The gutter follows every layout, not only a scroll or a new height.
            connect(side, &ScriptEdit::Editor::laidOut, view, &Diff::View::refresh, Qt::UniqueConnection);
        }
    QTimer::singleShot(0, file, level);
}

Diff::View *MainWindow::stripDiffOf(int projectIndex) const
{
    const QDockWidget *dock  = dockForStripEditor(projectIndex);
    const auto        *strip = dock ? qobject_cast<StripEdit::Editor *>(dock->widget()) : nullptr;
    return strip && strip->diff()->isOpen() ? strip->diff() : nullptr;
}

void MainWindow::compareWithScript(const QString &projectUid, bool on)
{
    const int    idx       = projectIndexForUid(projectUid);
    QDockWidget *stripDock = dockForStripEditor(idx);
    auto        *strip     = stripDock ? qobject_cast<StripEdit::Editor *>(stripDock->widget()) : nullptr;
    if (!strip)
        return;
    if (!on) {
        endStripDiff(projectUid);
        refreshScriptEditor(dockForScriptEditor(idx));
        return;
    }
    if (strip->diff()->isOpen())
        return;
    if (m_scriptImports.contains(projectUid)) {
        QToolTip::showText(QCursor::pos(), tr("Apply or cancel the script's import first."));
        strip->setComparing(false);
        return;
    }
    if (!dockForScriptEditor(idx))
        openScriptEditorDock(idx);   // the script's editor, made once
    QDockWidget *scriptDock = dockForScriptEditor(idx);
    auto        *editor     = editorOf(scriptDock);
    hideView(scriptDock);   // its editor is lent to the strip
    showView(stripDock);

    // The gutter follows every layout of the script's side, not only a scroll or a new height.
    connect(editor, &ScriptEdit::Editor::laidOut, strip->diff(), &Diff::View::refresh, Qt::UniqueConnection);

    // Dragged from the script onto a strip page: a free page-box is bound there, as its menu's Bind to page; a
    // text-box ← would make a balloon for, onto that page only, is made a balloon where it is dropped, or said in the
    // bubble held under it until it lit.
    using Takes = StripEdit::Editor::DropTakes;
    strip->setPageDrop([this, projectUid, editor](const QDropEvent &drag, const StripEdit::Editor::DropAt &at) {
        const auto [box, text] = ScriptEdit::Editor::draggedBox(drag.mimeData());
        if (drag.source() != editor || box < 0)
            return Takes::Nothing;
        const Takes kind = text < 0 ? Takes::Page : Takes::Bubble;
        if (at.pageUid.isEmpty())
            return kind;   // wanted: a page under it may take it
        const Script::Strip shownStrip = scriptStripOf(projectIndexForUid(projectUid), nullptr, true);
        Script::Document    shown      = m_scripts.document(projectUid);
        Script::follow(shown, shownStrip);   // the page-boxes as the editor shows them
        if (text < 0) {
            const int page = int(shownStrip.pages.indexOf(at.pageUid));
            if (!Script::pagesToBind(shown, shownStrip, box).contains(page))
                return Takes::Nothing;
            if (at.drop)   // once the drag is over: the editor it came from is rebuilt by the edit
                QTimer::singleShot(0, this, [this, projectUid, shownStrip, box, page] {
                    editShownScript(projectUid, tr("Bind script page"), [&](Script::Document &script) {
                        Script::follow(script, shownStrip);
                        Script::bind(script, shownStrip, box, page);
                    });
                });
            return kind;
        }
        if (Script::balloonPage(shown, shownStrip, box, text) != at.pageUid)
            return Takes::Nothing;
        if (at.drop)
            QTimer::singleShot(0, this, [this, projectUid, shownStrip, box, text, at] {
                const int idx = projectIndexForUid(projectUid);
                if (at.bubble.object.isEmpty())
                    giveToStrip(idx, shownStrip, {}, tr("Make a balloon from the script"), {{box, text}}, at.at);
                else
                    wordsFromScript(idx, shownStrip, box, text, at.bubble);
            });
        return kind;
    });

    // What both sides say, asked again at every scroll and paint: the script as shown against the strip as it is.
    struct Both
    {
        Script::Strip      strip;
        Script::Document   script;   //!< As the editor shows it: the indexes are its.
        Script::Comparison c;
    };
    const auto both = [this, projectUid] {
        const int idx = projectIndexForUid(projectUid);
        Both      out{scriptStripOf(idx, nullptr, true), m_scripts.document(projectUid), {}};
        Script::follow(out.script, out.strip);
        out.c = Script::compare(out.script, out.strip);
        return out;
    };
    const auto bottom = [](std::pair<int, int> span) { return span.first + span.second; };
    const auto hidden = [strip](unsigned flags) {
        return strip->diff()->differencesOnly() && Script::settled(flags);
    };
    auto pairs = [both, strip, editor] {
        QList<Diff::PagePair> out;
        const Both b = both();
        for (int p = 0; p < b.c.pages.size(); ++p) {
            if (b.c.pages[p].page < 0)
                continue;
            const auto [leftTop, leftHeight]   = strip->pageSpan(b.strip.pages[b.c.pages[p].page]);
            const auto [rightTop, rightHeight] = editor->pageSpan(p);
            if (leftHeight > 0 && rightHeight > 0)   // both shown: no script shows no page-box
                out.append({leftTop, leftHeight, rightTop, rightHeight});
        }
        return out;
    };
    // What differs: the text-boxes that are not in step, and the words no text-box has.
    // Each picked as the author's click picks it: its words selected on the strip (none for a text only in the
    // script), its text-box framed after, so the strip's selection does not unframe it.
    auto differences = [this, projectUid, both, strip, editor] {
        QList<Diff::Stop> out;
        const Both b = both();
        for (int p = 0; p < b.c.texts.size(); ++p)
            for (int t = 0; t < b.c.texts[p].size(); ++t)
                if (!Script::settled(b.c.texts[p][t].flags))
                    out.append({false, editor->textSpan(p, t).first,
                                [strip, editor, s = b.strip, w = b.c.texts[p][t].words, p, t] {
                                    if (w >= 0)
                                        selectOnStrip(*strip, s, w);
                                    else
                                        strip->selectWords({}, {}, false);
                                    editor->setSelected({{p, t}});
                                },
                                [editor, p, t](bool right) { editor->pressArrow(p, t, right); }});
        const auto absent = absentOf(b.c, b.strip);
        for (const int w : b.c.stripOnly) {
            const auto span = strip->objectSpan(b.strip.words[w].object);
            if (span.second == 0)
                continue;
            // Its → where the script shows it absent; none on a page with no page-box, and never a ←.
            const auto shown = std::find_if(absent.cbegin(), absent.cend(), [w](const auto &a) { return a.first == w; });
            const int  a     = shown == absent.cend() ? -1 : int(shown - absent.cbegin());
            out.append({true, span.first, [strip, s = b.strip, w] { selectOnStrip(*strip, s, w); },
                        [this, projectUid, a](bool right) {
                            if (right && a >= 0)
                                stripAbsent(projectUid, a, false);
                        }});
        }
        return out;
    };
    // Each text-box joined to its words' object; one the other side has alone points below the last one joined
    // above it on its page (or at the page's top), as near as it can say where it would stand.
    auto links = [both, strip, editor, bottom, hidden] {
        using Link = Diff::View::Link;
        QList<Link> out;
        const Both  b = both();
        for (int p = 0; p < b.c.texts.size(); ++p) {
            const int  page     = b.c.pages[p].page;
            const auto pageSpan = page >= 0 ? strip->pageSpan(b.strip.pages[page]) : std::pair{0, 0};
            int        stripAt  = pageSpan.second > 0 ? pageSpan.first : -1;
            for (int t = 0; t < b.c.texts[p].size(); ++t) {
                const Script::TextState &state         = b.c.texts[p][t];
                const auto [rightTop, rightHeight]     = editor->textSpan(p, t);
                if (state.flags & Script::Panel)
                    continue;   // the script's alone: it stands for nothing on the strip
                if (state.words < 0) {
                    // Where ← would put its balloon, made alone; else below the last joined above it.
                    // ponytail: the balloon is fitted to its text at each paint; cache it if a long script drags.
                    const auto onPage  = Script::balloonPage(b.script, b.strip, p, t);
                    const auto balloon = onPage ? strip->balloonSaying(b.script.pages[p].texts[t].text, *onPage,
                                                                       levelOf(*editor, p, t), std::nullopt, {},
                                                                       Storyboard::frameOnPage(b.script, p, t))
                                                : std::nullopt;
                    const int  at      = balloon ? strip->sceneSpan(balloon->drawn).first : stripAt;
                    if (at >= 0)
                        out.append({{at, 0, rightTop, rightHeight}, Link::State::Alone});
                    continue;
                }
                const auto left = strip->objectSpan(b.strip.words[state.words].object);
                if (left.second == 0)
                    continue;
                // Hidden, it is not joined, but still stands on the strip: what comes after it lands below it.
                if (!hidden(state.flags))
                    out.append({{left.first, left.second, rightTop, rightHeight},
                                (state.flags & Script::PageDiffers)   ? Link::State::Moved
                                : (state.flags & Script::TextDiffers) ? Link::State::Differs
                                                                      : Link::State::Same});
                if (!(state.flags & Script::PageDiffers))
                    stripAt = bottom(left);
            }
        }
        // Words no text-box carries, joined to where the script shows them absent (none without a script).
        const auto absent = absentOf(b.c, b.strip);
        for (int a = 0; a < absent.size(); ++a) {
            const auto left  = strip->objectSpan(b.strip.words[absent[a].first].object);
            const auto right = editor->absentSpan(a);
            if (left.second > 0 && right.second > 0)
                out.append({{left.first, left.second, right.first, right.second}, Link::State::Alone});
        }
        return out;
    };
    const Diff::View::Labels labels{tr("All from the script"), tr("All to the script"),
                                    tr("Each text of the script beside its words on the strip. → takes what the strip "
                                       "says into the script, ← gives the strip what the script says.")};
    strip->setComparing(true);   // laid out first, so the diff opens at the width it has
    strip->diff()->open({editor, strip->canvas(), editor->scrollArea(), pairs, differences, links, false, true,
                         [strip] { return strip->stripRight(); }},
                        labels);
    // A zoom changes the strip's page heights, which the page-boxes stand as tall as. Said by the zoom itself: a
    // strip that fits in view at both zooms has no scroll range to change.
    m_stripZoomLinks.insert(projectUid,
                            connect(strip, &StripEdit::Editor::zoomChanged, this,
                                    [this, projectUid] {
                                        refreshScriptEditor(dockForScriptEditor(projectIndexForUid(projectUid)));
                                    }));
    refreshScriptEditor(scriptDock);
}

void MainWindow::endStripDiff(const QString &projectUid)
{
    disconnect(m_stripZoomLinks.take(projectUid));
    for (QDockWidget *dock : std::as_const(m_openStripDocks)) {
        auto *strip = dock->property("projectUid").toString() == projectUid
                          ? qobject_cast<StripEdit::Editor *>(dock->widget())
                          : nullptr;
        if (!strip)
            continue;
        if (strip->diff()->close())   // the script's editor, back to its dock
            for (QDockWidget *script : std::as_const(m_openScriptDocks))
                if (script->property("projectUid").toString() == projectUid)
                    if (auto *view = qobject_cast<Diff::View *>(script->widget()))
                        view->takeBackLeft();
        strip->setComparing(false);
        strip->setPageDrop({});   // no script beside it to bind
    }
}

void MainWindow::showStripDiff(QDockWidget *dock, Diff::View *view)
{
    auto         *editor = editorOf(dock);
    const int     idx    = projectIndexOf(dock);
    const QString uid    = dock->property("projectUid").toString();
    QStringList   files;
    const Script::Strip strip  = scriptStripOf(idx, &files, true);
    Script::Document    script = m_scripts.document(uid);
    Script::follow(script, strip);
    editor->setInDiff(true);
    editor->setDifferencesOnly(view->differencesOnly());
    editor->setScript(script, strip, files, m_scripts.has(uid));

    // Each text-box's state as a badge, with its arrows; one kept out of the script says so itself, and is in step.
    const Script::Comparison                c = Script::compare(script, strip);
    QList<QList<ScriptEdit::Editor::Mark>> marks;
    for (int p = 0; p < c.texts.size(); ++p) {
        QList<ScriptEdit::Editor::Mark> row;
        for (int t = 0; t < c.texts[p].size(); ++t) {
            const Script::TextState &state = c.texts[p][t];
            QStringList says;
            if (state.flags & Script::ScriptOnly)
                says << tr("only in the script");
            if (state.flags & Script::Gone)
                says << tr("gone from the strip");
            if (state.flags & Script::TextDiffers)
                says << tr("text differs");
            if (state.flags & Script::PageDiffers)
                says << tr("page differs");
            if (state.flags & Script::Waiting)
                says << tr("waiting: its page is not on the strip");
            ScriptEdit::Editor::Mark mark{says.join(QStringLiteral(", ")), {}, {}};
            if (state.flags & (Script::TextDiffers | Script::PageDiffers)) {
                mark.right = tr("Take what the strip says into the script");
                if (Script::toStrip(script, strip, p, t))   // none for a page-box whose page is gone
                    mark.left = tr("Give the strip what the script says");
            } else if (state.flags & (Script::ScriptOnly | Script::Gone)) {
                mark.right = tr("Remove it: the strip has no words for it");
                if (Script::balloonPage(script, strip, p, t))   // none on a free page-box: it waits for its page
                    mark.left = tr("Make a balloon for it on its page");
            }
            row.append(mark);
        }
        marks << row;
    }
    const auto absentWords = absentOf(c, strip);
    QList<ScriptEdit::Editor::Absent> absent;
    for (const auto &[words, shown] : absentWords)
        absent << shown;
    editor->setMarks(marks, {}, absent);

    // Each page-box at least as tall as its strip page, so both scroll level wherever its texts fit, and each box in
    // it as far below its top as its words' object is below the page's.
    const auto *stripEditor = qobject_cast<StripEdit::Editor *>(dockForStripEditor(idx)->widget());
    const auto  pageOf      = [&](int p) {
        return c.pages[p].page >= 0 ? stripEditor->pageSpan(strip.pages[c.pages[p].page]) : std::pair{0, 0};
    };
    // -1 for words with no object shown on page-box @p p's page.
    const auto below = [&](int p, int words) {
        const auto page   = pageOf(p);
        const auto object = words >= 0 ? stripEditor->objectSpan(strip.words[words].object) : std::pair{0, 0};
        return page.second > 0 && object.second > 0 ? object.first - page.first : -1;
    };
    ScriptEdit::Editor::Levels levels;
    for (int p = 0; p < c.pages.size(); ++p) {
        levels.pages << pageOf(p).second;
        QList<int> tops;
        for (const Script::TextState &state : c.texts[p])   // a text whose words moved has its object elsewhere
            tops << (state.flags & Script::PageDiffers ? -1 : below(p, state.words));
        levels.texts << tops;
    }
    for (const auto &[words, shown] : absentWords)
        levels.absent << below(shown.page, words);
    // Not scrolled together: each page-box as tall as its texts, so any of them can be scrolled beside any page.
    editor->setLevels(view->scrollsTogether() ? levels : ScriptEdit::Editor::Levels{});
    editor->setSelected(Script::pickedTexts(c, strip, stripEditor->pickedObjects(), stripEditor->pickedWords().element));
    view->refresh();
}

void MainWindow::selectOnStrip(StripEdit::Editor &stripEditor, const Script::Strip &strip, int words)
{
    const Script::StripWords &w = strip.words[words];
    // Words alone only when the object has several: one words is its object.
    const auto onIt = std::count_if(strip.words.cbegin(), strip.words.cend(),
                                    [&w](const Script::StripWords &o) { return o.object == w.object; });
    stripEditor.selectWords(w.object, w.id, onIt > 1);
}

void MainWindow::pickOnStrip(const QString &projectUid, int page, int text)
{
    const int idx = projectIndexForUid(projectUid);
    if (!stripDiffOf(idx))
        return;   // the selection is shared beside the strip only
    auto         *stripEditor = qobject_cast<StripEdit::Editor *>(dockForStripEditor(idx)->widget());
    Script::Strip strip;
    const int     words = stripWordsAt(projectUid, page, text, -1, strip);
    if (words < 0) {
        stripEditor->selectWords({}, {}, false);
        return;
    }
    selectOnStrip(*stripEditor, strip, words);
}

void MainWindow::hoverOnStrip(const QString &projectUid, int page, int text, int absent)
{
    const int idx = projectIndexForUid(projectUid);
    if (!stripDiffOf(idx))
        return;
    auto         *stripEditor = qobject_cast<StripEdit::Editor *>(dockForStripEditor(idx)->widget());
    Script::Strip strip;
    const int     words = page < 0 && absent < 0 ? -1 : stripWordsAt(projectUid, page, text, absent, strip);
    stripEditor->hoverObject(words < 0 ? QString() : strip.words[words].object);
}

int MainWindow::stripWordsAt(const QString &projectUid, int page, int text, int absent, Script::Strip &strip)
{
    strip                   = scriptStripOf(projectIndexForUid(projectUid), nullptr, true);
    Script::Document script = m_scripts.document(projectUid);
    Script::follow(script, strip);   // as the editor shows it
    const Script::Comparison c = Script::compare(script, strip);
    if (page < 0) {
        const auto shown = absentOf(c, strip);
        return absent >= 0 && absent < shown.size() ? shown[absent].first : -1;
    }
    return page < c.texts.size() && text < c.texts[page].size() ? c.texts[page][text].words : -1;
}

void MainWindow::markStripPicked(const QString &projectUid)
{
    const int idx = projectIndexForUid(projectUid);
    if (!stripDiffOf(idx))
        return;
    auto                *editor      = editorOf(dockForScriptEditor(idx));
    const auto          *stripEditor = qobject_cast<StripEdit::Editor *>(dockForStripEditor(idx)->widget());
    const Script::Strip  strip       = scriptStripOf(idx, nullptr, true);
    Script::Document     script      = m_scripts.document(projectUid);
    Script::follow(script, strip);
    if (editor)
        editor->setSelected(Script::pickedTexts(Script::compare(script, strip), strip, stripEditor->pickedObjects(),
                                                stripEditor->pickedWords().element));
}

void MainWindow::stripArrow(const QString &projectUid, int page, int text, bool right)
{
    const int           idx   = projectIndexForUid(projectUid);
    const Script::Strip strip = scriptStripOf(idx, nullptr, true);
    if (right) {
        editShownScript(projectUid, tr("Take a text from the strip"), [&](Script::Document &shown) {
            Script::follow(shown, strip);   // as the editor shows it
            Script::toScript(shown, strip, page, text);
        });
        return;
    }
    Script::Document shown = m_scripts.document(projectUid);
    Script::follow(shown, strip);
    if (const auto change = Script::toStrip(shown, strip, page, text))
        giveToStrip(idx, strip, {*change}, tr("Give a text to the strip"));
    else if (Script::balloonPage(shown, strip, page, text))
        giveToStrip(idx, strip, {}, tr("Make a balloon from the script"), {{page, text}});
}

void MainWindow::wordsFromScript(int projectIndex, const Script::Strip &strip, int page, int text,
                                 const StripEdit::ElementRef &bubble)
{
    Project     *project     = projectWidget(projectIndex);
    QDockWidget *stripDock   = dockForStripEditor(projectIndex);
    auto        *stripEditor = stripDock ? qobject_cast<StripEdit::Editor *>(stripDock->widget()) : nullptr;
    if (!project || !stripEditor)
        return;
    const QString    uid    = projectUidAt(projectIndex);
    Script::Document script = m_scripts.document(uid);
    Script::follow(script, strip);   // as the editor shows it: the indexes are its
    Composition::Map compositions = m_overlayCompositions.compositions(uid);
    if (!compositions.contains(bubble.object))
        return;
    const ElementId words =
        StripEdit::Edits::sayOn(compositions[bubble.object], bubble.element, script.pages[page].texts[text].text);
    if (words.isNull())
        return;
    // The balloon's words in the order the script says them: this text where it stands among its page's.
    QList<ElementId> order;
    const QList<Script::Text> &texts = script.pages[page].texts;
    for (int t = 0; t < texts.size(); ++t)
        order << (t == text ? words : Script::idOf(texts[t]));
    StripEdit::Edits::orderSeat(compositions[bubble.object], bubble.element, order);

    // The words and the text-box's id, one step: the id written only if the balloon took them.
    const auto   &item     = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    const QString undoText = tr("Say a script's text in a balloon");
    bool          said     = false;
    historyFor(projectIndex)->edit(undoText, {{History::k_script}}, [&] {
        project->applyOverlays(item.getStripOverlays(), compositions, item.getOverlayGroups(), undoText);
        const Composition c = m_overlayCompositions.compositions(uid).value(bubble.object);
        said = std::any_of(c.words.cbegin(), c.words.cend(), [&](const Words &w) { return w.id == words; });
        if (!said)
            return;   // refused: the script stays as it was
        Script::setId(script, page, text, words);
        m_scripts.setDocument(uid, script);
    });
    setDirty(isWorkspaceModified());
    refreshScriptEditor(dockForScriptEditor(projectIndex));
    if (said)
        stripEditor->selectWords(bubble.object, words, false);
}

void MainWindow::stripAbsent(const QString &projectUid, int absent, bool keepOut)
{
    const int           idx   = projectIndexForUid(projectUid);
    const Script::Strip strip = scriptStripOf(idx, nullptr, true);
    Script::Document    shown = m_scripts.document(projectUid);
    Script::follow(shown, strip);
    const auto all = absentOf(Script::compare(shown, strip), strip);
    if (absent < 0 || absent >= all.size())
        return;
    const int words = all[absent].first;
    editShownScript(projectUid, keepOut ? tr("Keep a text out of the script") : tr("Add a text from the strip"),
                    [&](Script::Document &script) {
        Script::follow(script, strip);
        if (keepOut)
            Script::keepOutOfScript(script, strip, words);
        else
            Script::addToScript(script, strip, words);
    });
}

int MainWindow::allWithStrip(const QString &projectUid, bool right)
{
    const int           idx   = projectIndexForUid(projectUid);
    const Script::Strip strip = scriptStripOf(idx, nullptr, true);
    Script::Document    after = m_scripts.document(projectUid);
    Script::follow(after, strip);

    if (!right) {   // All ←: the strip takes every text the script says otherwise, and a balloon for each it has not
        const QList<Script::StripChange> changes = Script::allToStrip(after, strip);
        QList<std::pair<int, int>>       balloons;
        for (int p = 0; p < after.pages.size(); ++p)
            for (int t = 0; t < after.pages[p].texts.size(); ++t)
                if (Script::balloonPage(after, strip, p, t))   // none on a free page-box: it waits for its page
                    balloons.append({p, t});
        const int count = int(changes.size() + balloons.size());
        if (count > 0)
            giveToStrip(idx, strip, changes, tr("Give all to the strip (%n texts)", nullptr, count), balloons);
        return count;
    }

    // All →: counted first, so the step says how many.
    const int changed = Script::allToScript(after, strip);
    if (changed > 0)
        editShownScript(projectUid, tr("Take all from the strip (%n texts)", nullptr, changed),
                        [&](Script::Document &shown) { shown = after; });
    return changed;
}

void MainWindow::giveToStrip(int projectIndex, const Script::Strip &strip, const QList<Script::StripChange> &changes,
                             const QString &undoText, const QList<std::pair<int, int>> &balloons,
                             std::optional<QPointF> centre)
{
    Project *project = projectWidget(projectIndex);
    if (!project || (changes.isEmpty() && balloons.isEmpty()))
        return;   // a project with no widget takes no edit, as the strip editor's own edits are dropped then
    const auto      &item         = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    auto             overlays     = item.getStripOverlays();
    Composition::Map compositions = m_overlayCompositions.compositions(QString::fromStdString(item.uid));
    for (const Script::StripChange &change : changes) {
        const auto words = std::find_if(strip.words.cbegin(), strip.words.cend(),
                                        [&](const Script::StripWords &w) { return w.id == change.words; });
        if (words == strip.words.cend())
            continue;
        if (change.text && compositions.contains(words->object))
            for (Words &w : compositions[words->object].words)
                if (w.id == change.words)
                    Script::retext(w.text, *change.text);   // its lettering stays where its characters are
        if (change.page)
            for (auto &o : overlays)
                if (QString::fromStdString(o.uid) == words->object)
                    o.anchorInputUid = change.page->toStdString();   // at the same place on its new page
    }

    // The balloons, each placed clear of those before it; their words' ids known before they are made.
    auto        *scriptEditor = editorOf(dockForScriptEditor(projectIndex));
    QDockWidget *stripDock    = dockForStripEditor(projectIndex);
    auto        *stripEditor  = stripDock ? qobject_cast<StripEdit::Editor *>(stripDock->widget()) : nullptr;
    const QString    uid    = QString::fromStdString(item.uid);
    Script::Document script = m_scripts.document(uid);
    Script::follow(script, strip);   // as the editor shows it: the indexes are its
    QList<Composition> made;
    QList<QRectF>      placed;
    struct Pending
    {
        int       page, text;
        ElementId words;
    };
    QList<Pending> pending;
    for (const auto &[page, text] : balloons) {
        const auto onPage = Script::balloonPage(script, strip, page, text);
        if (!onPage || !scriptEditor || !stripEditor)
            continue;
        const auto balloon = stripEditor->balloonSaying(script.pages[page].texts[text].text, *onPage,
                                                        levelOf(*scriptEditor, page, text), centre, placed,
                                                        Storyboard::frameOnPage(script, page, text));
        if (!balloon || balloon->composition.words.isEmpty())
            continue;
        Platemaker::Models::StripOverlay added;   // no uid: a new one, made from the composition given with it
        added.anchorInputUid = balloon->at.anchor.toStdString();
        added.xFrac          = balloon->at.xFrac;
        added.yFrac          = balloon->at.yFrac;
        added.wFrac          = balloon->at.wFrac;
        overlays.push_back(added);
        made << balloon->composition;
        placed << balloon->drawn;
        pending.append({page, text, balloon->composition.words.front().id});
    }
    if (made.isEmpty()) {
        if (!changes.isEmpty())
            project->applyOverlays(overlays, compositions, item.getOverlayGroups(), undoText);
        return;
    }

    // The strip's edit and the text-boxes' ids, one step: an id written only for a balloon that was made with it.
    QString last;
    historyFor(projectIndex)->edit(undoText, {{History::k_script}}, [&] {
        project->applyOverlays(overlays, compositions, item.getOverlayGroups(), undoText, made);
        const Composition::Map now = m_overlayCompositions.compositions(uid);
        bool                   any = false;
        for (const Pending &p : std::as_const(pending))
            for (auto c = now.cbegin(); c != now.cend(); ++c)
                if (std::any_of(c->words.cbegin(), c->words.cend(), [&](const Words &w) { return w.id == p.words; })) {
                    Script::setId(script, p.page, p.text, p.words);
                    last = c.key();
                    any  = true;
                }
        if (any)   // refused (no saved workspace, a file not written): the script stays as it was
            m_scripts.setDocument(uid, script);
    });
    setDirty(isWorkspaceModified());
    refreshScriptEditor(dockForScriptEditor(projectIndex));
    if (made.size() == 1 && !last.isEmpty())   // one made: picked, as the Balloon tool picks its own
        stripEditor->selectWords(last, {}, false);
}

void MainWindow::dropScriptImports()
{
    // Cancelled: the file is still there to import again.
    for (const auto &open : std::as_const(m_scriptImports))
        m_undoGroup->removeStack(open->history.stack());
    m_scriptImports.clear();
}
