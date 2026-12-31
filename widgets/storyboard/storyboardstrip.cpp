#include "storyboardstrip.hpp"

#include "canvas/pagesource.hpp"
#include "flash.hpp"
#include "objectstack/canvasmenu.hpp"
#include "panelpainter.hpp"
#include "scenestore.hpp"
#include "scrollsync.hpp"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDateTime>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

using Storyboard::k_paper;

namespace {

//! The room beside the strip and above it, where a frame reaching out of it can still be taken hold of.
constexpr int k_room = 48, k_asideRoom = 14;   //!< k_asideRoom: standing aside, where it is picked in and little else.

constexpr double k_minZoom = 0.05, k_maxZoom = 2.0;
constexpr double k_zoomStep = 1.15;   //!< One notch of Ctrl+wheel.

//! An edge is pulled from this near, and a frame sticks to a side or the middle from this near, in screen pixels.
constexpr double k_edgeReach = 6.0, k_stickReach = 8.0;
constexpr double k_handle    = 7.0;   //!< A handle's side.

constexpr double k_arrowStep = 10.0;   //!< An arrow key moves the picked frame this many drawing pixels.

//! A drag held this near the view's top or bottom scrolls it, at most this far a tick, a tick this often (ms).
constexpr int k_dragScrollEdge = 40, k_dragScrollFastest = 28, k_dragScrollTickMs = 16;

const QColor k_cut(0x1f, 0x6f, 0xc4), k_wrong(0xc6, 0x28, 0x28), k_done(0x77, 0x7c, 0x85);   //!< k_done: the end of a page that is drawn.

constexpr int    k_pictureWidth = 800;    //!< Pictures of pages are read so wide, in pixels: sharp enough beside a script, and a few fit in memory.
constexpr double k_paler        = 0.45;   //!< So much paper over them: they are done, and what is planned stands out.

//! How far @p value moves to stand on the nearest of @p marks within @p reach; 0 when none is that near.
double stick(double value, std::initializer_list<double> marks, double reach)
{
    double by = 0.0, nearest = reach;
    for (const double m : marks)
        if (std::abs(m - value) < nearest) {
            nearest = std::abs(m - value);
            by      = m - value;
        }
    return by;
}

Qt::CursorShape cursorOf(Qt::Edges edges, bool inside)
{
    const bool across = edges & (Qt::LeftEdge | Qt::RightEdge), down = edges & (Qt::TopEdge | Qt::BottomEdge);
    if (across && down)
        return edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge) ? Qt::SizeFDiagCursor
                                                                                                  : Qt::SizeBDiagCursor;
    if (across)
        return Qt::SizeHorCursor;
    return down ? Qt::SizeVerCursor : inside ? Qt::SizeAllCursor : Qt::ArrowCursor;
}

}  // namespace

StoryboardStrip::StoryboardStrip(QWidget* parent) : QAbstractScrollArea(parent), m_room(k_room)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    m_pictures = new StripEdit::PageSource(m_pictureLayout, this);
    connect(m_pictures, &StripEdit::PageSource::pageReady, viewport(), qOverload<>(&QWidget::update));
    viewport()->setMouseTracking(true);
    makeMenu();
    m_continue = new QPushButton(tr("Continue from here"), viewport());
    m_continue->setObjectName(QStringLiteral("storyboardContinue"));
    m_continue->setToolTip(tr("Plans a first panel after the pages you have drawn."));
    m_continue->setProperty("primary", true);
    m_continue->hide();
    connect(m_continue, &QPushButton::clicked, this, &StoryboardStrip::continueRequested);
    m_dragScroll.setInterval(k_dragScrollTickMs);
    connect(&m_dragScroll, &QTimer::timeout, this, [this] {
        verticalScrollBar()->setValue(verticalScrollBar()->value() + m_dragStep);
        drag(viewport()->mapFromGlobal(QCursor::pos()), QApplication::keyboardModifiers() & Qt::AltModifier);
    });
}

void StoryboardStrip::setScenes(SceneStore* scenes)
{
    m_scenes = scenes;
    connect(scenes, &SceneStore::changed, viewport(), qOverload<>(&QWidget::update));
}

