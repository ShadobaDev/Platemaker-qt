#include "editor.hpp"
#include "ui_editor.h"
#include "advisorybar.hpp"
#include "barbutton.hpp"
#include "flash.hpp"
#include "numberbox.hpp"
#include "properties/colouradjustment.hpp"
#include "toolrail/colourpair.hpp"
#include "toolrail/cursors.hpp"
#include "tooloptions/gradetooloptions.hpp"
#include "objects/object.hpp"
#include "objects/objectcontroller.hpp"
#include "objects/placement.hpp"
#include "objects/maskgesture.hpp"
#include "canvas/pagesource.hpp"
#include "canvas/canvasinput.hpp"
#include "canvas/sampling.hpp"
#include "canvas/stripitem.hpp"
#include "toolrail/toolrail.hpp"
#include "tooloptions/tooloptionsstack.hpp"
#include "objectstate/objectstate.hpp"
#include "objectstack/objectmenu.hpp"
#include "objectstack/objectstack.hpp"
#include "objectstate/objectstatestack.hpp"
#include "presetstore.hpp"
#include "properties/shapeeditor.hpp"
#include "objectstate/stripstate.hpp"
#include "tooloptions/picturetooloptions.hpp"
#include "tooloptions/masktooloptions.hpp"
#include "tooloptions/censortooloptions.hpp"
#include "tooloptions/bubbletooloptions.hpp"
#include "diffview.hpp"
#include "geometry.hpp"
#include "objects/document.hpp"
#include "propertygroups.hpp"

#include <platemaker/models/colour_correction.hpp>

#include <algorithm>

#include <QDebug>
#include <QEvent>
#include <QMessageBox>
#include <QGraphicsItem>
#include <QGraphicsLineItem>
#include <QDropEvent>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QKeyEvent>
#include <QListWidget>
#include <QPainter>
#include <QPen>
#include <QPixmapCache>
#include <QScrollBar>
#include <QShortcut>
#include <QShowEvent>
#include <QSettings>
#include <QSplitter>
#include <QSplitterHandle>
#include <QStyle>
#include <QStackedWidget>
#include <QTimer>
#include <QSpinBox>
#include <QToolButton>
#include <QTransform>
#include <QVBoxLayout>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <utility>

