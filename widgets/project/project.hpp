#ifndef PROJECT_HPP
#define PROJECT_HPP

#include <QWidget>

#include "names.hpp"
#include "overlaystate.hpp"
#include <QList>
#include <QSize>
#include <QStringList>

#include <functional>
#include <memory>
#include <string>
#include <optional>
#include <vector>

#include <platemaker/infrastructure/project_editor/project_editor.hpp>
#include <platemaker/models/workspace.hpp>

#include <QFutureWatcher>
#include <QPointer>

namespace Ui { class Project; }
class QListWidgetItem;
class OutputFormatOptionsWidget;
class QGridLayout;
class QTabWidget;
class QMessageBox;
class History;
class QUndoStack;
class QEvent;
class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;
class QMimeData;
class QUrl;

/**
 * \brief Where an undone or redone step is visible: the part of the project dock it changed, or the strip
 *        editor — the two windows one project is edited from.
 *
 * A project has **one** history covering both, so a step can land in a window, or a tab, the user is not
 * looking at. This is what lets undo take them there. It is not a second history and it is not a filter:
 * every step goes on the one stack in the order it was made, and this only answers "where do I look".
 */
enum class EditScope {
    InputFiles,        //!< The Pages tab's input list: pages added, removed, replaced, reordered.
    CanvasProfiles,    //!< The Pages tab's Canvas Profiles box: profiles linked or unlinked.
    OutputProfile,     //!< The Pages tab's output profile.
    OutputDirectory,   //!< The Pages tab's output directory.
    StripEditor,       //!< Text & bubbles, and the colour grade, which only the strip editor edits.
};

/**
 * \brief The Project class represents a single project within the Platemaker application.
 * It provides a user interface for managing input files, canvas profiles, output profiles,
 * and rendering settings. The class allows users to add, remove, and reorder input files,
 * select canvas and output profiles, configure output format options, and initiate rendering.
 */
class Project : public QWidget
{
    Q_OBJECT

public:
    /**
     * \brief Constructs a Project widget for the specified project index within the given workspace.
     * 
     * Builds the dock's contents for one project.
     * The stack is **owned by MainWindow and lives for the session**. This widget uses it; it does not
     * own it, because a history that dies with a dock is a history the artist loses by tidying up.
     * \param projectIndex The index of the project within the workspace.
     * \param workspace A reference to the workspace containing the project data.
     * \param cacheDir The directory where cached thumbnails and other temporary files are stored.
     * \param history  Everything this project records: inputs, links, profiles, the output directory,
     *                 and text & bubbles. One history, because one document is being edited — an edit
     *                 made in the strip editor and an edit made here are steps in the same session of
     *                 work, and a Ctrl+Z that skips over the last one to undo the one before it is a
     *                 worse surprise than a Ctrl+Z whose effect is in the other window. This project's two
     *                 scopes (History::k_project, History::k_lettering) are on it while the widget lives.
     * \param workspaceHistory Where a workspace-level edit made from this dock is recorded (a canvas
     *                 profile's content, the output format): the workspace's timeline, as profiles are shared.
     * \param parent The parent widget, if any.
     */
    explicit Project(int projectIndex,
                     Platemaker::Models::Workspace& workspace,
                     const QString& cacheDir,
                     History* history,
                     History* workspaceHistory,
                     QWidget *parent = nullptr);
    ~Project();         //!< Destroys the Project widget and cleans up resources.

    void populate();    //!< Populates the UI with the current state of the project, including input files, canvas profiles, output profile selection, format controls, output directory display, and output tiles.

    /**
     * \brief Updates the workspace index this widget refers to. Used when a lower-indexed
     * project is removed and the vector shifts (the widget reads the index live).
     * \param index The new project index.
     */
    void setProjectIndex(int index) { m_projectIndex = index; }

    // --- render UI (driven by MainWindow, which owns the render state) ---
    /** 
     * \brief Sets the rendering state of the project.
     *  flips Render<->Stop + disables output controls
     * \param rendering True if rendering is in progress, false otherwise.
     */
    void setRendering(bool rendering);