void StoryboardStrip::setAside(bool aside)
{
    m_aside = aside;
    m_room = aside ? k_asideRoom : k_room;
    setHorizontalScrollBarPolicy(aside ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    fitBars();
    viewport()->update();
}

void StoryboardStrip::setTallest(int height)
{
    m_tallest = height;
    viewport()->update();
}

void StoryboardStrip::setScript(const Script::Document& script, const Storyboard::Drawing& drawing)
{
    m_drag.reset();
    m_dragScroll.stop();
    m_drawing            = drawing;
    m_drawing.page.width = std::max(1, drawing.page.width);
    take(script);
    if (m_picked >= m_panels.size())
        m_picked = -1;
}

void StoryboardStrip::setPictures(const std::vector<Platemaker::Models::InputFile>& inputs, const std::vector<Platemaker::Models::CanvasProfile>& canvasProfiles,
                                  const std::vector<std::string>& canvasProfileIds)
{
    Platemaker::Models::OutputProfile wide;
    wide.targetWidth = k_pictureWidth;
    const bool  other = m_pictures->setFeed(inputs, wide, canvasProfiles, canvasProfileIds, {});   // no proxies: they have their margins
    QStringList files;   // a page drawn over in its file is another picture
    for (const auto& input : inputs) {
        const QString path = QString::fromStdString(input.filePath);
        files << path + u'|' + QString::number(QFileInfo(path).lastModified().toMSecsSinceEpoch());
    }
    const QString of = files.join(u'\n');
    if (!other && of == m_picturesOf)
        return;
    m_picturesOf = of;
    m_pictures->reset();
    m_pictureLayout.build(m_pictures->layoutPages(), m_pictures->inputs());
    viewport()->update();
}

void StoryboardStrip::take(const Script::Document& script)
{
    m_script = script;
    m_panels = Storyboard::layOut(script);
    m_stack  = Storyboard::stackOf(m_panels);
    m_pages  = Storyboard::pagesOf(script);
    fitBars();
    viewport()->update();
}

void StoryboardStrip::pick(int panel, bool reveal)
{
    m_picked = panel >= 0 && panel < m_panels.size() ? panel : -1;
    viewport()->update();
    if (reveal && m_picked >= 0)
        this->reveal(m_picked);
}

void StoryboardStrip::reveal(int panel)
{
    const QRectF r = shown(m_panels[panel].rect);
    if (r.top() < 0 || r.bottom() > viewport()->height())   // its top a little below the view's
        verticalScrollBar()->setValue(verticalScrollBar()->value() + int(r.top()) - m_room);
}

void StoryboardStrip::flash(const QList<int>& panels, const QColor& colour, int frameMs)
{
    for (const auto& [panel, mark] : std::as_const(m_marks))
        delete mark;
    m_marks.clear();
    for (const int p : panels) {
        if (p < 0 || p >= m_panels.size())
            continue;
        if (m_marks.isEmpty())
            reveal(p);
        auto* mark = new QWidget(viewport());
        mark->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_marks.append({p, mark});
        Flash::overWidget(mark, colour, frameMs);
    }
    placeMarks();
}

void StoryboardStrip::placeMarks()
{
    for (const auto& [panel, mark] : std::as_const(m_marks)) {
        mark->setVisible(panel < m_panels.size());
        if (panel < m_panels.size())
            mark->setGeometry(shown(m_panels[panel].rect).toAlignedRect());
    }
    const bool drawn = !m_aside && !m_pages.isEmpty() && m_pages.last().picture;
    m_continue->setVisible(drawn);
    if (drawn) {
        const QRectF end = shown({0.0, *m_pages.last().bottom, 1.0, 0.0});
        m_continue->adjustSize();
        m_continue->move(int(end.center().x()) - m_continue->width() / 2, int(end.top()) + m_continue->height() / 2);
    }
}

void StoryboardStrip::scrollContentsBy(int dx, int dy)
{
    QAbstractScrollArea::scrollContentsBy(dx, dy);
    placeMarks();
}

QPointF StoryboardStrip::origin() const
{
    const double x = std::max(double(m_room), (viewport()->width() - scale()) / 2.0);
    return {x - horizontalScrollBar()->value(), double(m_room - verticalScrollBar()->value())};
}

QRectF StoryboardStrip::shown(const QRectF& r) const
{
    return {origin() + r.topLeft() * scale(), r.size() * scale()};
}

void StoryboardStrip::revealPage(int page)
{
    if (page < 0 || page >= m_pages.size())
        return;
    const Storyboard::Page& p   = m_pages[page];
    const double            top = p.top ? *p.top : m_panels[p.first].rect.top();   // one with no top has panels
    verticalScrollBar()->setValue(verticalScrollBar()->value() + int(shown({0.0, top, 1.0, 0.0}).top()) - m_room / 2);
}

double StoryboardStrip::end() const
{
    const bool cut = !m_pages.isEmpty() && m_pages.last().bottom;
    return cut ? *m_pages.last().bottom : Storyboard::lengthOf(m_panels) + Storyboard::Frame{}.gap;
}

void StoryboardStrip::fitBars()
{
    // Below its end, room to drag the last frame or its cut down.
    const int down   = int(end() * scale()) + m_room + viewport()->height() / 2;
    const int across = int(scale()) + 2 * m_room;
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(m_room);
    verticalScrollBar()->setRange(0, std::max(0, down - viewport()->height()));
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setRange(0, std::max(0, across - viewport()->width()));
    placeMarks();
}

void StoryboardStrip::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    fitBars();
}

