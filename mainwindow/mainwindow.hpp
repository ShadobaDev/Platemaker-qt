#ifndef MAINWINDOW_HPP
#define MAINWINDOW_HPP

#include <QMainWindow>
#include <QFutureWatcher>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QStringList>

#include <functional>
#include <memory>
#include <vector>

#include "names.hpp"
#include "compositionstore.hpp"
#include "scriptstore.hpp"
#include "pagefiles.hpp"
#include "stripdiff.hpp"

#include <platemaker/infrastructure/control/cancellation_token.hpp>
#include <platemaker/infrastructure/project_editor/project_editor.hpp>
#include <platemaker/infrastructure/workspace_serializer/workspace_serializer.hpp>
#include <platemaker/models/workspace.hpp>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

namespace Diff { class View; }

class QDialog;
class QDockWidget;
class QListWidgetItem;
class QMenu;
class QProgressBar;
class QTabBar;
class PageSwitcher;
class QTreeWidgetItem;
class QThread;
class QToolButton;
class QUndoGroup;
class QFileSystemWatcher;
class QTimer;
class History;
class QUndoStack;
class Advisories;
class ManageCanvasProfilesDialog;
class ManageOutputProfilesDialog;
class AdvisoryBar;
class McpControl;
class SceneStore;
class StoryboardPage;
class McpServer;
class Project;
class RenderWorker;
class VerticalLabel;
namespace StripEdit {
struct ElementRef;
class Editor;
}
class WorkspaceLock;
namespace StripEdit { class PresetStore; }

/**
 * \brief The MainWindow class represents the main application window of Platemaker.
 * It manages the workspace, projects, canvas profiles, output profiles, templates,
 * and rendering processes. It provides a user interface for interacting with these
 * components and orchestrates their behavior.
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr); //!< Constructs the main window and initializes the UI.
    ~MainWindow() override;                         //!< Destroys the main window and cleans up resources.

    /**
     * \brief Restores workspace-level metadata (profiles + project names) from a
     *        WorkspaceEditor::snapshotMeta string and refreshes every view. Called by the Workspace scope
     *        (WorkspaceScope) on undo/redo. Project *contents* are untouched (they live on each project's
     *        own history).
     */
    void applyWorkspaceSnapshot(const QString& snapshot);

    /**
     * \brief Takes the artist to where a workspace step from @p from to @p to is seen, after an undo or
     *        redo of it: the canvas or output profile manager on the profile's row, *Templates* on the
     *        profile's row, or the project's row in the Workspace panel.
     *
     * An open manager the step belongs to stays, and shows the row; one it does not belong to closes, and
     * the step's view opens once it has. What the step changed is the library's answer
     * (WorkspaceEditor::metaChanges); the views are this window's. Called by the Workspace scope.
     */
    void showWorkspaceStep(const QString& from, const QString& to);

protected:
    /**
     * Handles the window close event.
     * \param event The close event.
     */
    void closeEvent(QCloseEvent *event) override;

    //! Clamps the Action column's applied width to the current window (never more than half of it) so a
    //! width chosen while maximized doesn't leave the panel oversized after the window shrinks. The chosen
    //! width (m_actionDockWidth) is kept, so re-maximizing restores it. setFixedWidth still does the actual
    //! "never grows on resize" job; this only shrinks it to fit.
    void resizeEvent(QResizeEvent *event) override;

    //! Handles the Action column's manual resize: mouse drags on m_actionGrip (its left-edge handle) grow
    //! or shrink the fixed-width panel, updating the chosen width m_actionDockWidth.
    bool eventFilter(QObject *watched, QEvent *event) override;

    //! Keeps the window's minimum at the room reserved for docks (reserveRoomForDocks()), or more when the
    //! docks as laid out need more. A minimum set by hand stops Qt from raising it with the layout, so
    //! each layout request raises it here instead.
    bool event(QEvent *event) override;

signals:
    /**
     * \brief Emitted after every workspace-level change has landed: a commit, or an undo or redo of one.
     *
     * The one channel for profiles, project names and templates, wherever the edit was made (a menu
     * dialog or a project dock). Every view derived from them listens here once: each open project
     * dock (Project::refreshProfileViews()), every strip editor, and the advisories.
     */
    void workspaceChanged();

private slots:
    // File menu
    void onOpenWorkspace();     //!< Opens a workspace file (JSON) from disk, replacing the current workspace.
    void onNewWorkspace();      //!< Creates a new workspace (clears the current workspace).
    void onSave();              //!< Saves the current workspace to disk (overwrites the existing file).
    void onSaveAs();            //!< Saves the current workspace to a new file (prompts for a file path).
    void onCloseWorkspace();    //!< Closes the current workspace.
    void onRevealInExplorer();  //!< Opens the system file explorer at the current workspace's directory.

    //--- Project panel
    void onNewProject();    //!< Prompts for a new project name and adds it to the workspace.
    
    /**
     * \brief Opens the dock for the double-clicked project, or brings it to front if already open.
     * It will detach projects from the list and open them in a separate dock window, 
     * or if already detached, it will bring the dock to the front.
     * \param item The list widget item that was double-clicked.
     */
    void onProjectDoubleClicked(QListWidgetItem *item); //!< Handle attach/detach action of porject dock window
    void onProjectsContextMenu(const QPoint &pos);      //!< Shows a context menu for the project list (rename, remove, etc.) on right click.
    void onActionLogContextMenu(const QPoint &pos);     //!< Shows the render-log context menu (Copy/Select All + Save log as… / Clear) on right click.

    // Profile actions
    void onManageProfiles();            //!< Opens the profiles window on its Canvas tab.
    void onNewCanvasProfile();          //!< Prompts for a new canvas profile and adds it to the workspace.
    void onNewOutputProfile();          //!< Prompts for a new output profile and adds it to the workspace.

    // Tools
    void onImportBubblePresets();   //!< Imports a bubble-preset pack into the application's presets.
    //! *Manage presets*, on the preset whose uid is @p presetUid, listing the workspace's objects made from it.
    void openPresetsDialog(const QString& presetUid);
    //! The same window, left open and not waited for when an AI assistant opens it (@p modal false).
    void presetsWindow(const QString& presetUid, bool modal);
    void onExportBubblePresets();   //!< Exports the artist's own bubble presets as a pack.
    void onExportPackage();         //!< *File → Export package…*: the workspace and every file it uses, one zip.
    void onOpenPackage();           //!< *File → Open package…*: unpacked into a new folder, then opened.
    void onFonts();                 //!< *Tools → Fonts…*: the workspace's own fonts, the missing ones, Add font….
    //! The same window, left open and not waited for when an AI assistant opens it (@p modal false), the fonts
    //! whose file names are in @p marked selected.
    void fontsWindow(bool modal, const QStringList& marked);

    // Template actions
    void onManageTemplates();       //!< Opens the template management dialog.
    void onOpenTemplatesDir();      //!< Opens the system file explorer at the templates directory.

    // About menu — all open the AboutDialog on the matching tab (see about.cpp).
    void onShowVersion();   //!< Opens the About dialog on the About/Version tab.
    void onShowAuthors();   //!< Opens the About dialog on the Authors tab.
    void onShowResources(); //!< Help → Resources…: what Platemaker carries that is of use outside of it.
    void onShowHelp();      //!< Opens the About dialog on the Manual tab (mock).

    // Render / processing
    void onRenderToggle(int projectIndex);   //!< Render/Stop from a Project widget

    /**
     * \brief Sweeps every project in the workspace, rendering the ones that need it (F6).
     *
     * Projects are rendered one at a time; see the batch helpers in renderbatch.cpp for
     * why this is sequential rather than parallel.
     */
    void onRefreshAllProjects();

    /**
     * \brief Update the rendering progress for the specified project.
     * This is called by the RenderWorker to report progress back to the MainWindow.
     *
     * \param done The number of slices that have been processed so far.
     * \param total The total number of slices to process.
     * \param sliceName The name of the slice currently being processed (may be empty).
     */
    void onRenderProgress(int done, int total, QString sliceName); 

    /**
     * \brief Logs a message from the rendering process.
     * This is called by the RenderWorker to report log messages back to the MainWindow.
     * \param level The log level (e.g., info, warning, error).
     * \param message The log message.
     */
    void onRenderLog(int level, QString message);

    /**
     * \brief Called when a slice has been saved during rendering.
     * This is called by the RenderWorker to notify the MainWindow that a slice has been saved.
     * \param name The name of the slice that was saved.
     * \param fullPath The full file path where the slice was saved.
     */
    void onRenderSliceSaved(int index, QString name, QString fullPath);

    /**
     * \brief Called once per input during a render (phase 1), to update its tile live.
     * \param path The input file's absolute path.
     * \param status A Core::InputStatus value (appended / skipped-with-reason), mapped to a
     *               FileStatus for the tile.
     */
    void onRenderInput(QString path, int status);

    /**
     * \brief Called when the rendering process has finished.
     * This is called by the RenderWorker to notify the MainWindow that rendering has completed.
     */
    void onRenderFinished();