    /** 
     * \brief Updates the output tile at the specified index.
     *  live positional update during a render - creates or replaces the tile at row \p index
     * \param index The index of the tile to update.
     * \param name The name of the tile.
     * \param fullPath The full path of the tile.
     */
    void setOutputTile(int index, const QString& name, const QString& fullPath);
    /** 
     * \brief Updates the status of an input tile.
     *  live per-input update during a render - repaints the input tile matching \p filePath (cyan when Processed without a canvas profile)
     * \param filePath The path of the input file.
     * \param status The new status of the input tile.
     * \param renderedWithoutProfile True if the file was rendered without a canvas profile.
     */
    void setInputTileStatus(const QString& filePath, 
                            Platemaker::Models::FileStatus status,
                            bool renderedWithoutProfile = false);
    /**
     * \brief Rebuilds the output tiles from getOutputImages(), each showing its recorded status.
     *
     * Whether a slice is out of sync with the configuration is not recorded; refreshTileStatuses()
     * lays it over the tiles.
     */
    void refreshOutputTiles();

    // --- the pages, with no dialog: the buttons ask first and come here, an AI assistant comes here at once ---
    //! Adds @p files as pages after the others, as *Add files…* does: one undo step.
    void addPages(const QStringList& files);
    //! The objects anchored to a page that would go, were only @p remainingPaths kept.
    [[nodiscard]] QStringList objectsOnPagesGone(const std::vector<std::string>& remainingPaths) const;
    //! Keeps only the pages @p remainingPaths, in their order, as a removal does once answered: one undo step named
    //! @p undoText, which deletes the objects anchored to the pages that go when @p deleteThem, else leaves them
    //! unanchored. Files on disk are not touched.
    void removePages(const std::vector<std::string>& remainingPaths, const QString& undoText, bool deleteThem);
    //! Puts the pages in the order of @p uids, every page's once, as a drag does: one undo step. False, and nothing
    //! changed, when @p uids is not every page's.
    bool reorderPages(const std::vector<std::string>& uids);
    /**
     * \brief Sets the project's profiles with no dialog: its canvas profiles to exactly @p canvasIds and its output
     *        profile to @p outputId (empty: the workspace's default), each only when given; one undo step.
     * \return What could not be set, one line each: a canvas profile of the same size as one linked, an id that
     *         names no profile.
     */
    QStringList assignProfiles(const std::optional<std::vector<std::string>>& canvasIds,
                               const std::optional<std::string>& outputId);
    //! Lights up the tiles of the pages @p uids in @p colour, framed for @p frameMs (Flash), scrolled to the first.
    void flashPages(const QStringList& uids, const QColor& colour, int frameMs);

    /**
     * \brief Persist a settled colour-correction edit onto this project as one undoable step named
     *        @p undoText (also refreshes the workflow map).
     *
     * The name comes from the caller, which knows what was done — an adjustment moved or removed, a page
     * excluded — rather than being guessed here from a before-and-after that cannot tell those apart.
     *
     * A neutral grade is no grade, so this is also how every adjustment comes off at once: the workflow
     * card's "−" passes a neutral grade that **keeps the page exclusions**, which are each page's own
     * decision and apply again the moment the strip is graded again. There is no separate toggle that could
     * leave a grade parked where the render would not run it.
     *
     * Called by MainWindow on StripEdit::Editor::colourCorrectionCommitted, and by the workflow card.
     * \param cc The new colour correction to apply.
     * \param undoText The text to display for the undo action.
     */
    void applyColourCorrection(const Platemaker::Models::ColourCorrection& cc, const QString& undoText);

    // --- text & bubble overlays -------------------------------------------------------------
    /**
     * \brief Where the workspace file lives — the root of `overlays/`.
     *
     * Set by MainWindow, and re-set after "Save as": the assets a project references have to follow
     * the workspace they belong to, or a moved workspace renders bubbles from the old directory.
     * 
     * \param path The path to the workspace file.
     */
    void setWorkspacePath(const QString& path) { m_workspacePath = path; }

    /**
     * \brief Asked before any file is written to the workspace folder — false once another computer has
     *        taken the folder over (see WorkspaceLock).
     *
     * A predicate rather than the lock itself: whether the folder is still ours, and what the user is told
     * when it is not, are the main window's, which holds the lock for every project at once.
     */
    void setWriteGuard(std::function<bool()> guard) { m_writeGuard = std::move(guard); }

    //! How many pages the project's script has, -1 when it has none, and how many panels: the scripts are MainWindow's.
    void setScriptFacts(int pages, int panels);