void StoryboardStrip::zoomAt(double zoom, QPointF at)
{
    const QPointF held = onStrip(at);
    m_zoom             = std::clamp(zoom, k_minZoom, k_maxZoom);
    fitBars();
    const QPointF now = origin() + held * scale();
    horizontalScrollBar()->setValue(horizontalScrollBar()->value() + int(std::lround(now.x() - at.x())));
    verticalScrollBar()->setValue(verticalScrollBar()->value() + int(std::lround(now.y() - at.y())));
    viewport()->update();
    emit zoomChanged();
}

void StoryboardStrip::setZoom(double zoom)
{
    zoomAt(zoom, QRectF(viewport()->rect()).center());
}

void StoryboardStrip::fit()
{
    zoomAt(double(viewport()->width() - 2 * m_room) / m_drawing.page.width, {viewport()->width() / 2.0, double(m_room)});
}

void StoryboardStrip::fitPanels()
{
    constexpr double k_panels = 2.0;   // of the default size: one whole, and what stands above and below it
    const Storyboard::Frame usual;
    const double      high = (usual.gap + usual.height) * k_panels * m_drawing.page.width;
    zoomAt(std::min(double(viewport()->width() - 2 * m_room) / m_drawing.page.width, (viewport()->height() - m_room) / high),
           {viewport()->width() / 2.0, double(m_room)});
}

StoryboardStrip::Hit StoryboardStrip::hitAt(QPointF at) const
{
    const auto edgesOf = [&](int panel) {
        const QRectF r = shown(m_panels[panel].rect);
        Qt::Edges    edges;
        if (!isFixed(panel) && r.adjusted(-k_edgeReach, -k_edgeReach, k_edgeReach, k_edgeReach).contains(at)) {
            if (std::abs(at.x() - r.left()) <= k_edgeReach)
                edges |= Qt::LeftEdge;
            else if (std::abs(at.x() - r.right()) <= k_edgeReach)
                edges |= Qt::RightEdge;
            if (std::abs(at.y() - r.top()) <= k_edgeReach)
                edges |= Qt::TopEdge;
            else if (std::abs(at.y() - r.bottom()) <= k_edgeReach)
                edges |= Qt::BottomEdge;
        }
        return edges;
    };
    // The picked one's edges first: they are drawn over the rest. Then what lies on top.
    if (m_picked >= 0)
        if (const Qt::Edges edges = edgesOf(m_picked))
            return {m_picked, edges};
    for (const Storyboard::Page& page : m_pages)
        if (page.bottom && std::abs(at.y() - shown({0.0, *page.bottom, 1.0, 0.0}).top()) <= k_edgeReach && Storyboard::cutReach(m_script, page.box))
            return {-1, {}, page.box};
    for (auto p = m_stack.crbegin(); p != m_stack.crend(); ++p)
        if (const Qt::Edges edges = edgesOf(*p); edges || shown(m_panels[*p].rect).contains(at))
            return {*p, edges};
    return {};
}

void StoryboardStrip::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton) {
        m_panFrom = event->position().toPoint();
        viewport()->setCursor(Qt::ClosedHandCursor);
        return;
    }
    const bool right = event->button() == Qt::RightButton && !m_drag;
    if (event->button() != Qt::LeftButton && !right)
        return;
    const Hit hit = hitAt(event->position());
    if (hit.cut < 0) {
        pick(hit.panel, false);
        emit pickedByHand(hit.panel);
    }
    if (right) {
        const auto settings = StripEdit::CanvasMenuSettings::load();
        m_flickOpened       = hit.panel >= 0 && settings.flick && settings.form == StripEdit::CanvasMenuSettings::Form::Buttons;
        if (m_flickOpened)
            openMenu(event->position().toPoint(), true);
        return;
    }
    // The owner may have given the script back meanwhile: the drag starts from what is shown now.
    if ((hit.panel >= 0 && hit.panel < m_panels.size() && !isFixed(hit.panel)) || hit.cut >= 0)
        m_drag = Drag{hit, onStrip(event->position()), m_script};
}