private:
    // --- render orchestration ---

    /**
     * \brief Starts rendering the specified project: checks its files on disk, off the UI thread.
     *
     * The rest happens when the check is in (continueRender()), which ends either in a worker, whose
     * finish is onRenderFinished(), or in renderNotStarted(). From here the window counts as rendering:
     * the guards on m_rendering keep the project and the workspace in place while its files are looked
     * at, and Stop ends the check as it ends a render.
     *
     * \param projectIndex Index into m_workspace.projectItems.
     * \return true when the project is in flight; false when it was refused before its files were
     *         looked at (no output profile / directory / inputs, a render already running, the
     *         workspace taken over). The batch queue relies on this to tell "skipped" from "in
     *         flight": in flight, one of the two ends above resumes the queue.
     */
    bool startRender(int projectIndex);

    void onPreflightChecked();          //!< The files of the project about to render are checked: applies the result and continues.

    /**
     * \brief Decides from the checked files whether and how the project renders, asking what has to be
     *        asked, and starts the worker; every way out without one goes through renderNotStarted().
     */
    void continueRender(int projectIndex);

    /**
     * \brief Leaves the rendering state of a project whose files were checked but which did not render,
     *        and moves a batch on: cancelled ends it, anything else is a skip with m_batchSkipReason.
     */
    void renderNotStarted(int projectIndex, bool cancelled = false);

    void cancelRender();                //!< Cancels the ongoing rendering process, if any.

    // --- batch render (F6) — see renderbatch.cpp ---

    /**
     * \brief Starts the next project in the batch queue, skipping ones that need no work.
     *
     * Loops rather than recurses: whole runs of projects can be skipped (e.g. all up to
     * date), and a loop handles that without deep recursion or re-entering a slot. Returns
     * as soon as a project is in flight — the rest of the queue is driven by onRenderFinished(),
     * or by renderNotStarted() for a project its checked files show needs no render.
     * When the queue empties it calls finishBatch().
     */
    void advanceBatch();

    //! Renders the projects @p queue as a batch: none asks, a project that would is skipped with why; the caller
    //! sets m_configChangePolicy first. *Refresh all* and an AI assistant's render both start here.
    void startBatch(std::vector<int> queue);

    /// Reports the batch summary (rendered / skipped / failed) and clears the batch state.
    void finishBatch();

    void cancelBatch();                         //!< Stop cancels the whole batch, not just the current project.
    void recordBatchSkip(int projectIndex);     //!< Records a project of the batch as skipped, with m_batchSkipReason.

    /**
     * \brief Warns once, after opening a workspace, if canvas profiles moved on since the
     *        last render — and offers to refresh right away.
     *
     * Editing a canvas profile leaves every file byte-identical, so the only visible sign
     * is that tiles turned amber ("out of sync"). This explains why, instead of letting
     * the user discover it as a surprise prompt mid-render. Accepting starts the batch
     * with the config-change question already answered.
     */
    void warnIfCanvasConfigStale();

    /**
     * \brief Tells the user, once after opening a workspace, that colliding profile
     *        identifiers had to be repaired — and saves the repaired workspace.
     *
     * Profiles used to be given an id derived from the clock, so several created in one
     * pass shared one. A shared id makes the second profile unreachable: it counts as
     * already assigned everywhere and disappears from the assign list. The library
     * separates them on load; this explains the change and the one consequence the user
     * can see, namely that projects may now report as out of sync.
     *
     * Saving matters — without it captureSnapshot() would treat the repaired state as the
     * baseline, the fix would never reach disk, and the dialog would return on every open.
     *
     * \param report What load() repaired; does nothing when empty.
     */
    void reportWorkspaceRepair(
        const Platemaker::Infrastructure::WorkspaceRepairReport &report);

    /**
     * \brief Asks whether the batch should continue after a project failed.
     *
     * The whole error policy lives here, so switching to "log and continue" is a one-line
     * change rather than an edit spread across onRenderFinished().
     *
     * \param projectName Name of the project that failed.
     * \return true to keep going with the remaining projects.
     */
    [[nodiscard]] bool batchShouldContinueAfterFailure(const QString &projectName);

    /**
     * \brief Deletes confirmed orphan output files (m_renderOrphanCandidates) that the
     * freshly-rendered project no longer produces.
     * \param project The project for which to delete orphaned outputs.
     */
    void deleteOrphanedOutputs(const Platemaker::Models::ProjectItem &project);

    /**
     * \brief Writes the current action-log text to a timestamped file in the workspace cache and
     * prunes to the newest k_maxRenderLogs runs. Called at each render session's end (single render or
     * batch). A no-op when no workspace is loaded; best-effort (write/prune failures are ignored).
     */
    void persistRenderLog();

    /**
     * \brief Builds the render summary block for the action log: slice count / input count / elapsed
     * time, the heaviest slice (name + size), and the total output size — one line each (the heaviest
     * line is omitted when there are no slices).
     * \param project    The just-rendered project (for output/input counts and the output directory).
     * \param elapsedMs  Wall-clock render time in milliseconds.
     */
    [[nodiscard]] QStringList renderSummaryLines(
        const Platemaker::Models::ProjectItem &project, qint64 elapsedMs) const;

    /** \brief Formats a millisecond duration for humans ("820 ms", "3.2 s", "1 m 05 s"). */
    [[nodiscard]] static QString humanReadableDuration(qint64 ms);

    // --- UI helpers ---
    [[nodiscard]] Project *projectWidget(int projectIndex) const;   //!< Gets the Project widget for the specified project index, nullptr if not found.

    /**
     * \brief Resolves the output profile for the given project.
     * This function determines the effective output profile for a project, taking into account
     * the project's selected output profile and any workspace-level defaults.
     *
     * \param project The project for which to resolve the output profile.
     * \return The resolved output profile for the project.
     */
    [[nodiscard]] Platemaker::Models::OutputProfile resolveOutputProfileFor(
        const Platemaker::Models::ProjectItem &project) const;

    void setActionStatus(const QString &projectName, const QString &action);    //!< Sets the action status message in the UI for the specified project.
    void setProjectStatus(const QString &message);      //!< Sets the project status message in the UI (e.g., "Rendering...", "Finished", etc.).
    void setProgressValue(int percent, bool error);     //!< Sets the progress bar value and color (red if error is true).
    //! How much an action-log line matters; shown as its icon, written to a saved log as its prefix.
    enum class LogLevel {
        Info,
        Warning,
        Error,
        Section,   //!< A heading between the projects of a batch: bold, no icon.
    };
    //! Adds a line to the Action panel's log, following the end if the log was already showing it.
    void logAction(LogLevel level, const QString &message);
    //! The log as text, one line per row with its `[error] ` / `[warn] ` prefix: what a saved log holds.
    //! All rows, or only @p rows (in log order).
    [[nodiscard]] QString actionLogText(QList<QTreeWidgetItem *> rows = {}) const;

    void setStopEnabled(bool enabled);      //!< Enables Stop: the Action panel's (both forms) and Render → Stop.

    //! Names the current project in the actions that act on it (View → Strip editor, Render → Render) and
    //! disables them when there is none. Run when a menu opens and when the current project changes, so a
    //! shortcut is never left disabled by a stale state.
    void refreshProjectActions();
    //! Binds the menu bar's page switcher to the chapter in front and docked; none: hidden (soon, coalesced).
    void refreshPageSwitcher();
    //! Fills View → Strip editors with every project, in the project list's order; ✓ marks a project whose
    //! strip editor is open.
    void rebuildStripEditorsMenu();

    //! Shows the Action panel full or as its collapsed column (the title bar's `>|`), and remembers which.
    void setActionCollapsed(bool collapsed);
    //! Applies the Action column's fixed width: the collapsed column's own, or the chosen width clamped to
    //! the window (see resizeEvent). Detached, it lifts the fixed width so the window resizes freely.
    void applyActionDockWidth();
    //! The docked Action column's width when collapsed: the wider of its stacked title-bar buttons and its mirrors.
    [[nodiscard]] int collapsedActionWidth() const;
    //! How much of the window's width the Action column takes now: none when it is detached or closed.
    [[nodiscard]] int dockedActionWidth() const;
    //! The layout's minimum with the line beside the docked Action column, which Qt counts only for a window with a
    //! central widget: without it the narrowest window has the dock beside the line lie over it.
    [[nodiscard]] QSize dockMinimum() const;

    // --- Workspace helpers ---
    bool maybeSave();                           //!< True = safe to proceed
    //! Loads a workspace from disk, replacing the current workspace. A file the library refuses is said in a dialog, or,
    //! given @p failure, there and in the action log instead, and nothing is asked (an assistant waits on no dialog):
    //! a folder held elsewhere or shared by several workspaces is refused there too.
    void loadWorkspace(const QString &path, QString *failure = nullptr);

    /**
     * \brief Asks where a workspace file should go, and keeps asking until the answer is a folder no other
     *        workspace lives in.
     *
     * New and Save As are where a second workspace would enter a folder, so this is where the one-per-folder
     * rule (workspacefolder.hpp) is enforced: a folder that already holds one is refused, with the offer of
     * a subfolder named after the new file.
     *
     * \param title   The file dialog's caption.
     * \param startAt Where the dialog opens.
     * \return The path to write, or empty when the user gave up.
     */
    [[nodiscard]] QString askWorkspaceFile(const QString &title, QString startAt);

    /**
     * \brief Asks for a project's name until it is one no other project has (the library's rule:
     *        the CLI picks a project by its name), telling the user when it is taken.
     * \param title     The dialog's caption.
     * \param proposed  What the field starts with; made free first.
     * \param exceptUid The project being renamed, whose own name is not taken from it; empty for a new one.
     * \return The name, trimmed, or empty when the user gave up.
     */
    [[nodiscard]] QString askProjectName(const QString &title, const QString &proposed,
                                         const std::string &exceptUid = {});

    /**
     * \brief Opening a folder that holds several workspaces: which one stays.
     *
     * Such a folder is not opened as it is — the workspaces in it share every file beside them, and nothing
     * that writes there can be safe. The user picks the one to keep; the others go to the Recycle Bin, where
     * they can be restored from.
     *
     * \param path    The workspace the user asked to open.
     * \param failure Given (an assistant opening it), nothing is asked: such a folder is refused, and why is
     *                set here. Which workspace to keep is the author's to choose.
     * \return The workspace to open now, or empty when the user cancelled or a file could not be moved.
     *         \p path itself when its folder holds nothing else.
     */
    [[nodiscard]] QString resolveSharedFolder(const QString &path, QString *failure = nullptr);

    /**
     * \brief Claims the folder \p workspacePath lives in, asking the user where someone else holds it.
     *
     * Another window on this machine is reported and refused; another computer can be taken over, for the
     * case nothing here can detect — that computer is off, or Platemaker crashed there. A folder that
     * cannot be marked at all (read-only media) is opened unguarded rather than refused.
     *
     * \param failure Given (an assistant opening it), nothing is asked: a folder held elsewhere is refused, and why
     *                is set here. Taking one over is the author's to decide.
     * \return The lock, or null when the user cancelled or the folder is open in another window here.
     */
    [[nodiscard]] std::unique_ptr<WorkspaceLock> lockFolderOf(const QString &workspacePath,
                                                              QString *failure = nullptr);

    //! Whether the folder \p workspacePath lives in is the one this window holds, and still holds.
    [[nodiscard]] bool holdsFolderOf(const QString &workspacePath);

    /**
     * \brief Asked before anything is written to the workspace folder: is it still ours?
     *
     * False once another computer has taken the folder over — and then the user is told, once, and offered
     * the two ways out that do not write over the other computer's work.
     */
    [[nodiscard]] bool canWriteWorkspace();

    void onWorkspaceTakenOver();   //!< The prompt canWriteWorkspace() and window activation raise.

    /**
     * \brief *Save As* to another folder: copies in everything the workspace made, and points it there.
     *
     * Every project's overlay files (and the pictures behind lettered pictures — see
     * collectOverlayFiles()), every canvas profile's template and the whole `fonts/` folder, so that after the save the workspace
     * references only its own folder and the old one can be moved, zipped or deleted without breaking it.
     * All or nothing: nothing in the model changes unless every file made it, and a failure names the file
     * and stops the Save As before anything is written.
     *
     * \param newWorkspacePath Where the workspace is about to be saved.
     * \return False when a file could not be copied; the user has been told which.
     */
    [[nodiscard]] bool collectWorkspaceFiles(const QString &newWorkspacePath);

    //! Every file the open workspace uses: overlay files, the pictures behind lettered pictures, templates.
    [[nodiscard]] QStringList referencedWorkspaceFiles() const;

    /**
     * \brief Moves what the workspace made and no longer uses to the Recycle Bin — at open.
     *
     * At open because that is the one moment the model *is* the file and no undo history exists: at close,
     * after *Discard*, memory is not what is on disk; during the session, undo may still need a file. Runs
     * only with the folder held (the lock) and holding this workspace alone; anything the trash refuses is
     * offered for permanent deletion, once per open. Reported in the Action log and the status bar — an
     * event, not a standing condition, so not an advisory. The caller checks the lock.
     */
    void sweepWorkspaceFolder();

    /**
     * \brief Re-sets, in their own font, the bubbles whose file was baked in a stand-in — at open, and
     *        when *Add font…* brings the font. Open strip editors are re-fed when anything was re-set.
     *
     * A bubble edited while its font was missing is outlined in whatever Qt substituted, and the file says
     * so (`pm:fontFallback`); its composition still names the font it was meant to have. Once that font is
     * installed (or brought by the workspace) this rewrites the file from the composition, updates its hash and
     * marks the workspace modified — the save is the artist's. Not an undo step: it repairs files to match
     * their compositions. Runs before the sweep, since a lettered picture's wrapper is renamed by its content and
     * the old one is then unused; and only with the folder held (the caller checks), since it writes there.
     */
    void healFontFallbacks();
    /**
     * \brief Writes the files of a project's objects that are gone from the workspace's folder again, each from its
     *        composition — at open and when a font is added (healFontFallbacks() calls it), and before a render, which
     *        would leave the object out. One whose font is missing, or that has no composition (drawn elsewhere), is
     *        left to the advisory. Only with the folder held (the caller checks), since it writes there.
     */
    void restoreMissingOverlays(int projectIndex);
    /**
     * \brief Rewrites the files of overlays @p uids, given ids of their own when the workspace was read (reissueIds()):
     *        each from its composition, its hash updated, the workspace marked modified — as healFontFallbacks() does.
     *        A file another overlay shares, or one outside the workspace's folder, is left to it: the overlay gets a
     *        file of its own. Only with the folder held (the caller checks), since it writes there.
     */
    void rewriteReissuedOverlays(const QStringList& uids);
    void applyWorkspaceToUi();                  //!< Updates the UI to reflect the current workspace model
    //! Re-reads every project tile's facts and first pages from the model (cheap: same pages load nothing).
    void refreshProjectTiles();
    void closeWorkspace();                      //!< Closes the current workspace, clearing the model and UI
    void setDirty(bool dirty);                  //!< Sets the dirty flag and updates the title bar. True = workspace has unsaved changes and the title bar will show '*'
    void updateTitleBar();                      //!< Updates the window title to reflect the current workspace and dirty state.

    /**
     * \brief Captures the current workspace's serialized form as the "saved" baseline.
     * Call after every successful load/save; clears the dirty flag.
     */
    void captureSnapshot();

    // --- advisories and the status bar (see advisories.cpp) ---

    /**
     * \brief Re-evaluates every condition this window can observe about one project, raising or
     *        withdrawing its advisories to match.
     *
     * Cheap and idempotent on purpose, so it can be called from anything that changes a project
     * rather than from the one place that changes each condition — which is the arrangement where a
     * condition is eventually forgotten and a badge outlives its cause.
     */
    void refreshAdvisoriesFor(int projectIndex);
    void refreshAllAdvisories();      //!< The same, for every project in the workspace.
    void onWorkspaceChanged();        //!< Brings the views MainWindow owns up to date after workspaceChanged().

    //! This project's lettered objects drawn in a stand-in because their font is missing, in composite
    //! order; \p families (when given) gets those fonts, once each. What the missing-fonts advisory and
    //! the Fonts dialog both report, so the two can never disagree.
    //! Whether \p family is installed on this computer — as opposed to only brought by a workspace's fonts/.
    //! One font answers to several names (Win32, DirectWrite, typographic), and Qt names a font added from a
    //! file differently from the same font installed, so the start-up list alone misses some; DirectWrite's
    //! installed fonts are asked by every name as well (installedFontFiles()).
    [[nodiscard]] bool isInstalledFamily(const QString& family) const;

    //! One file of the open workspace's `fonts/`, as *Tools → Fonts…* lists it (fonts.cpp).
    struct WorkspaceFont
    {
        enum class State
        {
            Active,     //!< Registered: in use while the workspace is open.
            NextOpen,   //!< Put in the folder while it was open: in use from its next open.
            Unusable,   //!< Not a font Platemaker can read.
        };
        QString     file;        //!< Its path.
        QStringList families;    //!< Every name the font database lists it under: the one a lettering uses.
        QString     style;
        State       state = State::Unusable;
        bool        installed = false;   //!< Every one of its families is installed on this computer as well.
    };
    [[nodiscard]] QList<WorkspaceFont> workspaceFontList() const;
    //! The fonts the bubbles use and this computer lacks, each with the objects drawn in a stand-in, in the order
    //! met (objectsInStandIns()).
    [[nodiscard]] QList<std::pair<QString, QStringList>> missingFontFamilies() const;
    //! Copies @p files into the workspace's `fonts/` and puts them in use, as *Add font…* does; the lock is the
    //! caller's to ask. Answers the families added and, one line each, what was not.
    std::pair<QStringList, QStringList> addWorkspaceFonts(const QStringList& files);

    [[nodiscard]] QStringList objectsInStandIns(const Platemaker::Models::ProjectItem& project,
                                                QStringList* families = nullptr) const;

    //! Points the status bar's advisory strip at whichever project is being looked at. The strip keeps
    //! itself current with the registry; what it cannot know on its own is which chapter that is.
    void retargetStatusAdvisories();

    //! Opens \p projectUid's strip editor with \p uids selected — an advisory's "Show them", its way out of
    //! itself, not a menu item.
    void showObjects(const QString& projectUid, const QStringList& uids);
    //! Deletes them, as one undoable step on that chapter's history. Offered only by the render gate.
    void deleteUnanchoredObjects(const QString& projectUid);
    //! Asks whether to recreate the groups \p projectUid's objects name and it does not have; restores them, as one
    //! undoable step on that chapter's history, when the answer is yes. The *missing group* advisory's action.
    void askToRestoreGroups(const QString& projectUid);

    //! What the render gate decided.
    enum class RenderGate {
        Pass,    //!< Nothing stands in the way, or the artist chose to render anyway.
        Stop,    //!< Cancelled, or the artist went to look at the problem.
        Again,   //!< A resolution changed the project; everything derived before it is out of date.
    };

    /**
     * \brief The render gate: a render stops and asks while any **Error** advisory stands for the project.
     *
     * One rule rather than a list of checks, and every button comes from an advisory — its way to look
     * and its way to resolve — so a second kind of error brings its own ways out and nothing here
     * changes. *Render anyway* is always offered: it is what the library does unaided, and the gate is
     * there so nobody finds out an hour later, not to overrule them. A batch does not ask; it skips the
     * chapter and says why in the summary.
     */
    [[nodiscard]] RenderGate askRenderGate(int projectIndex);

    [[nodiscard]] int     projectIndexForUid(const QString& projectUid) const;   //!< -1 when it is gone.
    //! The project an assistant names, by uid or by name; -1 if none (assistant.cpp).
    [[nodiscard]] int     projectIndexForAssistant(const QString& uidOrName) const;
    //! The tools an AI assistant may call on this window, by group (assistant*.cpp).
    void registerAssistantTools();
    void registerAssistantScriptTools();
    void registerAssistantObjectTools();
    void registerAssistantStyleTools();
    void registerAssistantPageTools();
    void registerAssistantProfileTools();
    void registerAssistantSceneTools();
    //! What the assistant's tools share (assistant.cpp). The answer for a project not found: what there is.
    [[nodiscard]] QJsonObject assistantUnknown(const QString &asked) const;
    //! Why no object may be written now; empty when it may. Asked first: the project's doors would raise a
    //! dialog instead, which the author cannot answer while a session's lock holds.
    [[nodiscard]] QString assistantUnwritable() const;
    //! The project's widget, the door to its objects, opened if it is not.
    Project *assistantDoor(int projectIndex);
    //! The project's page named by its uid or its file name, as its uid; empty when none is.
    [[nodiscard]] QString assistantPage(int projectIndex, const QString &asked) const;
    //! The uids of @p uids that the project does not have.
    [[nodiscard]] QStringList assistantMissing(int projectIndex, QStringList uids) const;
    /**
     * Each page's box on the strip, by its uid, in the fractions of the strip's width an object is placed in (x from
     * the strip's left, y from the page's own top): what turns a place in fractions of a page, the assistant's unit,
     * into an object's placement and back. The render's sizes (layoutPagesFromHeaders(), headers only), as the strip
     * editor is fed, so no strip needs to be open; a page the render would skip has none.
     */
    [[nodiscard]] QHash<QString, QRectF> assistantPageAreas(int projectIndex) const;
    //! The page @p uid of the strip as a render takes it, @p width pixels wide; null when it cannot be read.
    [[nodiscard]] QImage assistantPagePicture(int projectIndex, const QString& uid, int width) const;
    using ObjectsChange = std::function<void(std::vector<Platemaker::Models::StripOverlay> &, Composition::Map &)>;
    //! Changes the project's objects as @p change says, on copies, then applies them as one undo step named
    //! @p undoText, as a hand edit, and lights up @p shown.
    void assistantEdit(int projectIndex, const QString &undoText, const ObjectsChange &change,
                       const QStringList &shown);
    //! @p asked as a file's path, a relative one from the workspace's folder. To be written (@p writing), it must be
    //! inside that folder unless the author lets the assistant write anywhere (McpSettings::writeAnywhere); empty,
    //! with why in @p why, when it may not be written there (assistant_styles.cpp).
    [[nodiscard]] QString assistantPath(const QString &asked, bool writing, QString *why) const;
    //! Opens @p window ("profiles", "presets" or "fonts") for the author to see, on @p item when given: a profile's
    //! id or name, a preset's name, a font's file name. Left open, not waited for. Why not, or empty
    //! (assistant_profiles.cpp).
    QString assistantShowWindow(const QString &window, const QString &item);
    //! A project is **open** while one of its windows (project dock or strip editor) is: shown, floating, or a
    //! tab in a dock group, in front or behind. A closed one is hidden, not destroyed (closeDock), so the
    //! docks' hidden flag *is* the state — read here, never copied.
    [[nodiscard]] bool isProjectOpen(int projectIndex) const;
    //! The open project in front: the one whose window was raised last, while it is still open; -1 for none.
    //! F5, Ctrl+E, the menus' project entries, Ctrl+Z and the status bar all act on this one.
    [[nodiscard]] int currentProjectIndex() const;
    [[nodiscard]] QString activeProjectUid() const;   //!< The project the status bar is speaking about.
    //! Re-picks the project in front after a window of it was closed (or its project removed): @p preferred
    //! while it is still open, else any open project, else none — and points Ctrl+Z at it (at the workspace's
    //! history when there is none).
    void retargetActiveProject(int preferred);

    // --- undo / redo ---
    void setupUndo();   //!< Creates the QUndoGroup + workspace history and wires the Edit-menu actionUndo/actionRedo to it.

    /**
     * \brief Records one undoable **workspace-scope** edit (profile CRUD, project rename, templates)
     *        on the workspace's history (History::k_workspace); nothing if nothing changed. \p mutate does
     *        its own UI refresh / setDirty.
     */
    void commitWorkspaceEdit(const QString& text, const std::function<void()>& mutate);

    /**
     * \brief Authoritative change check: true if the workspace differs from the last
     * captured snapshot. Robust against any action that forgot to setDirty().
     */
    [[nodiscard]] bool isWorkspaceModified() const;

    // --- profile portability helpers (see profiles.cpp) ---

    //! Fills an Import submenu on demand (aboutToShow): Browse, the user library (if any), and
    //! "recent workspace" / "recent bundle" sub-submenus. Each leaf runs importProfilesFlow for that
    //! source. A native menubar submenu, not a QMenu popped from an action handler. @p canvasKind
    //! selects the palette.
    void populateImportMenu(QMenu* menu, bool canvasKind);

    //! Fills an Export submenu on demand: to a bundle file, or to the user library.
    void populateExportMenu(QMenu* menu, bool canvasKind);

    //! Loads @p src (a bundle or a full workspace), cherry-picks, and imports the selection through
    //! WorkspaceEditor::importProfiles into this workspace (fresh ids, so it stays self-contained).
    void importProfilesFlow(bool canvasKind, const QString& src);

    //! Cherry-picks from this workspace's palette of the given kind, then writes a bundle file
    //! (@p toFile) or merges the selection into the user library.
    void exportProfilesFlow(bool canvasKind, bool toFile);

    //! Absolute path of the user's global profile library — a bundle in the OS app-data dir. The
    //! library is purely a GUI convenience: an import source and an export target. The lib stays
    //! app-data-agnostic, so the GUI owns this location. The parent directory is created on demand.
    [[nodiscard]] QString userProfileLibraryPath() const;

    //! Recently used profile-bundle files (QSettings; advisory, never required), most-recent first.
    [[nodiscard]] QStringList recentBundles() const;
    void addToRecentBundles(const QString& path); //!< Adds/promotes a bundle path in the recent-bundles list.

    //! Loads the canvas + output palettes from \p path, which may be a profile bundle
    //! (.platemaker.profiles.json) or a full workspace (.platemaker.json) — distinguished by content.
    //! Shows an error and returns false on failure.
    bool loadProfilesFromFile(const QString&                                   path,
                              std::vector<Platemaker::Models::CanvasProfile>&  canvasOut,
                              std::vector<Platemaker::Models::OutputProfile>&  outputOut);

    //! Merges the given profiles into the user library bundle (upsert by name for each kind, leaving
    //! the other kind untouched), then saves it. Shows an error and returns false on failure.
    bool addToUserLibrary(const std::vector<Platemaker::Models::CanvasProfile>& canvas,
                          const std::vector<Platemaker::Models::OutputProfile>& output);

    // --- recent workspaces (advisory list in QSettings; never required) ---
    [[nodiscard]] QStringList recentWorkspaces() const;     //!< Returns a list of recently opened workspaces.
    //! A recent file's menu label: its name and its folder's, so files of one name in different folders differ.
    [[nodiscard]] static QString recentLabel(const QString &path);
    void addToRecentWorkspaces(const QString &path);        //!< Adds a workspace path to the list of recent workspaces.

    /**
     * \brief Remembers, for the open workspace, which project and strip-editor docks are open and where
     *        (docked, tabbed, floating, their sizes), so reopening it brings them back.
     *
     * Kept in QSettings per workspace file, not in the workspace: it is this machine's screen layout, and
     * moving a dock is not an edit of the comic. Only recent workspaces keep an entry.
     */
    void rememberWorkspaceLayout();
    void restoreWorkspaceLayout();   //!< Reopens the docks rememberWorkspaceLayout() recorded for this workspace, and puts them back.
    void rebuildRecentMenu();                               //!< Rebuilds the "Open Recent Workspace" menu based on the current list of recent workspaces.
    void openRecentWorkspace(const QString &path);          //!< Opens a workspace from the recent workspaces list.
    [[nodiscard]] QString defaultDialogDir() const;         //!< Returns the default directory for file dialogs (last workspace's dir or home dir).
    [[nodiscard]] QString workspaceCacheDir() const;        //!< Returns "<workspace dir>/.platemaker-cache" (thumbnails, render logs); empty when no workspace is loaded.

    // --- project management ---
    void renameProject(int modelIndex);     //!< Prompts the user to rename the project at the given model index and updates the workspace and UI accordingly.
    void duplicateProject(int modelIndex);  //!< Creates a new project seeded from the one at the given model index (its inputs + profile links only — no outputs / output dir).
    void removeProject(int modelIndex);     //!< Removes the project at the given model index from the workspace.
    [[nodiscard]] class QDockWidget *dockForProject(int modelIndex) const;  //!< Returns the QDockWidget for the project at the given model index, or nullptr if not found.
    [[nodiscard]] QString projectUidAt(int modelIndex) const;              //!< The uid of the project at @p modelIndex; empty when there is none.
    [[nodiscard]] int projectIndexOf(const QDockWidget *dock) const;       //!< The model index of the project @p dock shows (by its "projectUid" property); -1 when it is gone, or for no dock.

    // --- project dock management ---
    /**
     * \brief Opens a dock for the project at the given model index.
     * If the dock is already open, it is raised to the front.
     * \param projectIndex The index of the project in the workspace model.
     */
    void openProjectDock(int projectIndex);

    /**
     * \brief Closes the dock for the project at the given model index.
     * If the dock is not open, this function does nothing.
     * \param index The index of the project in the workspace model.
     */
    void closeProjectByIndex(int index);

    /**
     * \brief Toggles the floating state of the dock for the project at the given model index.
     * If the dock is not open, this function does nothing.
     * \param index The index of the project in the workspace model.
     */
    void toggleProjectFloatState(int index);

    /**
     * \brief (Re)wires every dock tab bar so its tabs are closable and route close / double-click to the
     * resolvers below. Idempotent — call it after any change that adds a dock to a tab group (opening a
     * project, tabifying the strip). The workspace, project and strip docks can share one tab bar.
     */
    void wireDockTabBars();

    /**
     * \brief The dock whose tab is at @p index in tab bar @p bar, resolved by window title across the
     * workspace, project and strip docks (a shared tab bar means a raw index into any one list is wrong).
     * \return The matching dock, or nullptr.
     */
    [[nodiscard]] QDockWidget *dockForTabBarTab(const QTabBar *bar, int index) const;

    /**
     * \brief Installs the shared `DockTitleBar` on @p dock and wires its dock-specific behaviour: minimise
     * toggles dock ⇄ detach (docking tabs it beside the Workspace, except the Workspace anchor and the
     * Action column which just re-dock); close routes to closeDock(). Maximise is handled inside
     * DockTitleBar. Used for the Workspace, project, strip and Action docks.
     */
    void installDockTitleBar(QDockWidget *dock);

    //! Closes @p dock the way its kind expects: the Workspace and Action docks hide (reopened via their
    //! menu); a project dock hides too (reopened from the project list). Shared by the tab close and
    //! the custom title bar's close button.
    void closeDock(QDockWidget *dock);

    //! A strip or script view, hosted in its project's tab: brought forward (the project's tab first),
    //! its tab hidden, or asked whether its tab is shown in a project tab that is open.
    void showView(QDockWidget *view);
    void hideView(QDockWidget *view);
    [[nodiscard]] bool isViewOpen(const QDockWidget *view) const;

    // --- strip editor dock (per-project) ---

    /**
     * \brief Opens (or brings forward + refreshes) the continuous strip editor for the project at
     *        @p projectIndex: a page of the project's tab, after Pages and Workflow.
     *
     * Still a QDockWidget, the handle the rest of the window keys by its "projectUid" property, but one
     * with no dock features and no title row, hosted by the Project. Fed the project's inputs; a render's
     * finish hook refreshes an open one. Tracked in m_openStripDocks, closed with the project.
     */
    void openStripEditorDock(int projectIndex);

    //! Gives a modal window that edits workspace data (the profile managers) Ctrl+Z / Ctrl+Y on the
    //! workspace history: the main window's shortcuts do not reach past a modal window.
    void bindWorkspaceHistory(QWidget& window);

    //! The profiles window on its @p tab, and *Templates*, opened on the profile of id @p showId (its row
    //! selected and outlined) when given: the slots open them on nothing, showWorkspaceStep() on a step's profile.
    enum class ProfileKind { Canvas, Output };
    //! The profiles window on @p tab, @p showId outlined: modal from a menu; left open, not waited for, when an AI
    //! assistant opens it (@p modal false). Brought forward when it is open already.
    void manageProfiles(ProfileKind tab, const QString& showId, bool modal = true);
    void manageTemplates(const QString& showId);
    //! Wires a manager, a page of the profiles window, to the workspace: what it shows, where its changes go.
    void setUpCanvasManager(ManageCanvasProfilesDialog& dlg);
    void setUpOutputManager(ManageOutputProfilesDialog& dlg);

    /**
     * \brief Reserves in the window's minimum the room a project and its strip editor take, tabbed as
     *        they open (m_dockRoom).
     *
     * Measured, not configured: a scratch project dock, its strip editor a page of it, is tabbed beside the
     * Workspace, the window's minimum is read off the layout, and it is removed. Called once, before the window shows,
     * so opening a project never has to grow the window (which showed the new part unpainted while the
     * docks were built). Docks set side by side may need more, and still grow it (event()).
     */
    void reserveRoomForDocks();

    //! The open strip dock for the project at @p modelIndex, or nullptr. Keyed by the "projectUid" property.
    [[nodiscard]] QDockWidget *dockForStripEditor(int modelIndex) const;

    //! Reloads @p dock's StripEdit::Editor from its project's current committed output slices (in strip order).
    void refreshStripEditor(QDockWidget *dock);

    // --- members ---
    static constexpr int k_maxRecentWorkspaces = 10;     //!< Maximum number of recent workspaces to track in the menu.
    static constexpr int k_maxRecentBundles    = 10;     //!< Maximum number of recent profile bundles to track.
    static constexpr int k_maxRenderLogs       = 10;     //!< Maximum number of timestamped render logs kept in the workspace cache.
    static constexpr int k_actionDockDefaultWidth = 350; //!< Startup width of the Action right column (also its minimum); changed only by dragging its grip.
    static constexpr int k_actionGripWidth        = 6;   //!< Width of the Action column's left-edge drag handle.
    static constexpr int k_dockedTitleGap         = 2;   //!< A docked dock's gap under its tab.
    static constexpr int k_projectTileSpacing     = 8;   //!< Space around each project tile in the Workspace tab.
    static constexpr int k_compactProgressMaxLength = 200; //!< Longest the collapsed Action column's vertical progress bar grows.
    //! How long a notice stays in the status bar. Long enough to read a sentence, short enough that it is
    //! gone before it becomes furniture — a message that never expires is a badge, and an event is not a
    //! condition.
    static constexpr int k_noticeMs = 6000;

    Ui::MainWindow *ui;                         //!< The UI form generated by Qt Designer (ui_mainwindow.h).
    QList<QDockWidget *> m_openProjectDocks;    //!< Every project dock created this session, open or closed (hidden) — see isProjectOpen().
    QPointer<ManageCanvasProfilesDialog> m_canvasManager;   //!< The canvas profile manager while it is open.
    QPointer<ManageOutputProfilesDialog> m_outputManager;   //!< The output profile manager while it is open.
    QPointer<QTabWidget>                 m_profileTabs;     //!< The profiles window's tabs while it is open.
    QPointer<QDialog>                    m_presetsWindow;   //!< The presets window while it is open.
    QPointer<QDialog>                    m_fontsWindow;     //!< The fonts window while it is open.
    QSize m_dockRoom;                           //!< The window's least minimum, the Action column aside: a project and a strip editor, tabbed (reserveRoomForDocks()).
    QList<QDockWidget *> m_openStripDocks;      //!< Every strip-editor dock created (one per project), open or closed, keyed by the "projectUid" property.
    QWidget *m_actionGrip         = nullptr;    //!< Left-edge drag handle of the fixed-width Action column.
    bool     m_actionGripDragging = false;      //!< True while the Action grip is being dragged.
    int      m_actionGripStartX   = 0;          //!< Global mouse X at grip-drag start.
    int      m_actionGripStartWidth = 0;        //!< Action column width at grip-drag start.
    int      m_actionDockWidth    = k_actionDockDefaultWidth; //!< Current fixed width of the Action column.
    // The Action panel shows either its full content or, collapsed, a narrow column mirroring the job.
    bool           m_actionCollapsed      = false;
    QWidget       *m_actionContent        = nullptr;   //!< The full content (the .ui's), beside the grip.
    QWidget       *m_actionCompact        = nullptr;   //!< The collapsed column.
    VerticalLabel *m_compactActionStatus  = nullptr;   //!< Mirrors textBrowserActionStatus.
    QProgressBar  *m_compactProgress      = nullptr;   //!< Mirrors progressBar, vertically.
    VerticalLabel *m_compactProjectStatus = nullptr;   //!< Mirrors textBrowserProjectStatus.
    QToolButton   *m_compactStop          = nullptr;   //!< Mirrors pushButtonStop.
    QMenu *m_recentMenu = nullptr;              //!< Submenu attached to actionOpen_recent_workspace
    QMenu *m_stripEditorsMenu = nullptr;        //!< Submenu attached to actionStrip_editors, rebuilt on show.
    // Import/Export submenus, attached to the profile actions and (re)populated on aboutToShow.
    QMenu *m_importCanvasMenu = nullptr;    //!< Submenu for importing canvas profiles (Browse, user library, recent workspaces/bundles).
    QMenu *m_importOutputMenu = nullptr;    //!< Submenu for importing output profiles (Browse, user library, recent workspaces/bundles).
    QMenu *m_exportCanvasMenu = nullptr;    //!< Submenu for exporting canvas profiles (to a bundle file or the user library).
    QMenu *m_exportOutputMenu = nullptr;    //!< Submenu for exporting output profiles (to a bundle file or the user library).

    Platemaker::Models::Workspace m_workspace;  //!< The authoritative workspace model (projects, profiles, templates).

    /**
     * \brief Parsed authoring compositions for every project's text/bubble overlays.
     *
     * A cache, not a store: the compositions live inside the overlays' own SVG assets, and are read back
     * from them when a workspace opens. Nothing here is written to disk — an authoring sidecar would be
     * a second copy of what the asset already carries.
     *
     * Kept here rather than on the Project widget because a project has compositions whether or not its dock
     * happens to be open.
     */
    CompositionStore m_overlayCompositions;
    Platemaker::Infrastructure::WorkspaceSerializer m_serializer;   //!< Serializes the workspace model to/from disk.
    std::unique_ptr<WorkspaceLock> m_lock;      //!< The open workspace's folder, held; null when none is open.
    QHash<QString, int> m_workspaceFonts;       //!< The open workspace's `fonts/`, as registered: file name → QFontDatabase id. By name, so it survives a Save As.
    QStringList m_installedFamilies;            //!< The font families installed on this computer, taken before any workspace's are added.
    //! The bubble presets, one store for the application: every strip editor is handed it, so a preset
    //! saved, deleted or imported anywhere is offered everywhere at once. Presets follow the artist, not
    //! the chapter — they live in the application's settings, and a workspace closing does not touch them.
    StripEdit::PresetStore *m_presets = nullptr;
    bool m_takeoverPromptOpen = false;          //!< Keeps the takeover prompt from stacking on itself.

    // Undo/redo: a QUndoGroup holds one history's stack per open project plus the workspace's; the active
    // stack follows the visible tab in the workspace dock area (Ctrl+Z/Ctrl+Y route to it). Depth
    // History::k_depth.
    QUndoGroup* m_undoGroup         = nullptr;  //!< Owns the per-context stacks; provides the Undo/Redo actions.

    /**
     * \brief Every project's history, for the life of the session, keyed by `ProjectItem::uid`.
     *
     * **One stack per project**, covering both the project dock and its strip editor, because both edit
     * one document and the artist edits it in one train of thought. A history per window would make
     * Ctrl+Z reach past the last thing done to undo the one before it, which is a stranger thing to
     * explain than a Ctrl+Z whose effect is in the other window — and that one is answered instead by
     * taking the artist there (see `showDockAttention`). What a step covers is still decided per step:
     * the Project and Lettering scopes each restore one half of the document and leave the other alone.
     *
     * Owned here and never by a dock. Closing a project or its strip editor and opening it again finds
     * the history where it was left: a history that dies with a window is a history the artist loses by
     * tidying up. Keyed by uid rather than by index because removing a project shifts every index after
     * it, and a key that moves is not a key.
     */
    QHash<QString, History*> m_projectHistories;

    //! This project's history, created on first use.
    [[nodiscard]] History* historyFor(int projectIndex);
    //! Forgets a removed project's history — there is nothing left for it to restore.
    void dropHistoryFor(const QString& projectUid);
    History* m_workspaceHistory = nullptr;   //!< Workspace-scope history (profiles, project rename, templates).
    class WorkspaceScope;
    std::unique_ptr<WorkspaceScope> m_workspaceScope;   //!< The workspace's metadata, on m_workspaceHistory.

    // ---- The chapters' manuscripts (scripts.cpp) ----

    /**
     * \brief Every project's script, kept here for the reason the compositions are: a project has one whether or
     *        not its dock is open. Saved with the workspace, beside it in `scripts/`.
     */
    Script::Store m_scripts;
    SceneStore   *m_scenes = nullptr;   //!< The workspace's 3D scenes, for its projects' storyboards.
    class ScriptScope;
    //! A project's script on its own history (History::k_script), so an edit of strip and script is one step.
    QHash<QString, std::shared_ptr<ScriptScope>> m_scriptScopes;
    QFileSystemWatcher* m_scriptWatcher = nullptr;   //!< The scripts and their folders, for edits made outside.
    QTimer*             m_scriptSettle  = nullptr;   //!< Gathers a burst of notifications into one look.

    //! Puts the project @p projectUid's script on its new @p history.
    void attachScript(History* history, const QString& projectUid);

    /**
     * \brief An import being merged into a script that has text: the file, read once, and the script as the arrows
     *        leave it, on a history of its own until *Apply* makes it one step of the project's.
     */
    struct ScriptImport;
    QHash<QString, std::shared_ptr<ScriptImport>> m_scriptImports;   //!< By project uid, while its diff is open.
    //! Opens the diff of the project's script against @p imported, read from @p path.
    void openScriptImport(const QString &projectUid, const QString &path, const Script::Document &imported);
    //! Ends the project's import: @p apply keeps the script the arrows made, as one step; otherwise it is dropped.
    void closeScriptImport(const QString &projectUid, bool apply);
    //! Shows the import @p open in @p dock: the script on the left, the file on the right, each marked.
    void showScriptImport(QDockWidget *dock, const ScriptImport &open, const Script::Strip &strip,
                          const QStringList &files);
    //! Cancels every open import, its docks left as they are: for a workspace that is closing.
    void dropScriptImports();
    //! The undo stack Ctrl+Z reaches in the project's script dock: its import's while one is open.
    [[nodiscard]] QUndoStack *scriptUndoStack(int projectIndex);
    //! Changes the script the project's dock shows (its import's while one is open) by @p change, as one step.
    void editShownScript(const QString &projectUid, const QString &undoText,
                         const std::function<void(Script::Document &)> &change);
    /**
     * \brief The open import's text-box @p text of page-box @p page taken into the script: by its arrow (@p onto -1),
     *        or dropped onto the script's page-box @p onto, before its text-box @p before as near as the order
     *        allows. Refused by the file's order, it says why at the pointer.
     *        @p text -1: page-box @p page only in the file, whole, into the empty page it fills, else after its previous one's pair or at
     *        the end (@p onto -1), or before the script's page-box @p onto.
     */
    void takeFromImport(const QString &projectUid, int page, int text, int onto, int before = -1);
    //! The file's page-box @p page merged into the script's @p onto, whole; refused by the file's order, it says why at the pointer.
    void mergeFromImport(const QString &projectUid, int page, int onto);
    //! The workspace's projects, as their scripts' files need them.
    [[nodiscard]] QList<Script::Store::Project> scriptProjects() const;
    //! Reads every project's script, after the workspace was opened; a file that cannot be read is logged.
    void loadScripts();
    //! Writes the scripts that changed, after the workspace was saved. @return Whether every one was written.
    [[nodiscard]] bool saveScripts();
    //! Watches the scripts folder, its workspace's folder and every script file (a save by replacing drops a watch).
    void watchScripts();
    //! Looks at every script's file once notifications have settled: reloads, ignores our own save, or asks.
    void checkScriptsOnDisk();

    QList<QDockWidget *> m_openScriptDocks;   //!< Every script-editor dock created (one per project), keyed as strip docks are.
    QAction *m_actionScriptEditor = nullptr;  //!< View → Script editor: the current project's.
    PageSwitcher *m_pageSwitcher = nullptr;   //!< The menu bar's switch of the chapter's pages (refreshPageSwitcher()).
    //! Opens the project's script editor as a page of the project's tab, or brings it forward; a comparison of the
    //! strip with the script, which has the editor, ends first.
    void openScriptEditorDock(int projectIndex);
    [[nodiscard]] QDockWidget *dockForScriptEditor(int modelIndex) const;
    //! Shows the project's script in @p dock, made to follow the strip's pages.
    void refreshScriptEditor(QDockWidget *dock);
    //! The project's pages as the script sees them, and with @p words its words; @p fileNames gets each page's file.
    [[nodiscard]] Script::Strip scriptStripOf(int projectIndex, QStringList *fileNames = nullptr,
                                              bool words = false) const;
    //! scriptStripOf() with how tall each page is, for the storyboard: the pictures' headers are read, each once while it is as it was.
    [[nodiscard]] Script::Strip storyboardStripOf(int projectIndex, QStringList *fileNames = nullptr) const;
    /**
     * \brief The *Script* toggle of the project's strip editor: the strip compared with the script (@p on), the
     *        script's editor lent by its dock to the strip editor's diff, or given back. Refused while an import of the
     *        script is open.
     */
    void compareWithScript(const QString &projectUid, bool on);
    //! Each strip diff's link from its strip's zoom to the page-boxes' heights, by project uid.
    QHash<QString, QMetaObject::Connection> m_stripZoomLinks;
    //! Ends the project's comparison of the strip with the script, if it is open: the script's editor back in its dock.
    void endStripDiff(const QString &projectUid);
    //! The diff of the project's strip editor while it compares the strip with the script; nullptr otherwise.
    [[nodiscard]] Diff::View *stripDiffOf(int projectIndex) const;
    //! Shows the project's script in its editor, lent to the strip's diff (@p view), each text-box marked by its state.
    void showStripDiff(QDockWidget *dock, Diff::View *view);
    //! Beside the strip: the author at text-box @p text of page-box @p page selects its words on the strip, or nothing
    //! for a text-box with none. Nothing scrolls.
    void pickOnStrip(const QString &projectUid, int page, int text);
    /**
     * \brief Beside the strip: the pointer on text-box @p text of page-box @p page, or (@p page -1) on absent text
     *        @p absent, marks on the strip the object the gutter joins it to, in step or not; all -1, nothing.
     */
    void hoverOnStrip(const QString &projectUid, int page, int text, int absent);
    /**
     * \brief Beside the strip: which of @p strip's words text-box @p text of page-box @p page carries,
     *        or (@p page -1) absent text @p absent stands for; -1 for none. @p strip is set to the strip compared.
     */
    int stripWordsAt(const QString &projectUid, int page, int text, int absent, Script::Strip &strip);
    //! Words @p words of @p strip selected on @p stripEditor: alone when their object has several, else the object.
    static void selectOnStrip(StripEdit::Editor &stripEditor, const Script::Strip &strip, int words);
    //! Beside the strip: the text-boxes of what is picked on the strip are marked.
    void markStripPicked(const QString &projectUid);
    /**
     * \brief An arrow of the script's text-box @p text of page-box @p page, beside the strip: → (@p right) takes what
     *        the strip says into the script, ← gives the strip what the script says. One step of the project's history.
     */
    void stripArrow(const QString &projectUid, int page, int text, bool right);
    //! The strip's words shown absent from the script, @p absent in their list: added to the script, or kept out of it.
    void stripAbsent(const QString &projectUid, int absent, bool keepOut);
    //! *All →* (@p right): the script takes everything the strip says; *All ←*: the strip takes the script's texts.
    //! Answers how many texts went across; 0: there was nothing to take, and nothing changed.
    int allWithStrip(const QString &projectUid, bool right);
    /**
     * \brief The project's strip given @p changes (texts through their lettering, pages) and a balloon for each text-box
     *        of @p balloons (page-box, text-box, as the script beside @p strip shows them) that has no words: saying
     *        its text on its page, level with it and clear of what is there and of those made before it (or centred
     *        on @p centre, a drop's point in the strip's scene), its words' id written into it. One step named
     *        @p undoText.
     */
    void giveToStrip(int projectIndex, const Script::Strip &strip, const QList<Script::StripChange> &changes,
                     const QString &undoText, const QList<std::pair<int, int>> &balloons = {},
                     std::optional<QPointF> centre = std::nullopt);
    //! Text-box @p text of page-box @p page dropped on bubble @p bubble: said there (StripEdit::Edits::sayOn()), its
    //! words' id written into the text-box. One step.
    void wordsFromScript(int projectIndex, const Script::Strip &strip, int page, int text, const StripEdit::ElementRef &bubble);
    /**
     * \brief Reads a file the author picks and opens its diff against the project's script, an empty one too:
     *        nothing lands unasked. The file is only read. A file that is no script is refused; any other problem
     *        is told with its line.
     */
    void importScript(const QString &projectUid);
    //! What is wrong in a script that was read all the same, one line each: "Line 12: …".
    [[nodiscard]] static QStringList scriptProblems(const QList<Script::Problem> &problems);
    //! Tells the author that @p path is no script (@p error at @p line, in the Action panel) and what follows.
    void warnScriptNotRead(const QString &path, const QString &error, int line, const QString &consequence);
    //! Makes the project's script, as its author asked: a page-box for each page of the strip, or, with none yet, one with
    //! a panel to describe.
    void createScript(const QString &projectUid);
    //! Gives @p project its Storyboard page: the script of the project @p projectUid, its panels laid out on a strip.
    void addStoryboardPage(Project *project, const QString &projectUid);
    //! Where the workspace's 3D scenes are; empty while it is not saved.
    [[nodiscard]] QString scenesFolder() const;
    SceneStore &scenes();   //!< m_scenes, made when first asked for, on the workspace's folder.
    //! Asks for a 3D scene, copies it into the workspace's folder unless it is there, and gives it to panel @p panel.
    void addScene(StoryboardPage *storyboard, int panel);
    //! Shows the project's script on its Storyboard page, while that is in front; it asks again when it comes there.
    void refreshStoryboard(int projectIndex);
    [[nodiscard]] static Storyboard::Shape shapeOfCanvas(const Platemaker::Models::CanvasProfile &profile);
    //! The page the project's chapters are usually drawn on (its first canvas profile's), and every canvas profile there is.
    [[nodiscard]] std::pair<Storyboard::Shape, QList<Storyboard::Canvas>> canvasesOf(int projectIndex) const;
    //! Where the workspace's templates are: the profiles', and a folder of each storyboarded chapter's pages.
    [[nodiscard]] QString templatesFolder() const;
    //! The canvas profile for a page of @p page's width and margins, @p height tall: one there is, the project's own first,
    //! or (with no id) the one to be made, like the project's first.
    [[nodiscard]] Platemaker::Models::CanvasProfile canvasFor(int projectIndex, const Storyboard::Shape &page, int height) const;
    //! The PSD file of each page of @p script's storyboard, and how it stands.
    [[nodiscard]] QList<Storyboard::PageFile> pageFilesOf(int projectIndex, const Script::Document &script) const;
    /**
     * \brief Makes the PSD files of the storyboard's pages @p wanted, and a canvas profile for each size with none.
     *
     * A file is written over only while it is as Platemaker made it; else the new one goes beside it, and the author is
     * told. The files stay when the step is undone, as a template does.
     */
    void makePageFiles(const QString &projectUid, const QList<int> &wanted, bool apart);
    //! The ids of the canvas profiles left from storyboards cut otherwise since (Storyboard::isLeftOver()), a project's first
    //! never among them. None while a script cannot be read: what it needs is not known.
    [[nodiscard]] QStringList unusedCanvasProfiles() const;
    //! The PSD files, under the templates folder, that are no page's any more and are as Platemaker made them.
    [[nodiscard]] QStringList orphanedPageFiles() const;
    //! Lists both over @p parent and removes what the author leaves ticked: the profiles as one step, the files to the
    //! Recycle Bin.
    void removeUnused(QWidget *parent);
    void openPageFiles(const QString &projectUid);   //!< Their folder, in the system's file manager.
    //! Warns while the pages drawn are more than the storyboard's, or of sizes it does not have.
    void refreshStoryboardAdvisory(int projectIndex);
    //! Makes @p script, following the strip's pages, the project's script as one undo step named @p undoText.
    void replaceScript(const QString &projectUid, Script::Document script, const QString &undoText);
    //! Brings the project's storyboard into view and lights up the frames of its @p panels there, and in the script beside
    //! them its text-boxes @p texts, as showScriptChange() does.
    void showStoryboardChange(int projectIndex, const QList<int> &panels, const QList<std::pair<int, int>> &texts, const QColor &colour, int frameMs);
    //! Brings the project's script into view (beside the strip, if the strip shows it there) and lights up its
    //! text-boxes @p texts (page-box, text-box) in @p colour, framed for @p frameMs: a change the author did not
    //! make, shown as it happens.
    void showScriptChange(int projectIndex, const QList<std::pair<int, int>> &texts, const QColor &colour,
                          int frameMs);
    //! Brings the project's strip into view and lights up its objects @p uids in @p colour, framed for @p frameMs:
    //! a change the author did not make, shown as it happens. The selection is left as it is.
    void showStripChange(int projectIndex, const QStringList &uids, const QColor &colour, int frameMs);
    //! The project's page in front, as an assistant names it: "pages", "workflow", "strip" or "script".
    [[nodiscard]] QString frontViewName(int projectIndex) const;
    //! Writes the project's script, with its page numbers and files, to a file the author picks.
    void exportScript(const QString &projectUid);
    //! A dock's title for the project @p name.
    [[nodiscard]] QString scriptDockTitle(const QString &name) const { return tr("Script — %1").arg(name); }

    /**
     * \brief Every standing advisory in the application — conditions, not events.
     *
     * Owned here rather than by the strip editor's framework because the conditions are not a tool's:
     * a tool notices that the grade will not run once you are inside the editor, but the switch that
     * decides it is in the Workflow tab. Whoever can observe a condition raises it.
     */
    Advisories* m_advisories = nullptr;

    /**
     * \brief The status bar's advisory strip — **one** widget holding every chip.
     *
     * One rather than several because `QStatusBar` frames every item it is given, and a frame per chip
     * is a vertical rule between each pair. The same widget class the strip editor hosts along its own
     * bottom edge: the registry always allowed more than one subscriber, and this is the surface.
     */
    AdvisoryBar* m_statusAdvisories = nullptr;
    McpServer*   m_assistant        = nullptr;   //!< Where an AI assistant connects (Preferences → AI assistant).
    QString      m_filesUnwritten;               //!< What a project last said it could not write (Project::filesUnwritten()).
    McpControl*  m_assistantControl = nullptr;   //!< The assistant in control, if any: its colour lights its writes.
    QWidget*     m_assistantBadge   = nullptr;   //!< "MCP enabled" in the status bar, while it listens.

    QString m_workspacePath;                    //!< Path of the currently loaded workspace file (empty if none).
    bool    m_dirty = false;                    //!< Eager flag driving the title-bar asterisk (*)
    QString m_savedSnapshot;                    //!< Serialized workspace at last load/save, used to detect unsaved changes (dirty state). Empty if no workspace is loaded.

    // --- render state (one render at a time, owned here) ---
    Platemaker::Infrastructure::CancellationToken m_cancelToken;    //<! Cancellation token for the current render operation, if any.
    QThread      *m_renderThread        = nullptr;  //!< Thread running the current RenderWorker (if any).
    RenderWorker *m_renderWorker        = nullptr;  //!< The current RenderWorker instance (if any).
    bool          m_rendering           = false;    //!< True if a render operation is currently in progress.
    int           m_renderProjectIndex  = -1;       //!< Index of the project currently being rendered (in m_workspace.projectItems), -1 if none.
    QFutureWatcher<Platemaker::Infrastructure::DiskCheck> m_preflightCheck;  //!< The disk check of the project about to render, run on the thread pool.
    int           m_activeProjectIndex  = -1;       //!< The project whose window was raised last; read through currentProjectIndex(), which checks it is still open.
    QElapsedTimer m_renderTimer;                    //!< Wall-clock timer for the current single render (started in startRender), read for the action-log summary.
    QString       m_lastRenderOutputDir;            //!< Output directory of the most recent render (set in startRender), for the log's "Open output folder" action.

    // Outputs from the previous configuration to delete after a config-change
    // full re-render (set only when the user confirmed the cleanup prompt).
    QStringList   m_renderOrphanCandidates;         //!< List of orphaned output files from the previous configuration.
    QString       m_renderOrphanDir;                //!< Directory containing the orphaned output files.

    // --- batch render state (F6). m_batchTotal == 0 means no batch is in flight. ---
    std::vector<int> m_batchQueue;      //!< Project indices still to render.
    QElapsedTimer    m_batchTimer;      //!< Wall-clock timer for the whole batch (started in onRefreshAllProjects), read in finishBatch.
    int              m_batchTotal = 0;  //!< Number of projects the batch started with.
    QStringList      m_batchOk;         //!< Projects that rendered successfully.
    QStringList      m_batchSkipped;    //!< Projects skipped, each with the reason.
    QStringList      m_batchFailed;     //!< Projects whose render failed.
    //! How the last batch ended, kept past finishBatch() for whoever asks later (an AI assistant's render_status).
    struct BatchOutcome
    {
        QStringList rendered, skipped, failed;
    } m_lastBatch;
    bool m_assistantRendering = false;   //!< The batch in flight was started by an AI assistant: HALT stops it.
    int  m_renderDone = 0, m_renderTotal = 0;   //!< Slices written so far of how many, in the render in flight.

    /** 
     * \brief Why the last project did not render, so the batch can report a useful reason
     * instead of a bare "skipped". Set by startRender() and continueRender(), consumed by recordBatchSkip().
     */
    QString          m_batchSkipReason;

    /** 
     * \brief How a config change (format / slice size / canvas profile) is confirmed before a destructive re-render.
     * 
     * A batch answers once for the whole sweep: asking per project would defeat the point
     * of "refresh everything in one go". The first project that actually hits a config
     * change asks — so a sweep with nothing to confirm stays silent — and its answer
     * promotes the policy to AlreadyConfirmed or DeclineAll for the rest of the run.
     */
    enum class ConfigChangePolicy {
        AskPerProject,     //!< Default (single render) — confirm separately every time.
        AskOnceForBatch,   //!< Batch start: the next config change asks, then decides for all.
        AlreadyConfirmed,  //!< Confirmed for this sweep; proceed without asking again.
        DeclineAll,        //!< Declined for this sweep; skip config-changed projects.
    };

    /** 
     * \brief Reset to AskPerProject by finishBatch(); leaving a batch-wide answer in place would
     *  let a later single render skip the destructive prompt silently.
     */
    ConfigChangePolicy m_configChangePolicy = ConfigChangePolicy::AskPerProject;
};

#endif // MAINWINDOW_HPP