    /**
     * \brief Adopts this project's authoring compositions (read back from its assets).
     * \param compositions The map of compositions to adopt.
     */
    void setCompositions(Composition::Map compositions);

    /**
     * \brief Re-writes the SVGs of the overlays a restored step changed, from their compositions.
     *
     * Undo and redo restore what each bubble *says*, but a bubble overwrites its own asset file rather
     * than leaving one behind per edit — so the file on disk still holds whatever the step being undone
     * wrote. Re-emitting from the restored compositions puts the two back in agreement.
     *
     * **Only \p uids, plus any overlay whose file is missing.** Re-emitting is not free of consequence:
     * the lettering is outlined through `QFont`, so a bubble whose font is not installed would be re-set
     * in a stand-in — and rewriting every bubble on every undo re-set bubbles the step never touched.
     *
     * \param uids The overlays whose composition the step changed: one it only moved keeps its file.
     */
    void rewriteOverlayAssets(const QStringList& uids);
    //! Each overlay's content (StripOverlay::content) from its composition: what the workspace saves.
    void storeContents();
    //! What in this dock shows the lettering, after a lettering edit or undo: the workflow map, the outputs' staleness.
    void refreshLetteringViews();
    //! Tells the artist which bubble files could not be written, if any: the render reads them as they were.
    void warnUnwritten(const QStringList& files);
    //! Says @p why bubbles were not written, filesUnwritten() and a message box that blocks nothing, one for
    //! all: an AI assistant's tools would wait for its OK.
    void tellUnwritten(const QString& why);

    /**
     * \brief Returns the map of compositions associated with this project.
     * \return The composition map.
     */
    [[nodiscard]] const Composition::Map& compositions() const { return m_compositions; }

    /**
     * \brief Registers a newly drawn bubble: writes its SVG, then lets the library inventory the file.
     *
     * The library mints the uid, hashes the file and dedups identical content, so creation goes through
     * `ProjectItem::addOverlay()` rather than being assembled here. One undo step.
     *
     * \param xFrac,yFrac    Top-left as fractions of the render's target width — page-relative to the
     *                       anchor page's top edge.
     * \param wFrac          The artwork's rendered width in that same unit.
     * \param anchorInputUid The input page the bubble rides on.
     */
    void createOverlay(const Composition& composition, double xFrac, double yFrac, double wFrac,
                       const QString& anchorInputUid);

    /**
     * \brief Registers artwork the author drew elsewhere as an overlay, exactly as it is.
     *
     * The file is copied into the workspace's `overlays/` under its content hash — never referenced
     * where it was found, so the workspace stays self-contained and moving it does not break a bubble.
     *
     * No composition is created, and that is the point: with no `pm:*` parameters the overlay is a
     * **flat asset**, drawn from the file and placed, moved and scaled like any other bubble, but not
     * re-typable. That case already exists for a bubble whose parameters were lost, so importing needs
     * no separate kind of overlay — it is the same one, arrived at deliberately.
     * 
     * \param sourceFile The file to copy into the workspace.
     * \param xFrac,yFrac Top-left as fractions of the render's target width — page-relative to the anchor page's top edge.
     * \param wFrac       The artwork's rendered width in that same unit.
     * \param naturalSize The artwork's natural size, so the library can scale it to the target width and preserve its aspect ratio.
     * \param anchorInputUid The input page the bubble rides on.
     */
    void importOverlayPicture(const QString& sourceFile, double xFrac, double yFrac, double wFrac,
                              QSize naturalSize, const QString& anchorInputUid);

    /**
     * \brief Stores a complete new overlay state — move, restyle, delete, reorder or mute — as one
     *        undo step, re-writing the assets whose composition changed.
     * 
     * An overlay with no uid is a new one (a balloon split in two): its SVG written from the next of @p created,
     * then registered through `ProjectItem::addOverlay()`, which mints its uid, in the same step and at its place
     * in the order. Refused whole when one of them cannot be written.
     *
     * \param overlays The new overlays, in the order they are drawn.
     * \param compositions The new compositions for those overlays, keyed by `StripOverlay::uid`.
     * \param groups The new overlay groups.
     * \param undoText The text to display for the undo action. Empty: only a group's fold changed — kept, no step,
     *                 not marked modified.
     * \param created The compositions of the overlays with no uid, in their order.
     */
    void applyOverlays(std::vector<Platemaker::Models::StripOverlay> overlays,
                       Composition::Map                                  compositions,
                       std::vector<Platemaker::Models::OverlayGroup>    groups,
                       const QString&                               undoText,
                       const QList<Composition>&                    created = {});