void StoryboardStrip::mouseMoveEvent(QMouseEvent* event)
{
    const QPointF at = event->position();
    if (m_panFrom) {
        const QPoint step = at.toPoint() - *m_panFrom;
        m_panFrom         = at.toPoint();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - step.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - step.y());
        return;
    }
    if (event->buttons() & Qt::RightButton) {
        if (m_menu)
            m_menu->flickTo(viewport()->mapTo(m_menuArea, at.toPoint()));
        return;
    }
    if (!m_drag) {
        const Hit hit = hitAt(at);
        viewport()->setCursor(hit.cut >= 0 ? Qt::SplitVCursor : cursorOf(hit.edges, hit.panel >= 0 && !isFixed(hit.panel)));
        return;
    }
    if (!m_drag->moved
        && (at - (origin() + m_drag->from * scale())).manhattanLength() < QApplication::startDragDistance())
        return;
    m_drag->moved = true;
    m_dragStep    = Diff::edgeScroll(int(at.y()), viewport()->height(), k_dragScrollEdge, k_dragScrollFastest);
    if (m_dragStep == 0)
        m_dragScroll.stop();
    else if (!m_dragScroll.isActive())
        m_dragScroll.start();
    drag(at, event->modifiers() & Qt::AltModifier);
}

void StoryboardStrip::drag(QPointF at, bool alone)
{
    if (!m_drag)
        return;
    const auto [panel, edges, cut] = m_drag->hit;
    if (cut >= 0) {
        Script::Document script = m_drag->before;
        const double     by     = (onStrip(at) - m_drag->from).y();
        Storyboard::moveCut(script, cut, by + stickCut(m_drag->before, cut, by));
        take(script);
        return;
    }
    const QRectF was          = Storyboard::layOut(m_drag->before)[panel].rect;
    QPointF      by           = onStrip(at) - m_drag->from;
    const double reach        = k_stickReach / scale();
    if (!edges) {
        const double side = stick(was.left() + by.x(), {0.0}, reach), other = stick(was.right() + by.x(), {1.0}, reach);
        by.rx() += side != 0.0 ? side : other != 0.0 ? other : stick(was.center().x() + by.x(), {0.5}, reach);
    } else if (edges & (Qt::LeftEdge | Qt::RightEdge)) {
        by.rx() += stick((edges & Qt::LeftEdge ? was.left() : was.right()) + by.x(), {0.0, 1.0}, reach);
    }
    Script::Document script = m_drag->before;
    if (edges)
        Storyboard::resize(script, panel, edges, by, alone);
    else
        Storyboard::move(script, panel, by, alone);
    take(script);
}

double StoryboardStrip::stickCut(const Script::Document& script, int box, double by) const
{
    const QList<Storyboard::Page> pages = Storyboard::pagesOf(script);
    double                        nearest = k_stickReach / scale(), more = 0.0;
    const auto                    near = [&](double wanted) {
        if (std::abs(wanted - by) < nearest) {
            nearest = std::abs(wanted - by);
            more    = wanted - by;
        }
    };
    for (int p = 0; p < pages.size(); ++p) {
        if (pages[p].box != box || !pages[p].bottom)
            continue;
        for (const Storyboard::Drawing::Size& size : m_drawing.sizes) {
            const double tall = double(size.height) / m_drawing.page.width;
            if (pages[p].top)
                near(*pages[p].top + tall - *pages[p].bottom);
            if (p + 1 < pages.size() && pages[p + 1].bottom)
                near(*pages[p + 1].bottom - tall - *pages[p].bottom);
        }
    }
    return more;
}

