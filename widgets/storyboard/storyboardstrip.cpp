#include "storyboardstrip.hpp"

#include "scrollsync.hpp"

#include <QApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {

//! The room beside the strip and above it, where a frame reaching out of it can still be taken hold of.
constexpr int k_room = 48;

constexpr double k_minZoom = 0.05, k_maxZoom = 2.0;
constexpr double k_zoomStep = 1.15;   //!< One notch of Ctrl+wheel.

//! An edge is pulled from this near, and a frame sticks to a side or the middle from this near, in screen pixels.
constexpr double k_edgeReach = 6.0, k_stickReach = 8.0;
constexpr double k_handle    = 7.0;   //!< A handle's side.

constexpr double k_arrowStep = 10.0;   //!< An arrow key moves the picked frame this many drawing pixels.

//! A drag held this near the view's top or bottom scrolls it, at most this far a tick, a tick this often (ms).
constexpr int k_dragScrollEdge = 40, k_dragScrollFastest = 28, k_dragScrollTickMs = 16;

// On the strip, in its widths.
constexpr double k_letters    = 30.0 / 800.0;   //!< The Balloon tool's letters (30 px) on a strip published 800 wide.
constexpr double k_note       = 0.032;          //!< The letters of what a panel shows.
constexpr double k_line       = 0.005;          //!< A frame's drawn line.
constexpr double k_inset      = 0.05;           //!< The words from the frame's sides.
constexpr double k_widest     = 0.62;           //!< A balloon at most this much of its frame's width.

//! Letters smaller than this on the screen are a grey nobody reads: not drawn.
constexpr double k_smallestLetters = 4.0;

//! A panel's number is never smaller than this on the screen: it is what tells the panels apart from afar.
constexpr double k_smallestNumber = 11.0;

const QColor k_paper(0xff, 0xff, 0xff), k_panelGround(0xec, 0xee, 0xf1), k_ink(0x20, 0x20, 0x20),
    k_muted(0x77, 0x7c, 0x85), k_cut(0x1f, 0x6f, 0xc4), k_wrong(0xc6, 0x28, 0x28);

QFont lettersOf(const QFont& base, double px)
{
    QFont f = base;
    f.setPixelSize(std::max(1, int(std::lround(px))));
    return f;
}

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

StoryboardStrip::StoryboardStrip(QWidget* parent) : QAbstractScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    m_dragScroll.setInterval(k_dragScrollTickMs);
    connect(&m_dragScroll, &QTimer::timeout, this, [this] {
        verticalScrollBar()->setValue(verticalScrollBar()->value() + m_dragStep);
        drag(viewport()->mapFromGlobal(QCursor::pos()), QApplication::keyboardModifiers() & Qt::AltModifier);
    });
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

void StoryboardStrip::take(const Script::Document& script)
{
    m_script = script;
    m_panels = Storyboard::layOut(script);
    m_pages  = Storyboard::pagesOf(script);
    fitBars();
    viewport()->update();
}

void StoryboardStrip::pick(int panel, bool reveal)
{
    m_picked = panel >= 0 && panel < m_panels.size() ? panel : -1;
    viewport()->update();
    if (!reveal || m_picked < 0)
        return;
    const QRectF r = shown(m_panels[m_picked].rect);
    if (r.top() < 0 || r.bottom() > viewport()->height())   // its top a little below the view's
        verticalScrollBar()->setValue(verticalScrollBar()->value() + int(r.top()) - k_room);
}

QPointF StoryboardStrip::origin() const
{
    const double x = std::max(double(k_room), (viewport()->width() - scale()) / 2.0);
    return {x - horizontalScrollBar()->value(), double(k_room - verticalScrollBar()->value())};
}

QRectF StoryboardStrip::shown(const QRectF& r) const
{
    return {origin() + r.topLeft() * scale(), r.size() * scale()};
}

void StoryboardStrip::revealPage(int page)
{
    if (page < 0 || page >= m_pages.size())
        return;
    const double top = m_pages[page].top.value_or(m_panels[m_pages[page].first].rect.top());
    verticalScrollBar()->setValue(verticalScrollBar()->value() + int(shown({0.0, top, 1.0, 0.0}).top()) - k_room / 2);
}