    /**
     * \brief Deletes the overlays @p uids, with their compositions, as one undo step. Through
     * \brief applyOverlays(), the same door every other overlay edit goes through.
     * \param uids The UIDs of the overlays to delete.
     * \param undoText The text to display for the undo action.
     */
    void deleteOverlays(const QStringList& uids, const QString& undoText);
    /**
     * \brief Recreates the groups the overlays name and the project does not hold, as one undo step
     *        (`Document::restoreMissing()`), through applyOverlays(). Nothing when none is missing.
     * \param undoText The text to display for the undo action.
     */
    void restoreMissingGroups(const QString& undoText);
    /**
     * \brief Rebuilds the palette-derived views (canvas list, output combo, format controls) after a
     * workspace-level profile edit.
     * 
     * rebuilds the palette-derived views (canvas list, output combo, format controls) after a workspace-level profile edit — see MainWindow::workspaceChanged
     */
    void refreshProfileViews();



    // --- Undo / redo ---
    // Everything this project records goes on one History (history.hpp); MainWindow owns it, adds its stack
    // to a QUndoGroup and makes it active while either of this project's docks is in front. Workspace-scope
    // edits triggered from here (canvas-profile *content* edit, output-format edit) go on the workspace's.
    /**
     * \brief Returns the undo stack associated with this project.
     * \return A pointer to the QUndoStack used for undo/redo operations in this project.
     */
    [[nodiscard]] QUndoStack* undoStack() const;
    /**
     * \brief Applies a snapshot of the project state, restoring everything **except** the overlays.
     * \param snapshot ProjectEditor::snapshot() of the project, its overlays left out (the Project scope's).
     * \param scope    Where the step is seen; announced through historyStepApplied().
     */
    void applyProjectSnapshot(const QString& snapshot, EditScope scope);

    /**
     * \brief Brings the tab holding the part of this dock @p scope names to the front and outlines that
     *        part — **always**, as a row is: the dock may be in front, the tab or the box not.
     *        Nothing for StripEditor, which is not this dock.
     */
    void showStep(EditScope scope);

    /**
     * \brief Hosts @p view as a page of this project's tabs, after its own (Pages, Workflow): the
     *        chapter's strip and script live in the chapter's tab. The tab takes ownership of @p view.
     */
    void addView(QWidget* view, const QString& title);
    void showView(QWidget* view);   //!< Shows @p view's tab and brings it to the front.
    void hideView(QWidget* view);   //!< Hides @p view's tab; the first page takes the front if it had it.
    [[nodiscard]] bool isViewShown(const QWidget* view) const;   //!< Whether @p view's tab is shown.
    [[nodiscard]] bool showsOwnPage() const;   //!< Whether one of its own pages, not a hosted view, is in front.
    [[nodiscard]] QWidget* frontPage() const;   //!< The page in front: one of its own (named), or a hosted view.
    void showOwnPage(const QString& name);      //!< Brings its own page named @p name to the front; none: nothing.
    //! @p page, the chapter's storyboard, as its first page. It is made by whoever keeps the script it shows.
    void setStoryboardPage(QWidget* page);
    //! What its own pages are named (showOwnPage()).
    static constexpr char k_storyboardPage[] = "tabStoryboard", k_pagesPage[] = "tabInput", k_workflowPage[] = "tabWorkflow";
    [[nodiscard]] QTabWidget* pages() const;    //!< Its pages, for a switcher shown in place of their tab bar.
    [[nodiscard]] QList<QWidget*> ownPages() const;   //!< Its own pages, in order (Storyboard, Pages, Workflow), before any view.
    //! Shows or hides its own tab bar: hidden while a switcher elsewhere stands in for it (PageSwitcher).
    void setPageTabsShown(bool shown);