namespace StripEdit {

namespace {

/**
 * The key for the tool-options page whose contents decide **which picture** a placement puts down.
 * Three places need to name it: the page's own registration, and the two moments the editor has to
 * know that a picture rather than a balloon is what the next drag will place. Those two used to ask
 * `m_tool == "artwork"` — the tool's *id*, which the registry exists so that nothing outside it has
 * to know. Which options page a tool shows is a property of its row, and it is the question actually
 * being asked.
 */
constexpr QLatin1String k_picturePage{"artwork"};
/**
 * \brief How wide a splitter's grab area is. Wider than the default 1 point, which was as hard to hit as it sounds.
 */
//! The zoom, in percent of the strip's own pixels: its bounds, where its box's bar ends, and what − and + add.
constexpr int    k_minZoomPercent    = 2;
constexpr int    k_maxZoomPercent    = 800;
constexpr int    k_zoomBarMaxPercent = 400;   //!< 100 % a quarter along the bar; typing and + reach the maximum.
constexpr int    k_zoomStepPercent   = 10;
constexpr double k_percent           = 100.0;

constexpr int k_splitterHandlePx = 4;

/**
 * \brief The least the tool's options may be squeezed to. Below this the panel is a heading with no controls under it, which says less than nothing about what the armed tool will do.
 */
constexpr int k_toolOptionsFloorPx = 140;
//! The tool column's default split, in rows of tiles (ToolRail::heightOfRows()).
constexpr qreal k_commonRailRows      = 3.5;
constexpr qreal k_specializedRailRows = 2.5;

/**
 * \brief How wide the **right** column starts, and the least it can be dragged to.
 *
 * A number rather than a question, and the difference between this column and the tool column is the
 * whole reason: the properties panel builds its controls when something is *selected*, so at
 * construction it has none and answers **55** — while the width has to be settled before anything is
 * selected, and asking again afterwards would be the column widening under the pointer, which is the
 * bug the scroll areas exist to stop. So it is measured, by hand: with a balloon selected the panel
 * asks for 252 points, and 290 leaves room for the vertical scroll bar and for wider objects.
 *
 * It is enforced as a *minimum* and not only as a starting size, because a size is outvoted by whatever
 * the artist last had saved — someone whose saved layout predates this would otherwise go on reading
 * half a spin box.
 */
constexpr int k_rightColumnPx = 270;

/**
 * \brief Pages built beyond the viewport on each side. One page is several slices tall, so ±1 already covers a comfortable scroll ahead; a larger margin would multiply a much heavier unit of work.
 */
constexpr int k_prefetchPages = 1;

//! A page a drag would land on is lit: the highlight colour, this opaque (of 255), over the page and its objects.
constexpr int   k_pageLightAlpha = 70;
constexpr qreal k_pageLightZ     = 1000;
//! The room a balloon made from the script keeps around it from the others, in fractions of the page's width.
constexpr qreal k_balloonRoom = 0.02;

/**
 * \brief Qt's pixmap cache, in KiB, while the editor is open: room for the objects' pictures over two 4K screens
 *        (3840 x 2160 x 4 bytes each).
 */
constexpr int k_objectCacheKiB = 2 * 3840 * 2160 * 4 / 1024;

/**
 * \brief How wide a column has to be to hold @p panel whole.
 *
 * The tool options **can** be asked, where the properties cannot: they describe the next object rather
 * than a selected one, so every control exists from the moment the panel is built and the answer is
 * complete and final. Asking beats a constant here because it follows the screen — the same panel that
 * wants 339 points at one font and scale wants more at another, and a number measured on the author's
 * machine is a number that clips on somebody else's.
 */
[[nodiscard]] int columnWidthFor(const QWidget* panel)
{
    return panel->minimumSizeHint().width()
         + panel->style()->pixelMetric(QStyle::PM_ScrollBarExtent);   // the bar it will want first
}

/**
 * \brief Makes @p splitter's handles visible, in the palette's own colours.
 *
 * Neither the native style nor Fusion paints anything on a splitter handle (checked, both), so widening
 * one only widens the gap. Filling it does say where the seam is — and which of the two neighbouring
 * greys reads as a line depends on the theme, so it is chosen the same way `widgets/badge/` chooses a
 * chip's lightness: against the window's own.
 * 
 * \param splitter The splitter to show the handles of.
 */
void showHandles(QSplitter* splitter)
{
    splitter->setHandleWidth(k_splitterHandlePx);
    const bool darkUi = splitter->palette().color(QPalette::Window).lightnessF() < 0.5;
    for (int i = 1; i < splitter->count(); ++i) {
        if (QSplitterHandle* handle = splitter->handle(i)) {
            handle->setAutoFillBackground(true);
            handle->setBackgroundRole(darkUi ? QPalette::Midlight : QPalette::Mid);
        }
    }
}

} // namespace

Editor::Editor(PresetStore& presets, QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::Editor)
    , m_presets(&presets)
{
    // Page memory: the feed, the proxy/sharp tiers and the graded previews. It reads m_layout, which
    // this widget owns and rebuilds, so it takes it by reference.
    m_pages = new PageSource(m_layout, this);
    connect(m_pages, &PageSource::pageReady, this, [this](int index) {
        if (m_item)
            m_item->update(m_layout.pageRect(index));
        if (m_objects)
            m_objects->refreshCensors();   // a censor over it read its proxy
    });

    // The splitters, the graphics view and the panels' hosts come from the Designer form; the wiring is here.
    ui->setupUi(this);
    setProperty(NumberBox::k_scopeProperty, true);   // its number boxes, and its dialogs', have a bar
    m_view      = ui->graphicsView;

    m_scene = new QGraphicsScene(this);
    m_view->setScene(m_scene);
    // Hand-drag to pan the big canvas; scrollbars + wheel cover the rest. No hardcoded background —
    // the strip sits on the themed palette (see the "inherit, don't hardcode colours" rule).
    m_view->setDragMode(QGraphicsView::ScrollHandDrag);
    m_view->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_view->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    // Each object keeps its picture in Qt's pixmap cache between repaints (Object's cacheFor()). Its default,
    // 10 MiB, is about one full-HD screen: objects covering more of a larger screen pushed each other out and
    // were drawn again at every repaint.
    QPixmapCache::setCacheLimit(std::max(QPixmapCache::cacheLimit(), k_objectCacheKiB));
    // Without this a widget hears about the mouse only while a button is held, which is what made the
    // cursor look as though it followed the last *click*: it could only be re-decided on release. The
    // cursor is a promise about what a press would do here, so it has to be re-decided while hovering.
    m_view->viewport()->setMouseTracking(true);
    m_view->viewport()->setAcceptDrops(true);   // pictures, from the TOOL OPTIONS preview or a file manager
    // Build the pages that scroll into view (plus a prefetch margin).
    connect(m_view->verticalScrollBar(),   &QScrollBar::valueChanged, this, &Editor::updateVisiblePages);
    connect(m_view->horizontalScrollBar(), &QScrollBar::valueChanged, this, &Editor::updateVisiblePages);

    // How the strip is looked at — the zoom, the seams, the script beside it — and *Render*: TOOL RAIL's furniture,
    // built here, where it is wired, and handed to the rail below. Each group is one control of joined buttons.
    const auto barButton = [](const QString& text, const QString& tip) {
        auto* button = new QToolButton;
        button->setText(text);
        button->setToolTip(tip);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return button;
    };
    m_zoomBox = new QSpinBox;
    m_zoomBox->setRange(k_minZoomPercent, k_maxZoomPercent);
    m_zoomBox->setSingleStep(k_zoomStepPercent);
    m_zoomBox->setSuffix(tr(" %"));
    m_zoomBox->setProperty(NumberBox::k_barMaxProperty, k_zoomBarMaxPercent);
    m_zoomBox->setKeyboardTracking(false);   // a typed zoom applies on Enter, not at each digit
    m_zoomBox->setToolTip(tr("How large the strip is shown: 100 % is one strip pixel per screen pixel."));
    connect(m_zoomBox, &QSpinBox::valueChanged, this, [this](int percent) { applyZoom(percent / k_percent); });
    auto* fit = barButton(tr("Fit"), tr("Shows the strip as wide as the view."));
    connect(fit, &QToolButton::clicked, this, &Editor::fitWidth);
    auto* actual = barButton(tr("100 %"), tr("One strip pixel per screen pixel."));
    connect(actual, &QToolButton::clicked, this, &Editor::resetZoom);
    m_seams = barButton(tr("Seams"), tr("Show a guide line at each slice boundary."));
    m_seams->setCheckable(true);
    connect(m_seams, &QToolButton::toggled, this, [this](bool on) {
        for (QGraphicsLineItem *seam : std::as_const(m_seamItems))
            seam->setVisible(on);
    });
    // Comparing with the script: the canvas becomes the left side of a diff, the owner gives the right.
    m_compare = barButton(tr("Script"), tr("Compares the strip with the chapter's script, side by side."));
    m_compare->setCheckable(true);
    connect(m_compare, &QToolButton::toggled, this, &Editor::comparingRequested);
    m_render = barButton(tr("Render"), tr("Renders the chapter and shows its output."));
    connect(m_render, &QToolButton::clicked, this, [this] { emit renderAndViewRequested(); });

    // The zoom: the box, and *Fit* and *100 %* joined under it, one control.
    auto* zoom     = new QWidget;
    auto* zoomRows = new QVBoxLayout(zoom);
    zoomRows->setContentsMargins(0, 0, 0, 0);
    zoomRows->setSpacing(0);
    zoomRows->addWidget(m_zoomBox);
    zoomRows->addWidget(joinButtons({fit, actual}, "under"));
    QWidget* strip = joinButtons({m_seams, m_compare, m_render}, "column");
    m_diff = new Diff::View(m_view);
    ui->editorBody->insertWidget(1, m_diff);   // where the canvas was: the view takes it in

    // --- Editor shell: the splitters, canvas, tool-options stack and object stack come from the .ui
    // (editorBody = toolbox | canvas | rightPanel). Here we only fill the toolbox with a flowing grid of
    // square tool tiles (a flow layout can't be expressed in a .ui), give the stack a page per tool, and
    // set the splitter sizing (not a .ui property). Pan (the default) keeps today's behaviour: hand-drag
    // pan and no side panel.
    {
        // TOOL RAIL: the tiles, one per row of the registry, and the colour pair under them.
        m_rail    = new ToolRail(ui->toolRail, ui->specializedRail);
        m_colours = m_rail->colours();
        m_rail->addFurniture(zoom, ToolRail::Furniture::BesideColours);
        m_rail->addFurniture(strip, ToolRail::Furniture::UnderColours);

        // TOOL OPTIONS: a page per options-page key, plus the hint page for a tool that has none. The
        // pages are built and wired here; the stack only holds them and knows which one a tool shows.
        m_toolOptions = new ToolOptionsStack(ui->toolOptionsStack);
        // The Grade tool's options are an image editor's colour menu: which adjustment, and its controls, applied to the
        // selected object. What a selected strip's grade *is* is shown on the right, in its state.
        m_gradeOptions = new GradeToolOptions(ui->toolOptionsStack);
        m_toolOptions->addPage(QStringLiteral("grade"), m_gradeOptions);
        connect(m_gradeOptions, &GradeToolOptions::changed, this, [this](const Platemaker::Models::ColourCorrection& cc) {
            // Live edit: apply it, but do NOT push it back into the panel — the panel is the source
            // here, and re-syncing its widgets mid-drag would fight the slider the user is holding.
            applyGrade(cc);
        });
        connect(m_gradeOptions, &GradeToolOptions::committed, this,
                [this](const Platemaker::Models::ColourCorrection& cc, const QString& undoText) {
            emit colourCorrectionCommitted(cc, undoText);   // settled: the owner persists it, one undo step
        });
        // The panel can only act on the strip; asked for it, it gets it.
        connect(m_gradeOptions, &GradeToolOptions::selectStripRequested, this, &Editor::selectStrip);
        // One panel for every tool that authors an object we draw — Bubble, Text, Caption — because they
        // author the same object and differ only in the shape they place, which each tool's row says.
        m_bubbleOptions = new BubbleToolOptions(*m_presets, ui->toolOptionsStack);
        connect(m_bubbleOptions, &BubbleToolOptions::manageRequested, this, &Editor::presetsDialogRequested);
        m_toolOptions->addPage(QStringLiteral("bubble"), m_bubbleOptions);

        // The other create tool's options: which picture the next placement puts down. A separate panel
        // rather than a section of the one above, because they describe different kinds of object, and an
        // options page describes one kind at a time.
        m_pictureOptions = new PictureToolOptions(ui->toolOptionsStack);
        m_toolOptions->addPage(k_picturePage, m_pictureOptions);
        connect(m_pictureOptions, &PictureToolOptions::pictureChanged, this, [this](const QString& f) {
            const Tool* armed = toolById(m_tool);
            if (m_placement && armed && armed->optionsPage == k_picturePage)
                m_placement->setPicture(f);
        });

        m_maskOptions = new MaskToolOptions(ui->toolOptionsStack);
        m_toolOptions->addPage(QStringLiteral("masktools"), m_maskOptions);
        m_censorOptions = new CensorToolOptions(ui->toolOptionsStack);
        m_toolOptions->addPage(QStringLiteral("censor"), m_censorOptions);

        m_toolOptions->assertEveryToolHasAPage();

        // X and D over the canvas, as every drawing application binds them. Scoped to the view so that
        // typing an x into a balloon stays typing an x.
        const auto onCanvas = [this](QKeySequence key, void (ColourPair::*op)()) {
            auto* s = new QShortcut(key, m_view);
            s->setContext(Qt::WidgetWithChildrenShortcut);
            connect(s, &QShortcut::activated, m_colours, op);
        };
        onCanvas(QKeySequence(Qt::Key_X), &ColourPair::swap);
        onCanvas(QKeySequence(Qt::Key_D), &ColourPair::resetToDefaults);

        // The other question, and a different class for it: what the *selected* object is. The two used
        // to be one class sitting in two places, which is how they came to look like the same panel
        // twice. They now differ in what they contain, not only in what they mean.
        m_objectState = new ObjectState(*m_presets, ui->objectStateStack);
        // The chip naming the selection's preset opens it; one that is not among the artist's presets is
        // brought back from the object, under its uid, so every object made from it is based on it again.
        connect(m_objectState, &ObjectState::presetOriginClicked, this, [this](const PresetOrigin& origin) {
            if (m_presets->indexOf(origin.uid) < 0) {
                const Object* item = m_objects ? m_objects->object(m_objects->selectedOverlay()) : nullptr;
                if (!item
                    || QMessageBox::question(this, tr("Preset not found"),
                                             tr("“%1” is not among your presets. Make it one again, from this "
                                                "object?").arg(origin.name))
                           != QMessageBox::Yes)
                    return;
                (void)m_presets->restore(origin, item->composition());
            }
            emit presetsDialogRequested(origin.uid);
        });
        // The strip and its pages are selected too, and they are not overlays — so they get the same
        // surface with different contents rather than an object panel full of sections that never apply.
        m_stripState  = new StripState(ui->objectStateStack);
        m_stateStack  = new ObjectStateStack(ui->objectStateStack, m_objectState, m_stripState);

        connect(m_stripState, &StripState::excludedToggled, this,
                [this](const QString& inputUid, bool excluded) {
            auto cc = m_cc;
            auto& skipped = cc.excludedInputUids;
            const std::string uid = inputUid.toStdString();
            const auto it = std::find(skipped.begin(), skipped.end(), uid);
            if (excluded == (it != skipped.end()))
                return;
            if (excluded)
                skipped.push_back(uid);
            else
                skipped.erase(it);
            // The owner persists it as one undo step and feeds it back, which is what updates the preview,
            // the page's row and this panel — the same round trip every grade edit takes.
            emit colourCorrectionCommitted(cc, excluded ? tr("Exclude page from colour correction")
                                                     : tr("Include page in colour correction"));
        });
        // An adjustment listed on the strip: reopened in the Grade tool, or taken off the strip.
        connect(m_stripState, &StripState::adjustmentEditRequested, this, [this](ColourAdjustment a) {
            setTool(QStringLiteral("grade"));
            m_gradeOptions->openAdjustment(a);
        });
        connect(m_stripState, &StripState::adjustmentRemoveRequested, this, [this](ColourAdjustment a) {
            emit colourCorrectionCommitted(withoutColourAdjustment(m_cc, a),
                                        tr("Remove %1").arg(colourAdjustmentName(a)));
        });

        // Everything placed on the strip. It drives the scene, the list and the panel; it owns no
        // persistence, so every edit leaves through one of its four signals and comes back as a re-feed.
        m_objects = new ObjectController(m_scene, m_view, *m_presets, m_layout, this);
        // OBJECT STATE and the objects, both ways. The panel's edits go to the objects it was bound to;
        // the controller says what it is bound to now. Neither includes the other — they meet here.
        connect(m_objectState, &ObjectState::changed, m_objects,
                [this](const Composition& a) { m_objects->panel().applyEdits({a}, /*commit=*/false); });
        connect(m_objectState, &ObjectState::committed, m_objects,
                [this](const Composition& a) { m_objects->panel().applyEdits({a}, /*commit=*/true); });
        connect(m_objectState, &ObjectState::blendPicked, m_objects, &ObjectController::setSelectionBlend);
        connect(m_objectState, &ObjectState::deleteRequested, m_objects,
                &ObjectController::deleteSelectedOverlay);
        connect(m_objectState, &ObjectState::changedMany, m_objects,
                [this](const QList<Composition>& objects) {
            m_objects->panel().applyEdits(objects, /*commit=*/false);
        });
        connect(m_objectState, &ObjectState::committedMany, m_objects,
                [this](const QList<Composition>& objects) {
            m_objects->panel().applyEdits(objects, /*commit=*/true);
        });
        connect(m_objectState, &ObjectState::scaleChanged, m_objects,
                [this](double percent) { m_objects->scaleSelectedPicture(percent, /*commit=*/false); });
        connect(m_objectState, &ObjectState::scaleCommitted, m_objects,
                [this](double percent) { m_objects->scaleSelectedPicture(percent, /*commit=*/true); });
        connect(m_objectState, &ObjectState::fitRequested, m_objects,
                &ObjectController::fitSelectionToText);
        connect(m_objectState, &ObjectState::addWordsRequested, m_objects, &ObjectController::addWords);
        using OC = ObjectController;
        using OS = ObjectState;
        connect(&m_objects->panel(), &PanelBinder::boundToComposition,      m_objectState, &OS::setComposition);
        connect(&m_objects->panel(), &PanelBinder::boundToTail,        m_objectState, &OS::setTail);
        connect(&m_objects->panel(), &PanelBinder::boundToWords,       m_objectState, &OS::setWords);
        connect(&m_objects->panel(), &PanelBinder::boundToBody,        m_objectState, &OS::setBody);
        connect(&m_objects->panel(), &PanelBinder::boundToMask,        m_objectState, &OS::setMask);
        connect(&m_objects->panel(), &PanelBinder::boundToCompositions,     m_objectState, &OS::setCompositions);
        connect(&m_objects->panel(), &PanelBinder::boundToMixed,       m_objectState, &OS::setMixedSubjects);
        connect(&m_objects->panel(), &PanelBinder::boundToTails,       m_objectState, &OS::setTails);
        connect(&m_objects->panel(), &PanelBinder::boundToNothing,     m_objectState, &OS::clearSelection);
        connect(&m_objects->panel(), &PanelBinder::blendBound,         m_objectState, &OS::setSelectionBlend);
        connect(&m_objects->panel(), &PanelBinder::pictureScaleBound,  m_objectState, &OS::setPictureScale);
        connect(m_objects, &OC::textFocusRequested, m_objectState, &OS::focusText);
        // What TOOL OPTIONS says the next object is, for a placement and *Convert to ▸ Balloon*. Told as
        // functions, so the objects need no tool-options panel.
        m_objects->setToolDefaults({[this] { return m_bubbleOptions->prototype(); },
                                    [this] { return m_bubbleOptions->balloon(); }});
        // A Create tool's drag on empty strip, and the object it places: the balloon TOOL OPTIONS
        // describes, or the picture the Artwork tool is armed with.
        m_placement = new Placement(m_scene, *m_objects, m_layout, this, this);
        m_placement->setPrototype([this] { return m_bubbleOptions->prototype(); });
        // A mask tool's gesture on the strip, drawn as TOOL OPTIONS says.
        m_maskGesture = new MaskGesture(m_scene, *m_objects, this, this);
        const auto maskOptions = [this] {
            m_maskGesture->setAdds(m_maskOptions->adds());
            m_maskGesture->setSize(m_maskOptions->size());
            m_maskGesture->setStroke(m_maskOptions->stroke());
            m_maskGesture->setWand(m_maskOptions->tolerance(), m_maskOptions->grow());
        };
        maskOptions();
        connect(m_maskOptions, &MaskToolOptions::changed, this, maskOptions);
        // The wand reads the page as the strip shows it (graded when the grade is on), never a balloon over it.
        m_maskGesture->setPageReader([this](const QPointF& at) -> PagePixels {
            const int page = m_layout.pageAtSceneY(at.y());
            if (page < 0 || !m_layout.pageRect(page).contains(at))
                return {};   // between two pages
            QPixmap shown = m_pages->gradedOf(page);
            if (shown.isNull())
                shown = m_pages->pageOf(page);
            if (shown.isNull()) {
                m_pages->request(page);   // its blurry proxy has no pixels worth reading: the next click has them
                return {};
            }
            return {shown.toImage(), m_layout.pageRect(page).topLeft()};
        });
        // OBJECT STACK: the rows. A view of the controller, built before any feed can arrive.
        m_objectStack = new ObjectStack(ui->objectStack, *m_objects, m_layout, *m_presets, this, this);
        // The object menu, on the stack and the canvas alike. It spends the same pair the bucket does —
        // it reads it, never writes it.
        m_objectMenu = new ObjectMenu(*m_objects, m_layout, *m_presets, ui->objectStack, m_view, this, this);
        // A preset onto existing objects replaces their look, so it is asked once, here, whichever of the
        // two places — OBJECT STATE's picker or the menu — it came from.
        const auto applyPreset = [this](int index) {
            const int n = m_objects->presetTargetCount();
            if (n == 0 || index < 0 || index >= m_presets->presets().size())
                return;
            QMessageBox ask(QMessageBox::Question, tr("Apply preset"),
                            tr("Apply “%1” to %n selected object(s)?", "", n).arg(m_presets->presets().at(index).name),
                            QMessageBox::NoButton, this);
            ask.setInformativeText(tr("Their shape, fill, line, texture, effects and lettering style are replaced "
                                      "by the preset's. Their words, size and tails stay. Ctrl+Z undoes it."));
            QPushButton* accept = ask.addButton(tr("Accept"), QMessageBox::AcceptRole);
            ask.addButton(QMessageBox::Cancel);
            ask.setDefaultButton(accept);
            ask.exec();
            if (ask.clickedButton() == accept)
                m_objects->applyPresetToSelection(index);
        };
        connect(m_objectMenu, &ObjectMenu::presetApplyRequested, this, applyPreset);
        connect(m_objectState, &ObjectState::presetApplyRequested, this, applyPreset);
        const auto resetLook = [this] {
            const int n = m_objects->presetTargetCount();
            if (n == 0)
                return;
            QMessageBox ask(QMessageBox::Question, tr("Reset to default"),
                            tr("Reset %n selected object(s) to the default look?", "", n), QMessageBox::NoButton, this);
            ask.setInformativeText(tr("Their shape, fill, line, texture, effects and lettering style become the "
                                      "default's, and they are no longer based on a preset. Their words, size and "
                                      "tails stay. Ctrl+Z undoes it."));
            QPushButton* accept = ask.addButton(tr("Accept"), QMessageBox::AcceptRole);
            ask.addButton(QMessageBox::Cancel);
            ask.setDefaultButton(accept);
            ask.exec();
            if (ask.clickedButton() == accept)
                m_objects->resetSelectionLook();
        };
        connect(m_objectMenu, &ObjectMenu::resetLookRequested, this, resetLook);
        connect(m_objectState, &ObjectState::resetLookRequested, this, resetLook);
        // A group deleted whole takes its objects: said by name before it happens, wherever Delete came from.
        connect(m_objects, &ObjectController::groupDeleteRequested, this, [this] {
            constexpr int k_listed = 10;   // objects named; the rest counted
            QStringList names;
            for (const QString& uid : m_objects->pickedGroups())
                for (const auto& g : m_objects->groups())
                    if (QString::fromStdString(g.uid) == uid)
                        names << QString::fromStdString(g.name);
            QStringList objects;
            for (const QString& uid : m_objects->selectedOverlays())
                if (!m_objects->carriers().contains(uid))
                    if (const Object* o = m_objects->object(uid))
                        objects << o->label();
            QStringList listed = objects.mid(0, k_listed);
            if (objects.size() > k_listed)
                listed << tr("and %n more", "", static_cast<int>(objects.size()) - k_listed);
            QMessageBox ask(QMessageBox::Question, tr("Delete group"),
                            tr("Delete %1 and %n object(s)?", "", static_cast<int>(objects.size()))
                                .arg(names.join(QStringLiteral(", "))),
                            QMessageBox::NoButton, this);
            ask.setInformativeText(listed.join(QLatin1Char('\n')) + QStringLiteral("\n\n") + tr("Ctrl+Z undoes it."));
            QPushButton* accept = ask.addButton(tr("Delete"), QMessageBox::AcceptRole);
            ask.addButton(QMessageBox::Cancel);
            ask.setDefaultButton(accept);
            ask.exec();
            if (ask.clickedButton() == accept)
                m_objects->deletePickedGroups();
        });
        m_objectMenu->setColourSource(m_colours);
        connect(m_objects, &ObjectController::compositionCreated,          this, &Editor::compositionCreated);
        connect(m_objects, &ObjectController::overlaysCommitted,      this, &Editor::overlaysCommitted);
        connect(m_objects, &ObjectController::pictureImportRequested, this, &Editor::pictureImportRequested);
        connect(m_objects, &ObjectController::selectionChanged,       this, &Editor::selectionChanged);
        // The mask tools are on SPECIALIZED TOOLS while one mask is selected; one armed when it stops being
        // selected falls back to Select.
        connect(m_objects, &ObjectController::subjectChanged,         this, [this] {
            showSubject();
            const bool mask = m_objects->canPaintMask();
            m_rail->showSet(mask ? std::optional(ToolSet::Mask) : std::nullopt);
            if (const Tool* armed = toolById(m_tool); armed && armed->set == ToolSet::Mask && !mask)
                setTool(QStringLiteral("select"));
            m_maskGesture->cancel();   // a lasso in flight was drawn for the mask selected before
            if (m_input)
                m_input->updateCursor();
        });

        // CANVAS: what a press, a drag, a drop or a wheel on the strip does under the armed tool. It does
        // the canvas's own part and reports the rest, which is wired here because it belongs elsewhere:
        // the colour pair to the rail, zoom to this shell, a dropped picture to the objects' import.
        m_input = new CanvasInput(m_view, m_objects, m_placement, m_maskGesture, this);
        connect(m_input, &CanvasInput::pictureDropped, this, [this](const QString& file, QPointF at) {
            m_objects->placePictureAt(file, at);
        });
        // Another kind of drag: kept while the owner wants it, so it may reach a page that takes it, which lights,
        // and a bubble there held under it until it lights too.
        connect(m_input, &CanvasInput::otherDrag, this, [this](QDropEvent* drag, QPointF at) {
            const bool    drop = drag->type() == QEvent::Drop;
            const int     page = m_layout.pageAtSceneY(at.y());
            const QString uid  = m_layout.anchorUidForPage(page);
            const auto    ask  = [&](const QString& onPage, bool dropped) {
                return m_pageDrop(*drag, DropAt{onPage, at, m_objects->dropArmed(), dropped});
            };
            const DropTakes wanted = m_pageDrop ? ask({}, false) : DropTakes::Nothing;
            if (wanted == DropTakes::Nothing)
                return;
            drag->acceptProposedAction();
            const bool takes = !uid.isEmpty() && ask(uid, false) != DropTakes::Nothing;
            if (!drop) {
                if (takes && wanted == DropTakes::Bubble)
                    m_objects->aimDrop(at);
                else
                    m_objects->endDrop();
                lightPage(takes ? page : -1);
                return;
            }
            lightPage(-1);
            if (takes)
                ask(uid, true);
            m_objects->endDrop();
        });
        connect(m_input, &CanvasInput::dragLeft, this, [this] {
            lightPage(-1);
            m_objects->endDrop();
        });
        connect(m_input, &CanvasInput::sampleRequested, this, [this](QPointF at, bool secondary) {
            if (!m_colours || !m_pages)
                return;
            if (const auto picked = sampleCanvas(*m_scene, m_layout, *m_pages, m_seamItems, at))
                m_colours->set(*picked, secondary);
        });
        connect(m_input, &CanvasInput::colourApplyRequested, this, [this](QPointF at, bool secondary) {
            if (m_colours)
                m_objects->applyColourAt(at, m_view->transform(),
                                         secondary ? m_colours->secondary() : m_colours->primary());
        });
        connect(m_input, &CanvasInput::zoomStepRequested, this, [this](int direction) {
            if (direction > 0)
                zoomIn();
            else
                zoomOut();
        });
        // Splitter behaviour (not expressible in the .ui): canvas absorbs resize, panels keep their width.
        ui->editorBody->setStretchFactor(0, 0);   // toolbox
        ui->editorBody->setStretchFactor(1, 1);   // canvas
        ui->editorBody->setStretchFactor(2, 0);   // right panel
        // Neither side column can be dragged under what its panel needs. The tool column knows that
        // because its panel is complete (the bubble's options are the widest of its panels); the right
        // column is told, because its panel is not yet.
        const int toolW = columnWidthFor(m_bubbleOptions);
        ui->toolColumn->setMinimumWidth(toolW);
        ui->rightPanel->setMinimumWidth(k_rightColumnPx);
        ui->editorBody->setChildrenCollapsible(false);   // no column can be dragged out of existence
        // It opens as wide as its panel would like, and can be dragged down to what the panel needs.
        const int toolStart = qMax(toolW, m_bubbleOptions->sizeHint().width()
                                              + m_bubbleOptions->style()->pixelMetric(QStyle::PM_ScrollBarExtent));
        ui->editorBody->setSizes({toolStart, 700, k_rightColumnPx});
        ui->toolColumn->setStretchFactor(0, 0);    // the common rail keeps its height
        ui->toolColumn->setStretchFactor(1, 0);    // the specialized rail too
        ui->toolColumn->setStretchFactor(2, 1);    // the options absorb the rest
        // The tools are never negotiable — the rail's minimum follows its own wrapping (see
        // ToolRail) — and the options keep a floor of their own, so neither can be shut by a drag.
        ui->toolOptionsStack->setMinimumHeight(k_toolOptionsFloorPx);
        ui->rightPanel->setStretchFactor(0, 2);    // object properties
        ui->rightPanel->setStretchFactor(1, 1);    // the object list
        // A third of the column, and stated rather than inferred: without sizes a splitter falls back to
        // its children's size hints, and the list's hint is one row tall — which is how it ended up a
        // sliver. QSplitter reads these as proportions, so the ratio is what survives, not the numbers.
        ui->rightPanel->setSizes({2, 1});
        // The tool column's default is set once it has its real height (resizeEvent): a splitter scales the sizes
        // it is given to the height it has, and rows of tiles must stay rows.
        m_pendingToolSplit = !restoreSplitterState();   // ...unless the artist has already moved them
        for (QSplitter* s : {ui->editorBody, ui->toolColumn, ui->rightPanel})
            showHandles(s);

        connect(m_rail, &ToolRail::toolPicked, this, &Editor::setTool);

        setTool(QStringLiteral("select"));   // the default state: select and move, no tool armed
    }

    showEmptyState();
}

void Editor::setTool(const QString& id)
{
    const Tool* tool = toolById(id);
    if (!tool)
        return;
    if (tool->set == ToolSet::Mask && !(m_objects && m_objects->canPaintMask()))
        return;   // not on the rail now: nothing it could draw on
    m_tool = tool->id;
    m_rail->setCurrent(m_tool);
    m_toolOptions->show(*tool);
    if (m_input)
        m_input->setTool(*tool);

    // What a left-drag on the **bare strip** does — the view's own business, and one property, which is
    // why Select and Pan are two tools. Both modes only act on a press no item took, so dragging an
    // object still moves it under either.
    //
    // **Order matters and must stay this way.** Leaving `ScrollHandDrag` makes the view unset the
    // viewport cursor, and entering it makes the view write an open hand; deciding our cursor after that
    // is what keeps the last word. Reverse these two lines and the pointer starts flickering again.
    m_view->setDragMode(tool->kind == ToolKind::Pan      ? QGraphicsView::ScrollHandDrag
                        : tool->kind == ToolKind::Select ? QGraphicsView::RubberBandDrag
                                                         : QGraphicsView::NoDrag);
    if (m_maskGesture) {
        if (tool->kind == ToolKind::Paint) {
            m_maskOptions->setTool(tool->maskTool);
            m_maskGesture->setStroke(m_maskOptions->stroke());
        }
        m_maskGesture->setArmed(tool->kind == ToolKind::Paint);   // before the cursor: the brush's ring is its cursor
    }
    if (m_input)
        m_input->updateCursor();

    // Only the *tool's own options* follow the tool: a tool that places one shape says so, and the
    // Bubble tool leaves the choice on the tiles. This replaced two gates that each existed to say
    // "this tool makes a shapeless object" — one here, one in the object controller.
    //
    // The object-state panel deliberately gets no such call. It describes whatever is **selected**, and
    // a tool chosen minutes ago must not decide what a bubble's properties look like — selecting a
    // balloon under the Text tool used to show nothing but its lettering, an effect with no visible
    // cause. Which groups that panel shows comes from the selected object's own kind instead.
    if (m_bubbleOptions) {
        m_bubbleOptions->setToolShape(tool->kind == ToolKind::Create ? tool->shape : std::nullopt);
        if (tool->optionsPage == QLatin1String("bubble"))
            m_bubbleOptions->showRows(tool->optionRows);
    }

    // What a placement puts down: a picture, or — when this is empty — a balloon. Told to the placement at
    // the moment the tool is armed.
    if (m_placement) {
        QString picture;
        if (tool->optionsPage == k_picturePage && m_pictureOptions) {
            // Arming with nothing chosen asks once, here: before any drag, so a file dialog never lands
            // in the middle of one. A cancelled dialog arms nothing, and TOOL OPTIONS says as much.
            if (m_pictureOptions->file().isEmpty())
                m_pictureOptions->choosePicture();
            picture = m_pictureOptions->file();
        }
        m_placement->setPicture(picture);
        // What a placement builds: a mask object or a censor for the tool that places one, else TOOL OPTIONS'
        // balloon.
        if (tool->places == Places::MaskObject)
            m_placement->setPrototype([] { return maskObject(); });
        else if (tool->places == Places::Censor)
            m_placement->setPrototype([this] { return m_censorOptions->prototype(); });
        else
            m_placement->setPrototype([this] { return m_bubbleOptions->prototype(); });
    }

    // The right column stays put under every tool, and **live** under every tool. It was briefly
    // hidden for Pan and Grade, which resized the canvas and made the strip jump sideways; then it was
    // merely greyed, on the grounds that its highlight would otherwise drift from a canvas whose items
    // were not selectable. Both were treating a symptom — the items are selectable now, so the list has
    // a selection to agree with and needs no gate at all.

    // An image editor always has an active layer for a colour tool to act on; here the strip is that
    // layer. Picking the Grade tool with nothing selected selects it, rather than opening on a panel
    // that can only say "select something first". A selection the artist made is left alone — the panel
    // explains instead.
    if (tool->kind == ToolKind::Grade && m_objects->subject() == Subject::None)
        m_objects->selectStrip();
}


void Editor::selectStrip()
{
    if (m_objects)
        m_objects->selectStrip();
}

void Editor::applyGrade(const Platemaker::Models::ColourCorrection& cc)
{
    m_cc = cc;
    if (m_objects) {
        QSet<QString> skipped;
        for (const auto& uid : cc.excludedInputUids)
            skipped.insert(QString::fromStdString(uid));
        m_objectStack->setExcludedPages(skipped);
    }
    showSubject();   // a selected strip or page describes the grade, so it follows it
    if (m_pages->setColourCorrection(cc))
        refreshGradePreview();
}

void Editor::showSubject()
{
    if (!m_objects || !m_stateStack)
        return;

    // The Grade tool acts on the selection, so it is told what that is whether or not it is showing.
    if (m_gradeOptions) {
        const auto s = m_objects->subject();
        m_gradeOptions->setTarget(s == Subject::Strip ? GradeToolOptions::Target::Strip
                                : s == Subject::Page ? GradeToolOptions::Target::Page
                                                                         : GradeToolOptions::Target::Other);
    }

    // Which panel answers is the selection's to decide; what it says is the stack's.
    switch (m_objects->subject()) {
    case Subject::Strip:
        m_stateStack->showStrip(m_layout, m_cc);
        return;
    case Subject::Page: {
        const int i = m_layout.pageForAnchor(m_objects->selectedPage());
        if (i < 0)
            break;
        m_stateStack->showPage(m_layout, i, m_cc);
        return;
    }
    case Subject::None:
    case Subject::Overlay:
    case Subject::Tail:
    case Subject::Words:
    case Subject::Body:
    case Subject::Mask:
        break;
    }
    m_stateStack->showObject();
}

void Editor::setColourCorrection(const Platemaker::Models::ColourCorrection& cc)
{
    applyGrade(cc);
    if (m_gradeOptions)
        m_gradeOptions->setColourCorrection(cc);   // the project is the source here — show it in the panel
}

void Editor::refreshGradePreview()
{
    m_pages->clearGraded();    // the grade changed → previous previews are stale
    if (m_item)
        m_item->update();
    updateVisiblePages();      // re-grade what's on screen (produceGraded runs for visible pages)
    if (m_objects)
        m_objects->refreshCensors();   // what a censor obscures was graded
}

Editor::~Editor()
{
    storeSplitterState();
    // Children go in the order they were made, so the object list (ui's) is destroyed before the scene —
    // and a scene removing a selected item announces a selection change on its way out, which the
    // controller would answer by writing to that list. Nothing the scene says during teardown is for anyone.
    m_scene->blockSignals(true);
    delete ui;
}

namespace {
//! One QSettings key per splitter. Prefixed, because the strip editor is not the only thing in here.
// The layout's version is in the key. A default that changes is only a default for whoever has never
// moved the splitter — everyone else has a saved state that would go on winning. In case new layout components are added,
// bumps this, so the old entries are ignored, and the user's own adjustments start again from the new
// proportions rather than from a sliver.
QString splitterKey(const QString& name) { return QStringLiteral("stripEditor/splitter/") + name; }
}

QAbstractScrollArea* Editor::canvas() const
{
    return m_view;
}

void Editor::setComparing(bool on)
{
    const QSignalBlocker quiet(m_compare);
    m_compare->setChecked(on);
    if (on == ui->toolColumn->isHidden())   // already laid out so
        return;
    if (on) {
        m_bodyState   = ui->editorBody->saveState();
        m_columnState = ui->toolColumn->saveState();
        m_panelState  = ui->rightPanel->saveState();
        if (const Tool* armed = toolById(m_tool); !armed || !inBasicRail(*armed))
            setTool(QStringLiteral("select"));   // its tile is hidden
        m_rail->setBasic(true);
        m_render->setEnabled(false);
        ui->toolColumn->hide();
        ui->rightPanel->insertWidget(0, ui->toolRail);   // the basic rail over the panels
        ui->rightPanel->setStretchFactor(0, 0);
        ui->editorBody->insertWidget(0, ui->rightPanel);   // the panels on the left, the script on the right
        // The strip has half the room it had: all of its width in view, once the diff beside it is laid out.
        QTimer::singleShot(0, this, &Editor::fitWidth);
    } else {
        ui->editorBody->insertWidget(2, ui->rightPanel);
        ui->toolColumn->insertWidget(0, ui->toolRail);
        m_rail->setBasic(false);
        m_render->setEnabled(true);
        ui->toolColumn->show();
        ui->editorBody->restoreState(m_bodyState);
        ui->toolColumn->restoreState(m_columnState);
        ui->rightPanel->restoreState(m_panelState);
    }
}

int Editor::stripRight() const
{
    if (m_layout.isEmpty())
        return m_view->viewport()->width();
    return m_view->mapFromScene(QPointF(m_layout.stripWidth(), 0)).x();
}

std::pair<int, int> Editor::pageSpan(const QString& inputUid) const
{
    const int page = m_layout.pageForAnchor(inputUid);
    if (page < 0)
        return {0, 0};
    return sceneSpan(m_layout.pageRect(page));
}

std::pair<int, int> Editor::sceneSpan(const QRectF& rect) const
{
    const int top = m_view->mapFromScene(rect.topLeft()).y();
    return {top + m_view->verticalScrollBar()->value(), m_view->mapFromScene(rect.bottomLeft()).y() - top};
}

std::pair<int, int> Editor::objectSpan(const QString& uid) const
{
    const Object* object = m_objects ? m_objects->object(uid) : nullptr;
    if (!object)
        return {0, 0};
    return sceneSpan(object->sceneBoundingRect());
}

bool Editor::restoreSplitterState()
{
    bool    toolsRestored = false;
    QSettings st;
    for (const auto& [name, splitter] : {std::pair{QStringLiteral("editorBody"), ui->editorBody},
                                         std::pair{QStringLiteral("toolRails"), ui->toolColumn},
                                         std::pair{QStringLiteral("rightPanel"), ui->rightPanel}}) {
        const QByteArray state = st.value(splitterKey(name)).toByteArray();
        if (!state.isEmpty() && splitter->restoreState(state) && splitter == ui->toolColumn)
            toolsRestored = true;
    }
    return toolsRestored;
}

void Editor::storeSplitterState() const
{
    // Only what was laid out: an editor never shown has splitters with no sizes (saved as -1 each), which read back
    // as a state and leave every pane at its minimum; nor the tool column before its default split was given.
    if (!m_shown)
        return;
    QSettings st;
    st.setValue(splitterKey(QStringLiteral("editorBody")),
                m_compare->isChecked() ? m_bodyState : ui->editorBody->saveState());
    if (!m_pendingToolSplit)
        st.setValue(splitterKey(QStringLiteral("toolRails")),
                    m_compare->isChecked() ? m_columnState : ui->toolColumn->saveState());
    st.setValue(splitterKey(QStringLiteral("rightPanel")),
                m_compare->isChecked() ? m_panelState : ui->rightPanel->saveState());
}

void Editor::setPreviewSource(const std::vector<Platemaker::Models::InputFile>&     inputs,
                                   const Platemaker::Models::OutputProfile&              outProfile,
                                   const std::vector<Platemaker::Models::CanvasProfile>& canvasProfiles,
                                   const std::vector<std::string>&                       canvasProfileIds,
                                   const QString&                                        cacheDir)
{
    // An unchanged feed keeps the built pages — but an empty layout still needs a rebuild, which is the
    // case on the very first feed and after a failed one.
    if (!m_pages->setFeed(inputs, outProfile, canvasProfiles, canvasProfileIds, cacheDir)
        && !m_layout.isEmpty())
        return;
    rebuildScene();
}

void Editor::rebuildScene()
{
    // The objects only show the document, so nothing is lost; but after clear() every tracked pointer is
    // dangling, so they are dropped first.
    m_objects->forgetItems();
    m_maskGesture->forgetItems();
    m_objects->setSyncing(true);  // scene->clear() drops the selection; that is not a user action
    m_scene->clear();           // deletes every item (incl. the StripItem)
    m_objects->setSyncing(false);
    m_item      = nullptr;
    m_pageLight = nullptr;
    m_seamItems.clear();
    m_layout.clear();
    m_pages->reset();

    // Ask the library where each page lands. This reads headers and decodes nothing, and the numbers
    // come from the same page-domain code a render uses — so the strip laid out here is the strip a
    // render would build, before any render exists.
    // Pages the render would skip are dropped here, which is what keeps every page below them at the
    // offset the render will give it.
    m_layout.build(m_pages->layoutPages(), m_pages->inputs());

    if (m_layout.isEmpty()) {
        showEmptyState();
        return;
    }

    m_scene->setSceneRect(0, 0, m_layout.stripWidth(), m_layout.stripHeight());
    // One item draws every page as its own image — no per-item seam. It pulls pixels lazily from the
    // page memory, and the editor's palette for a page that has none yet.
    m_item = new StripItem(m_layout, *m_pages, this);
    m_scene->addItem(m_item);
    m_objects->setStrip(m_item);
    addSeamItems();

    // Overlays are placed against the layout above, so they can only be built once it exists. The
    // scene's selection did not survive clear(), so re-apply it to whatever is still selected.
    m_objects->syncItems();
    m_objectStack->refresh();
    m_objects->reselect();

    // The zoom shown survives a new layout: 100% until the artist, or the workspace's saved layout, chose another.
    applyZoom(m_zoom);
    updateVisiblePages();       // start building what's on screen
}

void Editor::addSeamItems()
{
    // Where the output will be cut. Unlike the page joins, these are not visible in the strip itself,
    // and they are exactly what an author needs to see: a bubble that straddles one lands on both
    // slices. The render cuts every sliceHeight from the top of the strip, so that is what is drawn.
    const int step = m_pages->sliceHeight();
    if (step <= 0)
        return;

    // A thin, semi-transparent guide, in the palette's text colour so it reads in both themes without a
    // hardcoded colour.
    QColor c = palette().color(QPalette::WindowText);
    c.setAlpha(90);
    QPen pen(c);
    pen.setCosmetic(true);      // stays 1px regardless of zoom
    for (int top = step; top < m_layout.stripHeight(); top += step) {
        auto *seam = m_scene->addLine(0, top, m_layout.stripWidth(), top, pen);
        seam->setVisible(m_seams->isChecked());
        seam->setZValue(1);     // above the strip item
        m_seamItems.append(seam);
    }
}

void Editor::showEmptyState()
{
    m_objects->forgetItems();   // before clear(), for the reason given in rebuildScene()
    m_maskGesture->forgetItems();
    m_objects->setSyncing(true);
    m_scene->clear();
    m_objects->setSyncing(false);
    m_item      = nullptr;
    m_pageLight = nullptr;
    m_seamItems.clear();
    m_layout.clear();

    auto *text = m_scene->addSimpleText(
        tr("No pages to show.\nAdd input pages to the project to see the strip."));
    text->setBrush(palette().color(QPalette::WindowText));
    const QRectF b = text->boundingRect();
    m_scene->setSceneRect(b.adjusted(-40, -40, 40, 40));
    resetZoom();
}

// ---------------------------------------------------------------------------
// Lazy page build: proxy (blurry, instant) + the real page domain (sharp, async)
// ---------------------------------------------------------------------------

void Editor::updateVisiblePages()
{
    if (m_layout.isEmpty())
        return;
    // A closed editor builds nothing: it gave its pages back when it closed (hideEvent) and asks for the
    // ones on screen again when it is shown. A tab behind another is not closed, and keeps building.
    if (!isVisible())
        return;

    // The viewport mapped into scene coordinates → which pages intersect it.
    const QRectF vis = m_view->mapToScene(m_view->viewport()->rect()).boundingRect();
    int first = -1, last = -1;
    for (int i = 0; i < m_layout.pageCount(); ++i) {
        const Page& p = m_layout.page(i);
        if (p.top + p.size.height() >= vis.top() && p.top <= vis.bottom()) {
            if (first < 0) first = i;
            last = i;
        }
    }
    if (first < 0)
        return;

    first = qMax(0, first - k_prefetchPages);
    last  = qMin(m_layout.pageCount() - 1, last + k_prefetchPages);
    for (int i = first; i <= last; ++i) {
        m_pages->request(i);
        m_pages->produceGraded(i); // grade now if built; otherwise the build watcher grades it on arrival
    }
}

// ---------------------------------------------------------------------------
// Zoom
// ---------------------------------------------------------------------------

void Editor::applyZoom(double z)
{
    m_zoom = qBound(k_minZoomPercent / k_percent, z, k_maxZoomPercent / k_percent);
    QTransform t;
    t.scale(m_zoom, m_zoom);
    m_view->setTransform(t);
    {
        const QSignalBlocker quiet(m_zoomBox);   // shown, not asked for
        m_zoomBox->setValue(qRound(m_zoom * k_percent));
    }
    if (m_objects)
        m_objects->refreshChrome();   // the grips are a fixed size on screen, so their extent changes
    updateVisiblePages();       // zoom changes how many pages are on screen
    if (m_input)
        m_input->updateCursor();   // ...and what sits under a pointer that never moved
    emit zoomChanged();
}

void Editor::zoomIn()  { applyZoom(m_zoom + k_zoomStepPercent / k_percent); }
void Editor::zoomOut() { applyZoom(m_zoom - k_zoomStepPercent / k_percent); }
void Editor::resetZoom() { applyZoom(1.0); }

void Editor::fitWidth()
{
    if (m_layout.stripWidth() <= 0)
        return;
    // Explicit user fit — unlike the default, this MAY enlarge past 100% to fill the width.
    const int vw = m_view->viewport()->width() - m_view->verticalScrollBar()->width();
    if (vw > 0)
        applyZoom(static_cast<double>(vw) / static_cast<double>(m_layout.stripWidth()));
}

void Editor::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    // A closed editor gives its pages back — a long strip's are hundreds of MiB, and a closed editor is
    // only hidden (its project still needs it). Not on a minimised window (spontaneous), and not on the
    // hide Qt does in passing while a dock floats, docks or maximises: that one is shown again before the
    // event loop turns, so the release waits for it and lets a window still in use keep its pages.
    if (event->spontaneous())
        return;
    QTimer::singleShot(0, this, [this] {
        if (!isVisible())
            m_pages->reset();
    });
}

