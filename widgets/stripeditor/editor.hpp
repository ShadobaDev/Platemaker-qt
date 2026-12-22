#ifndef STRIPEDIT_EDITOR_HPP
#define STRIPEDIT_EDITOR_HPP

#include <QWidget>
#include <functional>
#include <QHash>
#include <QList>
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QRectF>
#include <QSize>
#include <QString>

#include "objects/selection.hpp"
#include "objects/striplayout.hpp"
#include "canvas/pagesource.hpp"
#include "composition.hpp"
#include "names.hpp"
#include "toolrail/toolregistry.hpp"

#include <platemaker/core/processing_pipeline/processing_pipeline.hpp>
#include <platemaker/models/canvas_profile.hpp>
#include <platemaker/models/output_profile.hpp>
#include <platemaker/models/processing_steps.hpp>
#include <platemaker/models/project_item.hpp>

#include <string>
#include <vector>

class QAbstractScrollArea;
class QGraphicsView;
class QToolButton;
class QGraphicsScene;
class QGraphicsItem;
class QGraphicsLineItem;
class QSpinBox;
class QEvent;
class QResizeEvent;
class QAction;
class QButtonGroup;
class QGraphicsRectItem;
class QDropEvent;
class QListWidgetItem;
class AdvisoryBar;
class Advisories;

class QGraphicsObject;

namespace Ui { class Editor; }
namespace Diff { class View; }

class QMimeData;

namespace StripEdit {

class PictureToolOptions;

class CanvasInput;
class ColourPair;
class ToolOptionsStack;
class ToolRail;
class GradeToolOptions;
class ObjectState;
class ObjectMenu;
class ObjectStack;
class ObjectStateStack;
class StripState;
class PresetStore;
class BubbleToolOptions;
class ObjectController;
class Placement;
class MaskGesture;
class MaskToolOptions;
class CensorToolOptions;

/**
 * \brief Continuous "infinite strip" editor for a project — the authoring surface for the optional
 *        processing steps (colour grade now, text/bubble overlays next).
 *
 * ## The strip is built from the INPUTS, not from the rendered output
 * The editor stacks the project's *input pages*, each put through the library's page domain
 * (EXIF-upright → canvas-profile margin crop → scale to the output's target width) by
 * `ProcessingPipeline::layoutPagesFromHeaders` / `decodePageToRgba`. It never reads the committed
 * output slices.
 * Three things follow, and they are the whole reason for the design:
 *  - **It works before the first render.** There is nothing to view otherwise, and a grade has to be
 *    authored before it is baked, not after.
 *  - **The grade is applied relative to the input**, so rendering the project does not change what the
 *    editor shows. Feeding on committed output meant the render baked the grade in and the preview then
 *    graded it a second time.
 *  - **Per-page exclusions are expressible.** The unit of work here is the page, exactly the unit the
 *    grade's `excludedInputUids` addresses; an output slice can straddle an excluded and an included
 *    page, so on that feed the exclusion has no meaning at display time.
 *
 * Slices are deliberately absent: they are an *output* product (files to publish). An editor draws a
 * continuous strip and hides the joins anyway, so cutting the preview into them would buy nothing. The
 * slice grid still matters to the author — that is what the seam guides draw, at every slice height.
 *
 * ## Rendering: one item, no seams
 * The strip is a *single* graphics item (StripItem, `canvas/stripitem.hpp`) that draws each page as its
 * own image.
 * One item per page would leave a 1px hairline at every join — QGraphicsView clips and rounds each
 * item's edge independently, so at fractional zoom the boundaries fall between device pixels and the
 * background shows through. Drawing all pages through one item removes that seam at any zoom.
 *
 * ## Memory: proxy + async page build + prefetch
 * A scaled page is far bigger than a slice (~16 MB at 800×5120), and a chapter has many, so pages are
 * brought online lazily:
 *  - **StripLayout** comes from `layoutPagesFromHeaders` — a header read per page, no pixels decoded.
 *  - **Proxy tier:** the input page's thumbnail from the lib ThumbnailCache the Input tab already warms
 *    (reused, not reinvented) — drawn instantly so a page is never blank.
 *  - **Sharp tier:** the page is built through the real page domain on a worker thread, only for pages
 *    in view plus a prefetch margin, and kept in a memory-capped LRU cache. Off-screen pages are
 *    evicted, so RAM tracks the viewport, not the chapter length.
 *
 * ## What lives where
 * The editor is the shell: the canvas, the tools and the panels around them. The rest is delegated:
 *  - **ObjectController** — everything placed on the strip: objects, the object list, selection, the
 *    object menu, placement. Its header has a map of its own.
 *  - **PageSource** — the page memory above (proxy, sharp, graded).
 *  - **toolregistry** — the rail as a table; **panels/** — the surfaces (tool options, object and strip
 *    state, grade); **properties/** — one editor per property group, placed by those panels.
 *
 * In the .cpp, in order: the **constructor** builds the rail from tools(), registers each tool-options
 * page under the key a tool row names (a page nobody registered asserts), and wires the panels;
 * **setTool()** applies a row — drag mode, cursor, options page; then the grade, the scene and its
 * seams, **lazy page build** and **zoom**. A press, drag or drop on the strip is CanvasInput's
 * (`canvas/canvasinput.hpp`), which routes it by the armed tool's `ToolKind` and reports what belongs
 * to another region; the constructor wires those reports. Extending any of it: docs/SPECIFICATION.md, "Extending the strip editor".
 */
class Editor : public QWidget
{
    Q_OBJECT

public:
    /**
     * \brief Creates the editor.
     * \param presets The application's bubble presets — one store for every editor, so a preset saved or
     *                imported anywhere is offered everywhere at once. Not owned; it outlives the editor.
     * \param parent  The parent widget.
     */
    explicit Editor(PresetStore& presets, QWidget *parent = nullptr);
    /**
     * \brief Destroys the editor.
     */
    ~Editor() override;