    /**
     * \brief Returns the state of the strip overlays and their compositions.
     * \return The overlay state.
     */
    [[nodiscard]] OverlayState overlayState() const;
    /**
     * \brief Restores the overlay state.
     * \param state The overlay state to restore.
     */
    void restoreOverlayState(const OverlayState& state);

protected:
    /**
     * \brief Intercepts drag/drop on the input list's viewport so images (or folders) dropped from
     * the file manager are added via the same path as Add files / Add from directory. Internal
     * reorder drags (which carry no file URLs) fall through to the list's own InternalMove handling.
     * 
     * \param watched The object being watched for events.
     * \param event The event being filtered.
     * \return True if the event was handled, false otherwise.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

    /**
     * \brief Whole-widget drop target: images / folders dropped **anywhere** on the project panel
     * (not only on the input tile list) are added via the same path as Add files / Add from directory.
     * Drops that land directly on the input list are still handled by eventFilter() (so its InternalMove
     * reorder keeps working); these three catch every other area of the panel.
     */
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

signals:
    void ownPageShown();   //!< One of its own pages came to the front, by a change of its tabs.
    void pagesChanged();   //!< A page was added, shown or hidden: the tabs a switcher shows are not those any more.
    void projectModified();                         //!< emitted when the project is modified (inputs, outputs, profiles, etc.)
    void renderToggleRequested(int projectIndex);   //!< Render/Stop button clicked
    //! Open the strip editor for this project, arming @p toolId there; an empty id keeps the armed tool.
    void viewStripRequested(int projectIndex, const QString& toolId);
    void scriptRequested(int projectIndex);   //!< Open the project's script in its own editor.
    void filesUnwritten(const QString& why);  //!< Bubbles' files could not be written; the artist is told as well.
    void syncRequested(int projectIndex);     //!< Open the strip editor, comparing the strip with the script.

    /**
     * \brief A workspace-level edit was made from this project dock (canvas-profile content edit,
     *        output-format edit). Carries the WorkspaceEditor::snapshotMeta strings from before/after
     *        the edit so MainWindow can push it onto the workspace undo stack.
     * \param text The text to display for the undo action.
     * \param before The workspace metadata snapshot before the edit.
     * \param after The workspace metadata snapshot after the edit.
     */
    void workspaceEdited();

    /**
     * \brief This project's authoring compositions changed — MainWindow folds them back into its per-project cache.
     * Always followed by projectModified(), which is what refreshes the views (the strip editor among them).
     * \param compositions The new composition map for this project.
     */
    void compositionsChanged(const Composition::Map& compositions);

    /**
     * \brief A step was undone or redone: @p scope says which dock shows the difference, and @p uids
     *        names the objects it touched (empty for a project-scope step, which has none).
     *
     * Emitted only by the restores, never by the edit that created the step: an edit is already on
     * screen where it was made. MainWindow uses it to raise that dock, so a step taken in the window
     * the user is not looking at cannot pass as "Ctrl+Z did nothing", and to select what changed, so
     * a step whose effect is small cannot pass for nothing either.
     *
     * **Emitted before the state goes out to the views**, because the selection is armed on the editor
     * and consumed by the feed that follows.
     * 
     * \param scope The scope of the edit that was undone or redone (the part of the project dock, or StripEditor).
     * \param uids The UIDs of the objects touched by the edit (empty for a project-scope edit).
     */
    void historyStepApplied(EditScope scope, const QStringList& uids);

private slots:
    void onAddFromDirectory();                      //!< Slot for when the "Add Inputs from Directory" button is clicked. Opens a QFileDialog to select a directory and adds all image files from that directory to the input list.
    void onAddFiles();                              //!< Slot for when the "Add Input Files" button is clicked. Opens a QFileDialog to select image files and adds them to the input list.
    void onClearInputs();                           //!< Slot for when the "Clear Inputs" button is clicked. Clears all input files from the list after confirmation.
    void onApplySort();                             //!< Slot for when the "Apply Sort" button is clicked. Sorts the input files based on the selected sorting option (name, date created, or date modified).
    void onRowsMoved();                             //!< Slot for when rows in the input list are moved (drag-and-drop). Updates the order of the input files in the workspace accordingly.
    void onInputContextMenu(const QPoint& pos);     //!< Slot for when the user right-clicks on the input list. Displays a context menu with options to move selected tiles up or down, or delete them.
    void onTileMoveUp(const QString& filePath);     //!< Slot for when user clicks the move-up button on a tile. Swaps its order with the previous tile.
    void onTileMoveDown(const QString& filePath);   //!< Slot for when user clicks the move-down button on a tile. Swaps its order with the next tile.
    void onAssignCanvasProfiles();                  //!< Slot for the "Assign Canvas Profiles" button. Lets the user pick an unassigned workspace canvas profile to link to this project.
    void onCanvasProfileDoubleClicked(QListWidgetItem* item);   //!< Slot for double-clicking an assigned canvas profile. Opens CanvasProfileDialog to edit it in place.
    void onOutputProfileChanged(int index);         //!< Slot for when the output profile combo box selection changes. Updates the project's outputProfileId and refreshes the format controls.
    void onSelectOutputDir();                       //!< Slot for the "Select Output Directory" button. Opens a directory picker and stores the chosen path as the project's output directory.
    void onClearOutputDir();                        //!< Slot for the "Clear Output Directory" button. Clears the project's configured output directory.
    void onOpenOutputDir();                         //!< Slot for the "Open Output Directory" button. Opens the output directory in the system file explorer.
    void onFormatOptionsEdited();                   //!< OutputFormatOptionsWidget::edited → write back
    void onRefreshFiles();                          //!< Re-scan inputs+outputs on disk, refresh statuses/tiles

private:
    class ProjectScope;
    class LetteringScope;