void Editor::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_shown = true;
    updateVisiblePages();   // what a closed editor gave back, and what it skipped while closed
}

void Editor::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_pendingToolSplit) {
        // Common 3.5 rows of tiles, specialized 2.5: each shows its tools and half a row more; the rest is TOOL
        // OPTIONS'. Only once the column holds all three: given less, a splitter shrinks each by its weight, and the
        // height that comes after goes to TOOL OPTIONS alone (its stretch), leaving the rails squeezed.
        const int common  = ToolRail::heightOfRows(k_commonRailRows);
        const int special = ToolRail::heightOfRows(k_specializedRailRows);
        const int rest    = ui->toolColumn->height() - common - special - 2 * ui->toolColumn->handleWidth();
        if (rest >= k_toolOptionsFloorPx) {
            m_pendingToolSplit = false;
            ui->toolColumn->setSizes({common, special, rest});
        }
    }
    updateVisiblePages();
}

// ---------------------------------------------------------------------------
// Text & bubbles
//
// The strip's scene *is* the strip at 1:1, so an overlay's scene position is its library placement
// plus its anchor page's top — no coordinate mapping layer, and the preview lands exactly where the
// render will put it.
// ---------------------------------------------------------------------------

void Editor::setOverlaySource(const std::vector<Platemaker::Models::StripOverlay>& overlays,
                              const Composition::Map&                                  compositions,
                              const std::vector<Platemaker::Models::OverlayGroup>&                  groups)
{
    m_objects->setSource(overlays, compositions, groups);
    if (m_input)
        m_input->updateCursor();   // an object may have arrived under, or vanished from beneath, a still pointer
}