void StoryboardStrip::endDrag(bool keep)
{
    if (!m_drag)
        return;
    const Drag done = *m_drag;
    m_drag.reset();
    m_dragScroll.stop();
    const Script::Document now = m_script;
    if (!keep) {
        take(done.before);
        return;
    }
    if (!done.moved || now == done.before)
        return;
    if (done.hit.cut >= 0) {
        const auto page = std::find_if(m_pages.cbegin(), m_pages.cend(), [&](const Storyboard::Page& p) { return p.box == done.hit.cut; });
        emit edited(now, tr("Move the end of page %1").arg(page - m_pages.cbegin() + 1));
    } else {
        emit edited(now, (done.hit.edges ? tr("Resize panel %1") : tr("Move panel %1")).arg(done.hit.panel + 1));
    }
}

void StoryboardStrip::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton)
        m_panFrom.reset();
    if (event->button() == Qt::LeftButton)
        endDrag(true);
    if (event->button() == Qt::RightButton && m_menu)
        m_menu->flickRelease(viewport()->mapTo(m_menuArea, event->position().toPoint()));
    const Hit hit = hitAt(event->position());
    viewport()->setCursor(hit.cut >= 0 ? Qt::SplitVCursor : cursorOf(hit.edges, hit.panel >= 0 && !isFixed(hit.panel)));
}

void StoryboardStrip::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (const Hit hit = hitAt(event->position()); event->button() == Qt::LeftButton && hit.panel >= 0)
        emit describeRequested(hit.panel);
}

void StoryboardStrip::wheelEvent(QWheelEvent* event)
{
    if (!(event->modifiers() & Qt::ControlModifier)) {
        QAbstractScrollArea::wheelEvent(event);
        return;
    }
    const double notches = event->angleDelta().y() / double(QWheelEvent::DefaultDeltasPerStep);
    zoomAt(m_zoom * std::pow(k_zoomStep, notches), event->position());
    event->accept();
}

bool StoryboardStrip::event(QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride && m_drag
        && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    }
    return QAbstractScrollArea::event(event);
}

void StoryboardStrip::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && m_drag) {
        endDrag(false);
        return;
    }
    const double step = k_arrowStep / m_drawing.page.width;
    QPointF      by;
    switch (event->key()) {
    case Qt::Key_Left: by = {-step, 0}; break;
    case Qt::Key_Right: by = {step, 0}; break;
    case Qt::Key_Up: by = {0, -step}; break;
    case Qt::Key_Down: by = {0, step}; break;
    default: break;
    }
    if (by.isNull() || m_picked < 0 || m_drag || isFixed(m_picked)) {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    Script::Document script = m_script;
    Storyboard::move(script, m_picked, by, event->modifiers() & Qt::AltModifier);
    if (!(script == m_script))
        emit edited(script, tr("Move panel %1").arg(m_picked + 1));
}

void StoryboardStrip::focusOutEvent(QFocusEvent* event)
{
    endDrag(false);
    QAbstractScrollArea::focusOutEvent(event);
}

void StoryboardStrip::makeMenu()
{
    const auto entry = [this](const QString& text, const char* name, const char* icon) {
        auto* a = new QAction(QIcon(QStringLiteral(":/icons/") + QLatin1StringView(icon)), text, this);
        a->setObjectName(QLatin1StringView(name));
        return a;
    };
    const auto group = [this](const QString& title) {
        auto* a = new QAction(title, this);
        a->setSeparator(true);
        addAction(a);
    };
    group(tr("Arrange"));
    for (const auto& [text, name, icon, did, up, all] :
         {std::tuple{tr("Bring to front"), "panelToFront", "objectmenu/to-front.svg", tr("Bring panel %1 to front"), true, true},
          {tr("Bring forward"), "panelForward", "objectmenu/forward.svg", tr("Bring panel %1 forward"), true, false},
          {tr("Send back"), "panelBackward", "objectmenu/backward.svg", tr("Send panel %1 back"), false, false},
          {tr("Send to back"), "panelToBack", "objectmenu/to-back.svg", tr("Send panel %1 to back"), false, true}}) {
        QAction* a = entry(text, name, icon);
        m_restacks.append({a, up, all});
        addAction(a);
        connect(a, &QAction::triggered, this, [this, did, up, all] {
            Script::Document script = m_script;
            Storyboard::restack(script, m_picked, up, all);
            emit edited(script, did.arg(m_picked + 1));
        });
    }
    group(tr("Panel"));
    m_editScene = entry(tr("Edit scene"), "panelEditScene", "objectmenu/edit-shape.svg");
    connect(m_editScene, &QAction::triggered, this, &StoryboardStrip::editSceneRequested);
    m_border = entry(tr("Border"), "panelBorder", "objectmenu/outline.svg");
    m_border->setCheckable(true);
    connect(m_border, &QAction::triggered, this, [this](bool on) {
        Script::Document  script = m_script;
        Storyboard::Frame frame  = m_panels[m_picked].frame;
        frame.border             = on;
        Storyboard::setFrame(script, m_picked, frame);
        emit edited(script, (on ? tr("Draw the border of panel %1") : tr("Leave out the border of panel %1")).arg(m_picked + 1));
    });
    m_add = entry(tr("Add panel after"), "panelAdd", "script/add-panel.svg");
    connect(m_add, &QAction::triggered, this, &StoryboardStrip::addRequested);
    m_delete = entry(tr("Delete panel"), "panelDelete", "script/delete.svg");
    m_delete->setToolTip(tr("Its texts stay, said in the panel above."));
    connect(m_delete, &QAction::triggered, this, &StoryboardStrip::deleteRequested);
    addActions({m_editScene, m_border, m_add, m_delete});
}