void StoryboardStrip::fitBars()
{
    // Below the last frame, room to drag it down.
    const int down   = int(Storyboard::lengthOf(m_panels) * scale()) + k_room + viewport()->height() / 2;
    const int across = int(scale()) + 2 * k_room;
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(k_room);
    verticalScrollBar()->setRange(0, std::max(0, down - viewport()->height()));
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setRange(0, std::max(0, across - viewport()->width()));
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
    zoomAt(double(viewport()->width() - 2 * k_room) / m_drawing.page.width, {viewport()->width() / 2.0, double(k_room)});
}

void StoryboardStrip::fitPanels()
{
    constexpr double k_panels = 2.0;   // of the default size: one whole, and what stands above and below it
    const Storyboard::Frame usual;
    const double      high = (usual.gap + usual.height) * k_panels * m_drawing.page.width;
    zoomAt(std::min(double(viewport()->width() - 2 * k_room) / m_drawing.page.width, (viewport()->height() - k_room) / high),
           {viewport()->width() / 2.0, double(k_room)});
}

StoryboardStrip::Hit StoryboardStrip::hitAt(QPointF at) const
{
    const auto edgesOf = [&](int panel) {
        const QRectF r = shown(m_panels[panel].rect);
        Qt::Edges    edges;
        if (r.adjusted(-k_edgeReach, -k_edgeReach, k_edgeReach, k_edgeReach).contains(at)) {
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
    // The picked one's edges first: they are drawn over the rest. Then what is drawn last.
    if (m_picked >= 0)
        if (const Qt::Edges edges = edgesOf(m_picked))
            return {m_picked, edges};
    for (const Storyboard::Page& page : m_pages)
        if (page.bottom && std::abs(at.y() - shown({0.0, *page.bottom, 1.0, 0.0}).top()) <= k_edgeReach)
            return {-1, {}, page.box};
    for (int p = int(m_panels.size()) - 1; p >= 0; --p)
        if (const Qt::Edges edges = edgesOf(p); edges || shown(m_panels[p].rect).contains(at))
            return {p, edges};
    return {};
}

void StoryboardStrip::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton) {
        m_panFrom = event->position().toPoint();
        viewport()->setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    const Hit hit = hitAt(event->position());
    if (hit.cut < 0) {
        pick(hit.panel, false);
        emit pickedByHand(hit.panel);
    }
    // The owner may have given the script back meanwhile: the drag starts from what is shown now.
    if ((hit.panel >= 0 && hit.panel < m_panels.size()) || hit.cut >= 0)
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
    if (!m_drag) {
        const Hit hit = hitAt(at);
        viewport()->setCursor(hit.cut >= 0 ? Qt::SplitVCursor : cursorOf(hit.edges, hit.panel >= 0));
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
    const Hit hit = hitAt(event->position());
    viewport()->setCursor(hit.cut >= 0 ? Qt::SplitVCursor : cursorOf(hit.edges, hit.panel >= 0));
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
    if (by.isNull() || m_picked < 0 || m_drag) {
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

void StoryboardStrip::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(viewport()->rect(), palette().color(QPalette::Mid));
    const double length = std::max(Storyboard::lengthOf(m_panels) + Storyboard::Frame{}.gap, viewport()->height() / scale());
    painter.fillRect(shown({0.0, 0.0, 1.0, length}), k_paper);

    if (m_panels.isEmpty()) {
        painter.setPen(k_muted);
        painter.drawText(shown({0.0, 0.0, 1.0, 0.5}), Qt::AlignCenter | Qt::TextWordWrap,
                         tr("Each panel of the script gets a frame here."));
        return;
    }

    const QRectF view(viewport()->rect());
    for (int p = 0; p < m_panels.size(); ++p)
        if (shown(m_panels[p].rect).intersects(view))
            drawPanel(painter, p);
    // Over every frame: a balloon may reach out of its own.
    for (int p = 0; p < m_panels.size(); ++p)
        drawWords(painter, p);
    for (int p = 0; p < m_pages.size(); ++p)
        drawCut(painter, p);

    if (m_picked < 0)
        return;
    const QRectF r = shown(m_panels[m_picked].rect);
    const QColor c = palette().color(QPalette::Highlight);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(c, 2));
    painter.drawRect(r);
    painter.setPen(QPen(k_paper, 1));
    painter.setBrush(c);
    for (const double x : {r.left(), r.center().x(), r.right()})
        for (const double y : {r.top(), r.center().y(), r.bottom()})
            if (QPointF(x, y) != r.center())
                painter.drawRect(QRectF(x - k_handle / 2, y - k_handle / 2, k_handle, k_handle));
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
    const QColor     colour = past ? k_wrong : k_cut;
    painter.setPen(QPen(colour, 2, Qt::DashLine));
    painter.drawLine(QPointF(r.left() - k_past, r.top()), QPointF(r.right() + k_past, r.top()));

    QString says = tr("Page %1").arg(page + 1);
    if (height) {
        says += tr("  %1 px").arg(QLocale().toString(*height));
        const auto size = std::find_if(m_drawing.sizes.cbegin(), m_drawing.sizes.cend(),
                                       [&](const Storyboard::Drawing::Size& s) { return s.height == *height; });
        says += past ? tr("  too tall") : size != m_drawing.sizes.cend() ? u"  " + size->name : tr("  new size");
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

void StoryboardStrip::drawPanel(QPainter& painter, int panel) const
{
    const Storyboard::Placed& placed = m_panels[panel];
    const Script::Text& says   = m_script.pages[placed.page].texts[placed.text];
    const QRectF        r      = shown(placed.rect);
    painter.setBrush(k_panelGround);
    painter.setPen(placed.frame.border ? QPen(k_ink, std::max(1.0, k_line * scale()), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin)
                                       : QPen(k_muted, 1, Qt::DashLine));   // there, though nothing is drawn round it
    painter.drawRect(r);

    // Its number, readable at any zoom, in the corner.
    painter.setFont(lettersOf(font(), std::max(k_smallestNumber, k_letters * scale())));
    const QString number = QString::number(panel + 1);
    const double  side   = painter.fontMetrics().height() * 1.25;
    const QRectF  tag(r.topLeft(), QSizeF(std::max(side, painter.fontMetrics().horizontalAdvance(number) + side / 2), side));
    painter.fillRect(tag, k_ink);
    painter.setPen(k_paper);
    painter.drawText(tag, Qt::AlignCenter, number);

    if (k_note * scale() < k_smallestLetters || says.text.isEmpty())
        return;
    painter.setFont(lettersOf(font(), k_note * scale()));
    painter.setPen(k_muted);
    const double inset = k_inset * scale();
    painter.save();
    painter.setClipRect(r);
    // Along its bottom, where the words above it leave it free the longest.
    painter.drawText(r.adjusted(inset, inset, -inset, -inset), Qt::AlignHCenter | Qt::AlignBottom | Qt::TextWordWrap, says.text);
    painter.restore();
}

void StoryboardStrip::drawWords(QPainter& painter, int panel) const
{
    const Storyboard::Placed&        placed = m_panels[panel];
    const QList<Script::Text>& texts  = m_script.pages[placed.page].texts;
    const int                  end    = placed.text + Script::panelSize(m_script.pages[placed.page], placed.text);
    if (end == placed.text + 1 || k_letters * scale() < k_smallestLetters)
        return;
    const QRectF r = shown(placed.rect);
    painter.setFont(lettersOf(font(), k_letters * scale()));
    const double em = k_letters * scale(), inset = k_inset * scale();
    double       y  = r.top() + std::max(2.5 * em, 2.0 * k_smallestNumber);   // under its number
    bool         left = true;
    QString      speaker = Script::valueOf(texts[placed.text + 1].meta, Script::k_speaker);
    for (int t = placed.text + 1; t < end; ++t) {
        if (texts[t].text.isEmpty() || Script::valueOf(texts[t].meta, Script::k_keptOut) == Script::k_yes)
            continue;
        // Who speaks next speaks from the other side, as balloons are read.
        if (const QString who = Script::valueOf(texts[t].meta, Script::k_speaker); who != speaker) {
            speaker = who;
            left    = !left;
        }
        const QRectF words = painter.fontMetrics().boundingRect(QRect(0, 0, int(r.width() * k_widest), 1 << 20),
                                                                Qt::AlignHCenter | Qt::TextWordWrap, texts[t].text);
        const QSizeF size(words.width() + 1.8 * em, words.height() + 1.2 * em);
        const QRectF balloon(QPointF(left ? r.left() + inset : r.right() - inset - size.width(), y), size);
        painter.setBrush(k_paper);
        painter.setPen(QPen(k_ink, std::max(1.0, 0.08 * em)));
        painter.drawRoundedRect(balloon, em, em);
        painter.drawText(balloon, Qt::AlignCenter | Qt::TextWordWrap, texts[t].text);
        y = balloon.bottom() + 0.6 * em;
    }
}