void Editor::selectAfterFeed(const QStringList& uids)
{
    m_objects->selectAfterFeed(uids);
}

void Editor::hoverObject(const QString& uid)
{
    if (m_objects)
        m_objects->setHover(uid);
}

void Editor::selectWords(const QString& uid, ElementId words, bool alone)
{
    if (alone)
        m_objects->selectWords(uid, words);
    else
        m_objects->selectOverlay(uid);
}

QStringList Editor::pickedObjects() const
{
    return m_objects->pickedSubjects();
}

void Editor::flash(const QStringList& uids, const QColor& colour, int frameMs)
{
    // Next turn: an edit just applied feeds the strip its objects anew first.
    QTimer::singleShot(0, this, [this, uids, colour, frameMs] {
        bool first = true;
        for (const QString& uid : uids) {
            const Object* object = m_objects ? m_objects->object(uid) : nullptr;
            if (!object || !object->isVisible())
                continue;
            const QRectF rect = object->sceneBoundingRect();
            if (std::exchange(first, false))
                m_view->ensureVisible(rect);
            delete m_flashes.value(uid);   // its last one, where it stood then
            m_flashes.insert(uid, Flash::inScene(m_scene, rect, colour, frameMs));
        }
    });
}

QImage Editor::pagePicture(const QString& pageUid, int longest) const
{
    const int page = m_layout.pageForAnchor(pageUid);
    if (page < 0 || !m_item || longest <= 0)
        return {};
    const QRectF rect = m_layout.pageRect(page);
    if (rect.isEmpty())
        return {};
    // The pages and the objects only: the editor's own items over them (selection, seams, marks, the page light) are
    // hidden for the picture and shown again. By their boxes: a mark has no shape, so as not to take a click.
    QList<QGraphicsItem*> hidden;
    for (QGraphicsItem* item : m_scene->items(rect, Qt::IntersectsItemBoundingRect))
        if (!item->parentItem() && item != m_item && !dynamic_cast<const Object*>(item) && item->isVisible()) {
            item->hide();
            hidden.append(item);
        }
    const QSize size = rect.size().scaled(longest, longest, Qt::KeepAspectRatio).toSize();
    QImage      picture(size, QImage::Format_RGB32);
    picture.fill(Qt::white);
    {
        QPainter p(&picture);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        m_scene->render(&p, QRectF(QPointF(), QSizeF(size)), rect, Qt::IgnoreAspectRatio);
    }
    for (QGraphicsItem* item : std::as_const(hidden))
        item->show();
    return picture;
}