    void addImageTile(const Platemaker::Models::InputFile& file);           //!< Creates an ImageTile widget for an input file and inserts it into the input list.
    void addOutputImageTile(const Platemaker::Models::OutputFile& file);    //!< Creates an ImageTile widget for an existing output file and inserts it into the output list.
    void addInputPaths(const QStringList& newPaths);                        //!< Merges new paths with the existing inputs (order-preserving, de-duplicated) and re-scans them.

    /**
     * \brief Asks for a replacement for the input at @p currentPath and swaps it in, **keeping the page**.
     *
     * The operation for "I have a newer scan of page 4". Removing the input and adding the new file
     * would mint a new uid and strand every object anchored to the old one; this keeps the uid, so
     * nothing unanchors, because anchoring was never about the file.
     * 
     * \param currentPath The path of the input file to be replaced.
     */
    void replaceInput(const QString& currentPath);

    /**
     * \brief Removes every input not in @p remainingPaths, after asking — and says what it strands.
     *
     * Both ways of removing inputs come through here, so neither can forget the question. When objects
     * are anchored to a page being removed, the confirmation says how many and offers to delete them
     * in the same step: one click, one undo, though it is two kinds of edit underneath. Keeping them is
     * the default, because they are not lost — they wait, unanchored, for a page to be given back.
     *
     * \param question  The confirmation's first sentence, specific to the caller.
     */
    void removeInputs(const std::vector<std::string>& remainingPaths, const QString& title,
                      const QString& question, const QString& undoText);
    void addDroppedUrls(const QList<QUrl>& urls);                           //!< Turns dropped file/folder URLs into image paths (folders scanned like Add from directory) and adds them as one undo step.
    /**
     * \brief Rebuilds the "Workflow" tab's pipeline map from the current project: StageCards in three
     * columns that double as a launchpad. The pages run Inputs → Margin crop → Colour correction →
     * Resize → Slice; Text & bubbles and the Script meet in Sync strip; both lines meet in Overlay, then
     * Output. Fixed stages jump to the Pages tab; Colour correction, Text & bubbles, Sync strip
     * and Overlay open the strip editor; Script opens the script's editor. Called from populate().
     */
    void refreshWorkflowMap();

    void refreshCanvasProfilesList();      //!< Rebuilds listWidgetCanvasProfiles from the project's assigned canvas profile IDs.
    void refreshOutputProfileCombo();      //!< Repopulates comboBoxOutputProfile from the workspace's output profiles, selecting the project's current one.
    void refreshOutputDirectoryDisplay();  //!< Updates textOutputDirectory to show the project's current output directory.
    void refreshFormatControls();          //!< Reflects the selected output profile in m_formatOptions (or disables it if none selected).

    /**
     * \brief Repaints every input and output tile in place: its recorded status, or "Out of sync" where
     * the configuration has moved on since the render, with the reason in its tooltip.
     *
     * The verdict comes from the library (ProjectItem::detectFileStaleness()) on every call, never from
     * a stored status, so an edit and its undo are both shown without anything to reset. Only the status
     * line and border change; thumbnails are not reloaded.
     */
    void refreshTileStatuses();