    /**
     * \brief Feeds the project's input pages and rebuilds the strip.
     *
     * Lays the strip out through `ProcessingPipeline::layoutPagesFromHeaders`, which reads each page's header
     * and decodes nothing; pixels are built lazily, per page, off the UI thread. Pages the render would
     * skip (missing or unreadable) are dropped here exactly as the render drops them, so the preview's
     * page offsets match what a render produces.
     *
     * \param inputs           The project's inputs in strip order (`ProjectItem::inputsInOrder()`).
     * \param outProfile       The project's resolved output profile — supplies the target width every
     *                         page is scaled to, and the slice height the seam guides mark.
     * \param canvasProfiles   The workspace's canvas-profile palette (margins).
     * \param canvasProfileIds The profiles linked to this project, in priority order.
     * \param cacheDir         Workspace `.platemaker-cache` for the proxy thumbnails (empty → no
     *                         proxies; pages show a neutral placeholder until their build arrives).
     */
    void setPreviewSource(const std::vector<Platemaker::Models::InputFile>&     inputs,
                          const Platemaker::Models::OutputProfile&              outProfile,
                          const std::vector<Platemaker::Models::CanvasProfile>& canvasProfiles,
                          const std::vector<std::string>&                       canvasProfileIds,
                          const QString&                                        cacheDir);

    //! The zoom shown, 1.0 for 100%. The workspace's layout keeps it between sessions.
    [[nodiscard]] double zoom() const { return m_zoom; }
    void applyZoom(double z);   //!< Sets the absolute zoom factor (clamped) and updates the % label.

    /**
     * \brief Selects the tool with registry id @p id: rail button, options page, drag mode, cursor.
     *
     * Everything this does it reads off that tool's row in `tools()`, which is what lets a tool be
     * added without this class hearing about it.
     * 
     * \param id The tool's registry id.
     */
    void setTool(const QString& id);