std::optional<QPointF> Editor::pagePoint(const QString& pageUid, const QPointF& fraction) const
{
    const int page = m_layout.pageForAnchor(pageUid);
    if (page < 0)
        return std::nullopt;
    const QRectF r = m_layout.pageRect(page);
    return r.topLeft() + QPointF(fraction.x() * r.width(), fraction.y() * r.height());
}

std::optional<QRectF> Editor::pageArea(const QString& pageUid) const
{
    const int page = m_layout.pageForAnchor(pageUid);
    if (page < 0 || m_layout.targetWidth() <= 0)
        return std::nullopt;
    const QRectF r = m_layout.pageRect(page);
    return QRectF(m_layout.fraction(r.left()), 0.0, m_layout.fraction(r.width()), m_layout.fraction(r.height()));
}

ElementRef Editor::pickedWords() const
{
    return m_objects->selectedWords();
}

void Editor::lightPage(int page)
{
    if (page < 0) {
        if (m_pageLight)
            m_pageLight->hide();
        return;
    }
    if (!m_pageLight) {
        m_pageLight = m_scene->addRect(QRectF(), Qt::NoPen);
        QColor light = palette().color(QPalette::Highlight);
        light.setAlpha(k_pageLightAlpha);
        m_pageLight->setBrush(light);
        m_pageLight->setZValue(k_pageLightZ);
    }
    m_pageLight->setRect(m_layout.pageRect(page));
    m_pageLight->show();
}