void StoryboardStrip::openMenu(QPoint at, bool flicking)
{
    if (m_menu)
        m_menu->close();
    if (m_picked < 0)
        return;
    for (const Restack& r : std::as_const(m_restacks)) {
        Script::Document script = m_script;
        Storyboard::restack(script, m_picked, r.up, r.all);
        r.action->setEnabled(!(script == m_script) && !isFixed(m_picked));
    }
    m_editScene->setEnabled(!m_aside);   // it is being edited
    m_add->setEnabled(!m_aside);         // it would be typed in the script, which is away
    m_border->setEnabled(!isFixed(m_picked));
    m_border->setChecked(m_panels[m_picked].frame.border);

    const auto settings = StripEdit::CanvasMenuSettings::load();
    if (settings.form == StripEdit::CanvasMenuSettings::Form::List) {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addActions(actions());
        menu->popup(viewport()->mapToGlobal(at));
        return;
    }
    // Where the strip editor's menu has the like of them, they are in its places.
    QAction *front = m_restacks[0].action, *forward = m_restacks[1].action, *backward = m_restacks[2].action, *back = m_restacks[3].action;
    m_menu = StripEdit::CanvasMenu::open(m_menuArea, viewport()->mapTo(m_menuArea, at), {m_add, forward, m_delete, front, backward, back, m_editScene},
                                         actions(), settings, flicking);
}

void StoryboardStrip::contextMenuEvent(QContextMenuEvent* event)
{
    if (std::exchange(m_flickOpened, false) || m_drag)
        return;
    const bool byKey = event->reason() == QContextMenuEvent::Keyboard;
    if (byKey && m_picked >= 0) {
        reveal(m_picked);
        openMenu((shown(m_panels[m_picked].rect) & QRectF(viewport()->rect())).center().toPoint(), false);
    } else if (!byKey && hitAt(event->pos()).panel >= 0) {
        openMenu(event->pos(), false);
    }
}

void StoryboardStrip::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(viewport()->rect(), palette().color(QPalette::Mid));
    painter.fillRect(shown({0.0, 0.0, 1.0, m_pages.isEmpty() ? viewport()->height() / scale() : end()}), k_paper);

    if (m_pages.isEmpty()) {
        painter.setPen(Storyboard::PanelLook{}.muted);
        painter.drawText(shown({0.0, 0.0, 1.0, 0.5}), Qt::AlignCenter | Qt::TextWordWrap,
                         tr("Each panel of the script gets a frame here."));
        return;
    }

    const QRectF view(viewport()->rect());
    const auto sceneOf = [this](const Script::Text& panel, double width) -> Storyboard::ScenePicture {
        const SceneStore::Shown shown = m_scenes->shown(panel, Storyboard::coloursOf(m_script, &panel), int(std::ceil(width * devicePixelRatioF())));
        return {shown.image, shown.part, !shown.problem.isEmpty() ? shown.problem : tr("Drawing %1…").arg(panel.scene.file())};
    };
    for (const Storyboard::Page& page : std::as_const(m_pages))
        if (page.picture && shown({0.0, *page.top, 1.0, *page.bottom - *page.top}).intersects(view))
            drawPicture(painter, page);
    const QColor                   guide = Storyboard::coloursOf(m_script).guide;
    const Storyboard::PanelPainter panels{painter, m_script, font(), origin(), scale(), {.line = guide}, sceneOf},
        fixed{painter, m_script, font(), origin(), scale(), {.line = guide, .bare = true}};
    for (const int p : std::as_const(m_stack))
        if (shown(m_panels[p].rect).intersects(view))
            (m_panels[p].fixed ? fixed : panels).drawPanel(m_panels[p], p + 1);
    for (int p = 0; p < m_pages.size(); ++p)
        drawCut(painter, p);

    if (m_picked < 0)
        return;
    const QRectF r = shown(m_panels[m_picked].rect);
    const QColor c = palette().color(QPalette::Highlight);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(c, 2));
    painter.drawRect(r);
    if (isFixed(m_picked))
        return;
    painter.setPen(QPen(k_paper, 1));
    painter.setBrush(c);
    for (const double x : {r.left(), r.center().x(), r.right()})
        for (const double y : {r.top(), r.center().y(), r.bottom()})
            if (QPointF(x, y) != r.center())
                painter.drawRect(QRectF(x - k_handle / 2, y - k_handle / 2, k_handle, k_handle));
}