    //! Selects the strip itself, the subject of a grade.
    void selectStrip();

    /**
     * \brief Feeds the project's text/bubble overlays and their compositions.
     *
     * Overlays are placed in the **page domain**: each carries the uid of the input page it rides on
     * (`StripOverlay::anchorInputUid`) plus an offset from that page's top, and this editor resolves the
     * pair against the strip it just laid out — the same arithmetic `ProcessingPipeline::run()` does, so
     * the preview cannot disagree with the render about where a bubble lands. An overlay whose anchor
     * page is not in the strip is shown greyed and marked orphaned rather than dropped, because the
     * project still holds it and it returns the moment its page does.
     *
     * Items are reconciled by uid rather than rebuilt, so a re-feed after an edit keeps the selection
     * and does not interrupt an interaction.
     * 
     * \param overlays The overlays to show, in any order.
     * \param compositions The compositions for those overlays, keyed by uid.
     * \param groups The project's overlay groups, which the overlays name.
     */
    void setOverlaySource(const std::vector<Platemaker::Models::StripOverlay>& overlays,
                          const Composition::Map&                                  compositions,
                          const std::vector<Platemaker::Models::OverlayGroup>&                  groups);

    /**
     * \brief Select what an undone or redone step touched, when the feed carrying it arrives.
     *
     * Armed by the owner immediately before that feed, because the objects only become real here when
     * the new state comes back. @p uids is a list: one step can touch several objects, and the first
     * one still standing is the one selected.
     * 
     * \param uids The uids of the objects that were changed, in the order they were changed.
     */
    void selectAfterFeed(const QStringList& uids);

    //! Selects words @p words of object @p uid: alone (@p alone, one of its several), or as the object. None for an
    //! empty @p uid. Nothing scrolls.
    void selectWords(const QString& uid, ElementId words, bool alone);
    //! Marks object @p uid on the strip as a hovered row of OBJECT STACK does; empty clears it. Selects and scrolls
    //! nothing.
    void hoverObject(const QString& uid);
    //! The objects picked on the strip, in pick order: not those only carrying a picked element.
    [[nodiscard]] QStringList pickedObjects() const;
    //! Objects @p uids light up in @p colour and fade, framed for @p frameMs (Flash); the first is brought into
    //! view. What changed, shown as it happens (an assistant's write); the selection is left as it is.
    void flash(const QStringList& uids, const QColor& colour, int frameMs);
    //! Page @p pageUid as the strip shows it, with its objects and nothing of the editor's own (selection, seams,
    //! marks), @p longest pixels on its longer side; null when the page is not on the strip.
    [[nodiscard]] QImage pagePicture(const QString& pageUid, int longest) const;
    //! Page @p pageUid's box in the fractions of the strip's width an object is placed in: x from the strip's left,
    //! y from the page's own top (its top is 0); none when the page is not on the strip.
    [[nodiscard]] std::optional<QRectF> pageArea(const QString& pageUid) const;
    //! The point of page @p pageUid at @p fraction of its width and height (0 to 1 each), in the strip's scene; none
    //! when the page is not on the strip.
    [[nodiscard]] std::optional<QPointF> pagePoint(const QString& pageUid, const QPointF& fraction) const;
    //! The words picked on their own; none otherwise.
    [[nodiscard]] ElementRef pickedWords() const;

    //! A new balloon and where it goes.
    struct NewBalloon
    {
        Composition            composition;
        StripLayout::Anchored  at;
        QRectF                 drawn;   //!< Where it is drawn, in the scene.
    };
    /**
     * \brief A balloon as the Balloon tool makes it (whichever tool is armed), saying @p text, fitted to it, centred
     *        on page @p pageUid, its top @p level of the page's height below the page's top and clear of the
     *        page's lettered objects and of @p placed (StripLayout::freePlace()), or centred on @p centre (in the
     *        scene) when given; kept on the page. None when the page is not on the strip.
     */
    [[nodiscard]] std::optional<NewBalloon> balloonSaying(const QString& text, const QString& pageUid, double level,
                                                          std::optional<QPointF> centre = std::nullopt,
                                                          const QList<QRectF>& placed = {}) const;