std::optional<Editor::NewBalloon> Editor::balloonSaying(const QString& text, const QString& pageUid, double level,
                                                        std::optional<QPointF> centre,
                                                        const QList<QRectF>& placed) const
{
    const int page = m_layout.pageForAnchor(pageUid);
    if (page < 0)
        return std::nullopt;
    Composition a = m_bubbleOptions->balloonPrototype();
    wordsOf(a)->text.body = text;
    Edits::fitToText(a);
    if (a.balloon)   // re-aimed at the fitted box, as a placement does
        for (BalloonTail& t : a.balloon->tails)
            t.tail.tip = firstTailTip(sizeOf(a));

    // The box centred across the page, its top at the level asked, or centred on the point given; the drawing (tails
    // too) kept on the page.
    const QRectF  pageRect = m_layout.pageRect(page);
    const QRectF  bounds   = Geometry::bounds(a);
    const QSizeF  box      = sizeOf(a);
    const qreal   lowest   = std::max(pageRect.top(), pageRect.bottom() - bounds.bottom());
    const qreal   leftmost = pageRect.left() - bounds.left();
    const qreal   left     = centre ? centre->x() - box.width() / 2 : pageRect.center().x() - box.width() / 2;
    const qreal   top      = centre ? centre->y() - box.height() / 2 : pageRect.top() + level * pageRect.height();
    const QPointF boxAt(std::clamp(left, leftmost, std::max(leftmost, pageRect.right() - bounds.right())),
                        std::clamp(top, pageRect.top(), lowest));
    if (centre)   // dropped: where the author let it go
        return NewBalloon{a, m_layout.anchoredOn(pageUid, boxAt + bounds.topLeft(), bounds.width()),
                          QRectF(boxAt + bounds.topLeft(), bounds.size())};

    // Made by ←: clear of the lettered objects on the page and of those just placed, under them, else beside them (a
    // picture is the art).
    QList<QRectF> taken = placed;
    for (QGraphicsItem* item : m_scene->items(pageRect))
        if (const auto* o = dynamic_cast<const Object*>(item); o && o->isVisible() && !o->composition().picture)
            taken.append(o->mapRectToScene(o->contentBounds()));
    const QPointF drawn = StripLayout::freePlace(pageRect, taken, bounds.size(), boxAt + bounds.topLeft(),
                                                 k_balloonRoom * pageRect.width());
    return NewBalloon{a, m_layout.anchoredOn(pageUid, drawn, bounds.width()), QRectF(drawn, bounds.size())};
}

void Editor::setAdvisories(Advisories* registry, const QString& projectUid)
{
    if (!m_advisoryBar) {
        // Appended to the root column, so it spans the editor's full width under everything else —
        // the same place a window puts a status bar, for the same reason.
        m_advisoryBar = new AdvisoryBar(registry, this);
        // Bottom right, the corner a status bar keeps its permanent items in — so the chips are in the
        // same place whichever window the artist is looking at them in.
        ui->rootLayout->addWidget(m_advisoryBar, 0, Qt::AlignRight);
    }
    m_advisoryBar->setProjectUid(projectUid);
}

void Editor::setAdvisoriesActive(bool active)
{
    if (m_advisoryBar)
        m_advisoryBar->setActive(active);
}



}  // namespace StripEdit