    /**
     * \brief Records one undoable **project-scope** edit onto this project's history: the
     *        History::k_project scope, through History::edit() (a no-op edit records nothing).
     * \param text   Short label for the operation (shown in the undo action's text).
     * \param mutate The operation to perform (add / clear / reorder / sort / link / output selection /
     *               output dir). It still does its own populate()/projectModified().
     * \param scope  Where undoing it takes the artist: the part of the project dock it changed, or the
     *               strip for the colour grade, which lives there.
     */
    void commitEdit(const QString& text, const std::function<void()>& mutate, EditScope scope);

    /**
     * \brief Records one undoable **text & bubbles** edit — same history, other scope
     *        (History::k_lettering).
     *
     * The same bracket as commitEdit() over a much smaller state, which is the reason the two are
     * separate scopes: restoring the lettering does not have to reload the project, and neither can
     * tread on the other's half. Which half an operation belongs to is decided by what it changes, not
     * by which window it was triggered from: clearing every bubble is a project-dock button and still
     * belongs here.
     */
    void commitOverlayEdit(const QString& text, const std::function<void()>& mutate);

    /**
     * \brief Records one undoable **workspace-scope** edit triggered from this dock onto the workspace
     *        timeline (canvas-profile content edit, output-format edit).
     *
     * Records \p mutate on the workspace's History (History::k_workspace) and, if anything changed,
     * emits workspaceEdited so MainWindow refreshes what shows the workspace.
     */
    void commitWorkspaceEdit(const QString& text, const std::function<void()>& mutate);

    /**
     * \brief Checks this project's files on disk in the background, every file at once on Qt's pool,
     *        and repaints the tiles in place when the results are in.
     *
     * The files are looked at by ProjectEditor::checkOnDisk(), which touches no project, so the threads
     * share nothing with the model; the results are applied here, on the UI thread, by
     * ProjectEditor::applyDiskChecks(), which ignores any that the project has moved on from. Until
     * then each tile shows its last known status. A newer check supersedes one still running.
     *
     * \param outputsOnly Check only the slices (Refresh files): an input with no result is left as it
     *        is, its status being the last render's.
     */
    void checkFilesOnDisk(bool outputsOnly = false);
    void onFilesCheckedOnDisk();   //!< Applies a finished checkFilesOnDisk() and repaints the tiles.

    Ui::Project* ui;                                        //!< Qt Designer-generated UI for this widget.
    QPointer<QMessageBox> m_unwrittenBox;                   //!< tellUnwritten()'s, while it is open.
    int m_projectIndex;                                     //!< Index of this project within m_workspace.projectItems (kept in sync via setProjectIndex()).
    Platemaker::Models::Workspace& m_workspace;             //!< Reference to the workspace owning this project's data.
    QString     m_workspacePath;                            //!< Workspace file path — the root of overlays/.
    std::function<bool()> m_writeGuard;                     //!< See setWriteGuard(); unset means always.
    QFutureWatcher<Platemaker::Infrastructure::DiskCheck> m_diskCheck; //!< The running checkFilesOnDisk(), if any.
    std::string m_diskCheckProjectUid;                      //!< The project it was started for: the results apply to that one only.

    //! Whether a file may be written to the workspace folder now.
    [[nodiscard]] bool mayWrite() const { return !m_writeGuard || m_writeGuard(); }
    Composition::Map m_compositions;                                //!< The compositions of this project's overlays, by uid.
    QString m_cacheDir;                                     //!< Directory where cached thumbnails and other temporary files are stored.
    OutputFormatOptionsWidget* m_formatOptions = nullptr;   //!< Shared widget for editing the selected output profile's format/options.
    QGridLayout* m_workflowGrid = nullptr;                   //!< The Workflow tab's StageCards (built in the ctor, rebuilt by refreshWorkflowMap()).
    int          m_scriptPages  = -1;                        //!< See setScriptFacts().
    int          m_scriptPanels = 0;
    QWidget*     m_storyboardPage     = nullptr;                   //!< See setStoryboardPage().
    // Owned by MainWindow and alive for the session — see the constructor.
    QPointer<History> m_history;            //!< This project's whole history.
    QPointer<History> m_workspaceHistory;   //!< The workspace's, for the workspace-level edits made here.
    std::unique_ptr<ProjectScope>   m_projectScope;     //!< On m_history while this widget lives.
    std::unique_ptr<LetteringScope> m_letteringScope;   //!< Likewise.
};

#endif // PROJECT_HPP