    //! What a drag of another kind may do on the strip: nothing, land on a page, or on a bubble armed under it too.
    enum class DropTakes { Nothing, Page, Bubble };
    //! Where a drag of another kind is: the page under it (empty: asked only whether it is wanted), the point in the
    //! scene, the bubble armed under it (held until it lit, ObjectController::aimDrop()), and whether it was dropped.
    struct DropAt
    {
        QString    pageUid;
        QPointF    at;
        ElementRef bubble;
        bool       drop = false;
    };
    /**
     * \brief Whether a drag of another kind over the strip is taken: asked with no page whether it is wanted at all,
     *        then for the page under the pointer, which lights while it would take it; dropped there, the owner does
     *        what it means. A bubble under it is armed only when the answer is DropTakes::Bubble.
     */
    using PageDrop = std::function<DropTakes(const QDropEvent& drag, const DropAt& at)>;
    //! What a drag of another kind may do on the strip's pages (none: nothing taken).
    void setPageDrop(PageDrop pageDrop) { m_pageDrop = std::move(pageDrop); }

    /**
     * \brief Gives this editor its own advisory bar, along the bottom edge, for @p projectUid.
     *
     * It exists because this widget's window is not always the main window: dragged out, the dock is a
     * top level of its own with no status bar, and maximised it covers the one behind it. The chapter's
     * problems would then be invisible in the window where they are worked on.
     *
     * \param registry The application's advisory registry; the bar subscribes and keeps itself current.
     * \param projectUid The project whose advisories the bar should show.
     */
    void setAdvisories(Advisories* registry, const QString& projectUid);

    /**
     * \brief Turns that bar off while this editor's window already shows the same advisories elsewhere —
     * \param active Whether the advisories should be active.
     */
    void setAdvisoriesActive(bool active);

    /**
     * \brief Feeds the project's colour grade to the Grade panel and the live preview.
     *
     * The strip's pixels are ungraded by construction, so this always previews cleanly — before a
     * render and after one alike. No grade edit ever re-reads a file: the colour step does not change
     * how a page is read, so the resident pixels stay a valid baseline for every grade tried on them.
     * 
     * \param cc The colour correction to apply.
     */
    void setColourCorrection(const Platemaker::Models::ColourCorrection& cc);

    //! The whole strip's size, in strip pixels.
    [[nodiscard]] QSize stripSize() const { return m_layout.stripSize(); }

    //! The view around the canvas: the strip alone, or the strip as the left side of a diff with the script.
    [[nodiscard]] Diff::View* diff() const { return m_diff; }
    //! The canvas, as a side of a diff.
    [[nodiscard]] QAbstractScrollArea* canvas() const;
    /**
     * \brief Lays the editor out for comparing the strip with the script, or back: OBJECT STATE and OBJECT STACK on the
     *        left under the common tool rail, its basic tiles only (inBasicRail()); the specialized rail and
     *        TOOL OPTIONS hidden, *Render* disabled. The owner calls it once the diff is
     *        opened or closed (or refused), so the toggle says what is shown.
     */
    void setComparing(bool on);
    //! Where page @p inputUid stands in the canvas's content, and how tall, at the zoom shown; {0, 0} for a page not
    //! on the strip.
    [[nodiscard]] std::pair<int, int> pageSpan(const QString& inputUid) const;
    //! Where @p rect (in the scene) stands in the canvas's content, and how tall, at the zoom shown.
    [[nodiscard]] std::pair<int, int> sceneSpan(const QRectF& rect) const;
    //! Where the strip's right edge stands across the canvas's viewport: zoomed out, the gutter of a diff reaches it.
    [[nodiscard]] int stripRight() const;
    //! Where object @p uid stands in the canvas's content, and how tall; {0, 0} for none.
    [[nodiscard]] std::pair<int, int> objectSpan(const QString& uid) const;

signals:
    //! What is selected on the strip changed (pickedObjects(), pickedWords()).
    void selectionChanged();
    //! The strip is shown at another zoom: its pages and objects stand at other heights (pageSpan(), objectSpan()).
    void zoomChanged();