int StoryboardStrip::pictureOf(const Storyboard::Page& page) const
{
    const QString id = Script::valueOf(m_script.pages[page.box].meta, Script::k_pageId);
    for (int i = 0; i < m_pictureLayout.pageCount(); ++i)
        if (m_pictureLayout.page(i).inputUid == id)
            return i;
    return -1;
}

void StoryboardStrip::drawPicture(QPainter& painter, const Storyboard::Page& page)
{
    const QRectF r = shown({0.0, *page.top, 1.0, *page.bottom - *page.top});
    const int    i = pictureOf(page);
    if (const QPixmap picture = i < 0 ? QPixmap() : m_pictures->pageOf(i); !picture.isNull()) {
        painter.save();
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.setOpacity(1.0 - k_paler);
        painter.drawPixmap(r, picture, QRectF(picture.rect()));
        painter.restore();
        return;
    }
    if (i >= 0)
        m_pictures->request(i);
    painter.setPen(Storyboard::PanelLook{}.muted);
    painter.drawText((r & QRectF(viewport()->rect())).adjusted(m_room, 0, -m_room, 0), Qt::AlignCenter | Qt::TextWordWrap, tr("Reading the page…"));
}

void StoryboardStrip::drawCut(QPainter& painter, int page) const
{
    const Storyboard::Page& p = m_pages[page];
    if (!p.bottom)
        return;
    constexpr double k_past = 14.0;   // the line past the strip's sides: a cut, not a line of the drawing
    const QRectF     r      = shown({0.0, *p.bottom, 1.0, 0.0});
    const auto       height = p.height(m_drawing.page.width);
    const bool       past   = height && m_tallest > 0 && *height > m_tallest;
    const int        across = Storyboard::panelAcross(m_script, page);
    const QColor     colour = across >= 0 ? k_wrong : p.picture ? k_done : past ? k_wrong : k_cut;
    painter.setPen(QPen(colour, 2, Qt::DashLine));
    painter.drawLine(QPointF(r.left() - k_past, r.top()), QPointF(r.right() + k_past, r.top()));

    QString says = tr("Page %1").arg(page + 1);
    if (height) {
        says += tr("  %1 px").arg(QLocale().toString(*height));
        const auto size = std::find_if(m_drawing.sizes.cbegin(), m_drawing.sizes.cend(),
                                       [&](const Storyboard::Drawing::Size& s) { return s.height == *height; });
        says += across >= 0 ? tr("  through panel %1").arg(across + 1) : p.picture ? u"  " + QFileInfo(m_pictureLayout.page(pictureOf(p)).sourcePath).fileName() : past ? tr("  too tall") : size != m_drawing.sizes.cend() ? u"  " + size->name : tr("  new size");
    }
    painter.setFont(font());
    const QFontMetricsF metrics(font());
    const QSizeF        tag(metrics.horizontalAdvance(says) + metrics.height(), metrics.height() * 1.3);
    // Beside the strip while there is room, else on its right end: above the line, on the page it speaks of.
    const bool   beside = r.right() + k_past + tag.width() <= viewport()->width();
    const QRectF at(QPointF(beside ? r.right() + k_past : r.right() - tag.width(), r.top() - tag.height()), tag);
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour);
    painter.drawRoundedRect(at, 3, 3);
    painter.setPen(k_paper);
    painter.drawText(at, Qt::AlignCenter, says);
}