    /**
     * \brief The "Render & view" button — asks the owner (MainWindow) to (re)render this project. The strip
     *        shows the same pixels before and after, so this is about producing the output files, not the view.
     */
    void renderAndViewRequested();
    //! *Manage presets* asked for, on the preset whose uid is @p presetUid (empty: the first). The window
    //! opens it, because it alone sees every project's objects the dialog lists.
    void presetsDialogRequested(const QString& presetUid);

    /**
     * \brief A settled grade edit — the owner (MainWindow) persists it onto the project as one undo step named
     *        @p undoText. Named here, where it is known what was done — an adjustment moved, reset or removed, a
     *        page excluded — rather than guessed afterwards from a before-and-after that cannot tell them apart.
     */
    void colourCorrectionCommitted(const Platemaker::Models::ColourCorrection& cc, const QString& undoText);

    /**
     * \brief A new bubble was drawn — the owner rasterises it and registers it with the library.
     *
     * Creation is the one thing this editor cannot finish on its own: the uid is minted by
     * `ProjectItem::addOverlay()`, which also hashes the asset and dedups identical content. Sending
     * the intent instead of a half-built composition keeps that inventory the library's.
     *
     * \param composition       The new bubble's composition (its box is the placement rectangle).
     * \param x,y            Top-left, relative to the anchor page's top edge.
     * \param anchorInputUid The page it was drawn on.
     */
    void compositionCreated(const Composition& composition, double xFrac, double yFrac, double wFrac,
                         const QString& anchorInputUid);

    /**
     * \brief Every other overlay edit, as the complete new state: move, restyle, delete, reorder, mute.
     *
     * One channel rather than one signal per gesture — the uids already exist, so the owner only has to
     * store what it is given (re-rasterising the compositions whose bitmaps no longer match) and push one
     * undo step labelled @p undoText.
     * 
     * \param overlays The overlays to show, in any order.
     * \param compositions The compositions for those overlays, keyed by uid.
     * \param groups The overlay groups.
     * \param undoText The text to label the undo step with.
     * \param created The compositions of the overlays with no uid, in their order: new ones made in this step (a
     *                balloon split in two), whose uids the owner has the library mint.
     */
    void overlaysCommitted(const std::vector<Platemaker::Models::StripOverlay>& overlays,
                        const Composition::Map&                                  compositions,
                        const std::vector<Platemaker::Models::OverlayGroup>&                  groups,
                        const QString&                                      undoText,
                        const QList<Composition>&                           created);

    /**
     * \brief The author picked artwork to bring in — the owner copies it and registers it.
     *
     * Placement is decided here, because only the editor knows which page is in front of the author;
     * everything after that is the owner's, exactly as it is for a drawn bubble.
     * 
     * \param sourceFile The file the author picked, anywhere on disk.
     * \param xFrac, yFrac      The bubble's top-left X, relative to the anchor page's left edge.
     * \param wFrac      The bubble's width, relative to the anchor page's width.
     * \param naturalSize The natural size of the imported artwork.
     * \param anchorInputUid The page it was drawn on.
     */
    void pictureImportRequested(const QString& sourceFile, double xFrac, double yFrac, double wFrac,
                                QSize naturalSize, const QString& anchorInputUid);
    //! The *Script* toggle: the author asks to compare the strip with the script (@p on), or to stop.
    void comparingRequested(bool on);


protected:
    /**
     * \brief Handles the resize event for the view.
     * Re-evaluates which pages to build.
     * \param event The resize event.
     */
    void resizeEvent(QResizeEvent *event) override;
    //! Closed (hidden, not minimised): gives the page memory back, once the hide proves not to be the
    //! passing one of a float / dock / maximise.
    void hideEvent(QHideEvent *event) override;
    //! Shown: builds the pages on screen again.
    void showEvent(QShowEvent *event) override;

private:
    /**
     * \brief Restores / stores the three splitters' positions across sessions.
     *
     * How wide the tool options are, and how the right column divides between an object's properties
     * and the list of objects, is a working preference — the kind that is infuriating to re-drag every
     * time the editor opens. Application config, not the workspace: it follows the artist, not the comic.
     */
    //! The splitters as the artist left them; whether the tool column was among them.
    bool restoreSplitterState();
    void storeSplitterState() const;

    void rebuildScene();        //!< Lays the feed out via layoutPagesFromHeaders (header reads only) into one lazy StripItem.
    void showEmptyState();      //!< Clears the scene and shows the "no pages yet" hint.
    void addSeamItems();        //!< Adds a guide line at each slice cut (every sliceHeight down the strip).
    void zoomIn();              //!< Zooms in by 25% of the current zoom.
    void zoomOut();             //!< Zooms out by 25% of the current zoom.
    void resetZoom();           //!< 100%.
    void fitWidth();            //!< Scales so the whole strip width fits the viewport (may enlarge past 100%).

    /**
     * \brief Requests a build of every page in view plus a prefetch margin.
     * Called on scroll / zoom / resize.
     */
    void updateVisiblePages();

    /**
     * \brief Adopts a new grade and re-grades the resident pages.
     * Does not touch the Grade panel.
     * \param cc The colour correction to apply.
     */
    void applyGrade(const Platemaker::Models::ColourCorrection& cc);

    /**
     * \brief Grade state changed: drop the graded cache and re-grade what's visible.
     */
    void refreshGradePreview();

    /**
     * \brief Shows the selected strip or page in OBJECT STATE, with current data — or the object panel for
     * anything else.
     */
    void showSubject();

    Ui::Editor *ui               = nullptr; //!< Designer form (the splitters, the graphics view, the panels' hosts).
    QGraphicsView  *m_view       = nullptr; //!< == ui->graphicsView (cached).
    QGraphicsScene *m_scene      = nullptr; //!< The scene that holds the strip and the seam guides (owned by the view).
    PageDrop            m_pageDrop;               //!< setPageDrop().
    //! Each object's flash (flash()) while it lasts: a newer one of the same object takes its place.
    QHash<QString, QPointer<QGraphicsObject>> m_flashes;
    QGraphicsRectItem*  m_pageLight = nullptr;    //!< The page a drag would land on, lit; the scene's (cleared with it).
    //! Lights strip page @p page for a drag over it (-1: none).
    void lightPage(int page);
    QGraphicsItem  *m_item       = nullptr; //!< The single StripItem drawing all pages (owned by the scene).
    QSpinBox       *m_zoomBox    = nullptr; //!< The zoom, in percent, in TOOL RAIL's view block.
    QToolButton    *m_seams      = nullptr; //!< The *Seams* toggle.
    Diff::View     *m_diff       = nullptr; //!< Around m_view, in its place in the splitter.
    QToolButton    *m_compare    = nullptr; //!< The *Script* toggle.
    QToolButton    *m_render     = nullptr; //!< *Render*: disabled while comparing.
    //! The splitters as the author left them, while comparing lays them out anew.
    QByteArray      m_bodyState, m_columnState, m_panelState;

    /**
     * \brief Where every drawable page landed (those the render would skip are dropped). Indices into this
     *        key every cache below, and every overlay placement question is asked of it.
     */
    StripLayout         m_layout;
    QList<QGraphicsLineItem*> m_seamItems; //!< Slice-cut guide lines (owned by the scene).
    double m_zoom        = 1.0;              //!< Absolute zoom factor.
    bool   m_pendingToolSplit = false;       //!< Give the tool column its default split at its first real height.
    bool   m_shown = false;                  //!< Shown at least once: its splitters have sizes to store.

    /**
     * \brief Where a page's pixels come from: the feed, the proxy/sharp/graded tiers and their caches.
     *        Declared after m_layout because it holds a reference to it.
     */
    PageSource* m_pages = nullptr;

    // --- editor shell: the tool rail's flowing buttons are built in the ctor (a flow layout can't live in
    // a .ui); the splitters, canvas, tool-options stack and object stack all come from editor.ui ---
    ToolRail*         m_rail        = nullptr;  //!< TOOL RAIL: the tiles and the colour pair.
    ToolOptionsStack* m_toolOptions = nullptr;  //!< TOOL OPTIONS: a page per options-page key.
    ColourPair*     m_colours    = nullptr;  //!< The primary/secondary pair, under the rail. Furniture.
    CanvasInput*    m_input      = nullptr;  //!< CANVAS: presses, drags, drops and the wheel, by tool.
    GradeToolOptions        *m_gradeOptions   = nullptr;   //!< The Grade tool-options page (colour-correction controls).
    /**
     * \brief The Artwork tool's options: which picture a placement puts down. See `setTool()`.
     */
    PictureToolOptions *m_pictureOptions = nullptr;
    MaskToolOptions* m_maskOptions = nullptr;   //!< The mask tools': Add or Subtract, and each tool's own.
    CensorToolOptions* m_censorOptions = nullptr;   //!< The next censor's shape and effect.
    AdvisoryBar       *m_advisoryBar  = nullptr;   //!< Bottom edge of this editor; absent until setAdvisories().
    QString            m_tool;                     //!< The active tool's registry id.

    // --- the objects on the strip ---
    /**
     * \brief Right-top: what the selected object *is*. Inert, and says so, while nothing is selected.
     */
    ObjectState* m_objectState = nullptr;
    /**
     * \brief The same surface when the strip or one of its pages is selected: what *that* is.
     */
    StripState*  m_stripState = nullptr;
    //! OBJECT STATE: which of the two panels above shows, and what it says about the strip.
    ObjectStateStack* m_stateStack = nullptr;
    ObjectStack*      m_objectStack = nullptr;   //!< OBJECT STACK: the rows, a view of m_objects.
    ObjectMenu*       m_objectMenu  = nullptr;   //!< The object menu, on the stack and the canvas.
    /**
     * \brief The grade as this editor last saw it — from the project, or from a live edit in progress.
     *
     * What a page's exclusion is toggled against. Taken from the last thing shown rather than asked of the
     * project, so a toggle can never write back a grade older than the one on screen.
     */
    Platemaker::Models::ColourCorrection m_cc;
    /**
     * \brief Bottom-left, under the tool rail: what the *next* object will be. Never edits anything.
     */
    BubbleToolOptions* m_bubbleOptions = nullptr;
    /**
     * \brief The preset library, owned here because more than one thing needs it.
     *
     * The tool's options pick one for the next object; an object's context menu applies one to what is
     * selected. A model reachable only by going through a widget is a model that cannot be reached.
     */
    PresetStore* m_presets = nullptr;   //!< The application's (MainWindow's); not owned.
    /**
     * \brief Owns the overlay set, the scene items, the list and the selection. Declared after m_layout,
     *        which it holds by reference.
     */
    ObjectController* m_objects = nullptr;
    Placement*        m_placement = nullptr;   //!< A Create tool's drag, and the object it places.
    MaskGesture*      m_maskGesture = nullptr;   //!< A mask tool's gesture, and the area it paints.
};

}  // namespace StripEdit

#endif // STRIPEDIT_EDITOR_HPP
