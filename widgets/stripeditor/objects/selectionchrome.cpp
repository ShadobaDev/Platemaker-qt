#include "objects/selectionchrome.hpp"

#include <QFile>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QPainter>
#include <QStyleOptionGraphicsItem>

#include <QSvgRenderer>
#include <QtMath>

#include <algorithm>
#include <cmath>

#include "geometry.hpp"

namespace StripEdit {

namespace {

//! Above every object, the placement rubber band (1000) included: the chrome is never covered.
constexpr qreal k_chromeZ = 1.0e6;
//! An edge grip is offered only when the edge is at least this many grip spans long on screen, so its
//! midpoint square never collides with the corners — the GIMP rule for small boxes.
constexpr qreal k_edgeMinSpans = 3.0;

//! The overflow outline's colour. The palette has no role that means "something is wrong", and the
//! highlight it does have is what the rest of the chrome is drawn in — so this one is said outright.
const QColor k_overflowColour(220, 40, 40);
//! The picked words' frame: its pen's width in screen pixels, and how much lighter than the others' (QColor::lighter()).
constexpr int k_markedFrameWidth   = 2;
constexpr int k_markedFrameLighter = 150;

constexpr Grip k_corners[] = {Grip::TopLeft, Grip::TopRight, Grip::BottomLeft, Grip::BottomRight};
constexpr Grip k_edges[]   = {Grip::Top, Grip::Bottom, Grip::Left, Grip::Right};

//! A square of side @p s centred on @p c.
QRectF square(const QPointF& c, qreal s)
{
    return QRectF(c.x() - s / 2, c.y() - s / 2, s, s);
}

//! How much of a grip span a "+" is drawn across: smaller than a node, so the two read apart.
constexpr qreal k_plusSpan = 0.7;
//! A Curve's handle, a diamond, across in grip spans: smaller than the node it leaves.
constexpr qreal k_tangentSpan = 0.9;
//! Where the line to a Curve's handle starts, in grip spans from its node: past the node square's corner.
constexpr qreal k_tangentGap = 0.75;
//! The stroke of the handles drawn as the negative of what is under them, in screen pixels.
constexpr qreal k_negativePx = 2.0;
//! The radius arrow's length, in grip spans.
constexpr qreal k_arrowSpan = 2.4;
//! The square that answers a press on the radius arrow, in grip spans: wider than the arrow, which is
//! thin across, so it is easy to hit.
constexpr qreal k_arrowHitSpan = 3.2;
//! The fade cross's dots, in grip spans: the start a ring, the end a dot that fits inside it, so the two
//! sitting together (a side that does not fade) still read as two.
constexpr qreal k_fadeRingSpan  = 1.0;
constexpr qreal k_fadeDotSpan   = 0.5;
//! The cross's centre, a dot across in grip spans, larger than an end's; its arms keep further than its
//! edge from it, so no pixel is crossed twice.
constexpr qreal k_fadeCentreSpan = 0.8;
//! The words' anchor: a ring this many grip spans across, its cross reaching this far past it (in its radius).
constexpr qreal k_anchorSpan  = 1.2;
constexpr qreal k_anchorCross = 1.5;
constexpr qreal k_fadeCentreGap  = 0.7;

//! The square a shape handle answers a press in.
QRectF shapeHandleRect(const QPointF& at, Geometry::Handle::Glyph glyph, qreal s)
{
    return square(at, glyph == Geometry::Handle::Glyph::Arrow ? s * k_arrowHitSpan : s);
}

//! The radius handle's drawing, pointing along x, with its FILL and OUTLINE still to be coloured.
const QByteArray& radiusArrowSvg()
{
    static const QByteArray svg = [] {
        QFile f(QStringLiteral(":/icons/handles/radius.svg"));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }();
    return svg;
}

} // namespace

SelectionChrome::SelectionChrome(const QGraphicsView* view)
    : m_view(view)
{
    setZValue(k_chromeZ);
    // A right press is the context menu's, and is let through to the object below; this item only picks
    // the node under it first, so the menu is that node's.
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
}

qreal SelectionChrome::span() const
{
    const qreal zoom = m_view ? m_view->transform().m11() : 1.0;
    return k_gripScreenPx / (zoom > 0.0 ? zoom : 1.0);
}

QList<Object*> SelectionChrome::subjects() const
{
    QList<Object*> out;
    if (!scene())
        return out;
    for (QGraphicsItem* gi : scene()->selectedItems()) {
        auto* o = dynamic_cast<Object*>(gi);
        if (o && o->isVisible() && !o->isOrphaned())
            out.append(o);
    }
    // Topmost first: where two selected objects' grips overlap, the one drawn on top is the one taken.
    std::sort(out.begin(), out.end(),
              [](const Object* a, const Object* b) { return a->zValue() > b->zValue(); });
    return out;
}

QRectF SelectionChrome::gripRect(const Object* o, Grip grip, qreal s) const
{
    // While one of its tails is the subject, the box is not: its grips are not shown, so they do not
    // resize either — what looks selected is what an edit will change. Nor while its shape is edited,
    // when the outline's own handles take their place.
    // A chain is moved as one and never resized as one: a bubble of it picked has its own grips.
    if (o->hasFocusedHandles() || o->shapeEditing() || (o->isChain() && o->pickedBody().isNull()))
        return {};

    const QRectF box = o->chromeBox();
    switch (grip) {
    case Grip::TopLeft:     return square(box.topLeft(), s);
    case Grip::TopRight:    return square(box.topRight(), s);
    case Grip::BottomLeft:  return square(box.bottomLeft(), s);
    case Grip::BottomRight: return square(box.bottomRight(), s);
    default:                break;
    }

    // An edge: the whole edge between the two corner squares answers a press, as in GIMP — a far
    // easier target than the square drawn at its middle. Not offered on a picture, whose size is one
    // number, nor on an edge too short on screen to keep its square clear of the corners.
    if (o->keepsAspect())
        return {};
    const bool horizontal = grip == Grip::Top || grip == Grip::Bottom;
    if ((horizontal ? box.width() : box.height()) < k_edgeMinSpans * s)
        return {};
    switch (grip) {
    case Grip::Top:    return QRectF(box.left() + s / 2, box.top() - s / 2, box.width() - s, s);
    case Grip::Bottom: return QRectF(box.left() + s / 2, box.bottom() - s / 2, box.width() - s, s);
    case Grip::Left:   return QRectF(box.left() - s / 2, box.top() + s / 2, s, box.height() - s);
    case Grip::Right:  return QRectF(box.right() - s / 2, box.top() + s / 2, s, box.height() - s);
    default:           return {};
    }
}

QRectF SelectionChrome::handleRect(const Object* o, int index, qreal s) const
{
    if (!o->isTip(index))
        return {};   // a bridge: nothing to aim, so nothing drawn and nothing to press
    return square(o->mapToScene(o->handleAt(index)), s);
}

QList<Geometry::Handle> SelectionChrome::shapeHandles(const Object* o)
{
    return o->shapeHandles();
}

QList<QPair<ElementId, QRectF>> SelectionChrome::textAreaRects(const Object* o, bool overflowing)
{
    const Composition&              r = o->composition();
    QList<QPair<ElementId, QRectF>> out;
    if (sizeOf(r).isEmpty())
        return out;
    // Every frame with a seat, its words lettered or not: new words have no text yet and still a place to type.
    for (const Words& w : r.words)
        if (overflowing ? !w.text.body.isEmpty() && Geometry::textOverflows(r, w) : seated(r, w))
            out.append({w.id, o->mapRectToScene(Geometry::textArea(r, w))});
    return out;
}

void SelectionChrome::refresh()
{
    const qreal s = span();
    QRectF      next;
    m_overflows.clear();
    m_textAreas.clear();
    m_markedAreas.clear();
    for (const Object* o : subjects()) {
        next = next.united(o->sceneBox().adjusted(-s, -s, s, s)).united(o->chromeBox().adjusted(-s, -s, s, s));
        for (int i = 0; i < o->tipCount(); ++i)
            next = next.united(handleRect(o, i, s).adjusted(-1, -1, 1, 1));
        if (o->shapeEditing())
            next = next.united(o->mapToScene(o->editOutline()).boundingRect().adjusted(-1, -1, 1, 1));
        for (const Geometry::Handle& h : shapeHandles(o))
            next = next.united(shapeHandleRect(o->mapToScene(h.at), h.glyph, s).adjusted(-2, -2, 2, 2));
        // Measured here, not in paint(): laying out the lettering on every repaint would be paid on
        // every scroll. This runs when the object reports a change, which is when the answer can move.
        for (const auto& [id, r] : textAreaRects(o, true)) {
            m_overflows.append(r);
            next = next.united(r.adjusted(-1, -1, 1, 1));
        }
        if (o->shapeEditing() && !o->pickedMask()) {   // the mask's editing shows the mask alone
            for (const auto& [id, r] : textAreaRects(o, false)) {
                (id == o->markedWords() ? m_markedAreas : m_textAreas).append(r);
                next = next.united(r.adjusted(-2, -2, 2, 2));
            }
        }
    }
    if (next != m_bounds) {
        prepareGeometryChange();
        m_bounds = next;
    }
    update();
}

SelectionChrome::Hit SelectionChrome::hitAt(const QPointF& scenePos) const
{
    if (!m_bounds.contains(scenePos))
        return {};
    const qreal s = span();
    for (Object* o : subjects()) {
        // Handles first: a tail tip can sit near a corner, and aiming is the more specific intent there.
        // Every handle, the hidden ones too — this is the one place a tip inside its balloon is reachable.
        for (int i = 0; i < o->tipCount(); ++i)
            if (handleRect(o, i, s).contains(scenePos))
                return {o, Grip::Handle, i};
        // Then the outline's own, in the order the shape lists them (a node before a "+").
        const QList<Geometry::Handle> handles = shapeHandles(o);
        for (int i = 0; i < handles.size(); ++i)
            if (shapeHandleRect(o->mapToScene(handles.at(i).at), handles.at(i).glyph, s).contains(scenePos))
                return {o, Grip::Shape, i};
        for (const Grip g : k_corners)
            if (gripRect(o, g, s).contains(scenePos))
                return {o, g, -1};
        for (const Grip g : k_edges)
            if (gripRect(o, g, s).contains(scenePos))
                return {o, g, -1};
    }
    return {};
}

QPainterPath SelectionChrome::shape() const
{
    // Only what answers a press, so a press anywhere else reaches the objects below. One winding, so
    // where a handle overlaps a grip the two add rather than cancel.
    QPainterPath p;
    p.setFillRule(Qt::WindingFill);
    const qreal s = span();
    for (const Object* o : subjects()) {
        for (int i = 0; i < o->tipCount(); ++i)
            p.addRect(handleRect(o, i, s));
        for (const Geometry::Handle& h : shapeHandles(o))
            p.addRect(shapeHandleRect(o->mapToScene(h.at), h.glyph, s));
        for (const Grip g : k_corners)
            if (const QRectF r = gripRect(o, g, s); !r.isEmpty())
                p.addRect(r);
        for (const Grip g : k_edges)
            if (const QRectF r = gripRect(o, g, s); !r.isEmpty())
                p.addRect(r);
    }
    return p;
}

void SelectionChrome::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget*)
{
    if (!Object::chromeVisible())
        return;   // a repaint that samples the comic, not the editor (see Object::setChromeVisible())

    // In the palette's highlight colour, cosmetic so it stays 1px at any zoom (no hardcoded colours —
    // the app is themed).
    QPen pen(option->palette.color(QPalette::Highlight));
    pen.setCosmetic(true);
    const QBrush base      = option->palette.color(QPalette::Base);
    const QBrush highlight = option->palette.color(QPalette::Highlight);
    const qreal  s         = span();

    painter->save();
    QList<Object*> objects = subjects();
    std::reverse(objects.begin(), objects.end());   // bottom first, so the topmost's chrome ends on top
    for (const Object* o : std::as_const(objects)) {
        // Shape editing has a chrome of its own: the outline itself, traced, instead of the
        // dashed box — so the mode is plain at a glance.
        if (o->shapeEditing()) {
            pen.setStyle(Qt::SolidLine);
            painter->setPen(pen);
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(o->mapToScene(o->editOutline()));
        } else if (!o->hasFocusedHandles()) {
            pen.setStyle(Qt::DashLine);
            painter->setPen(pen);
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(o->chromeBox());
        }

        pen.setStyle(Qt::SolidLine);
        painter->setPen(pen);
        painter->setBrush(base);
        for (const Grip g : k_corners)
            if (const QRectF r = gripRect(o, g, s); !r.isEmpty())
                painter->drawRect(r);
        // An edge answers along its length but is drawn as one square at its middle.
        for (const Grip g : k_edges)
            if (const QRectF r = gripRect(o, g, s); !r.isEmpty())
                painter->drawRect(square(r.center(), s));

        // The selected tails' handles are drawn hollow, so among several tails the ones being edited are
        // visible on the strip as well as in the list.
        for (int i = 0; i < o->tipCount(); ++i) {
            painter->setBrush(o->isFocusedHandle(i) ? base : highlight);
            painter->drawEllipse(handleRect(o, i, s));
        }

        // The outline's handles: a node is a square, unlike a tail's dot, filled when it is among the
        // picked; the radius is an arrow into its corner; a "+" adds a node where it sits. All but the arrow
        // are the negative of what lies under them (white in Difference), so they read on a black flash,
        // on white paper and on screentone alike. Each is one stroke or one fill: a pixel painted twice
        // in Difference turns back.
        using Glyph = Geometry::Handle::Glyph;
        QPen negative(Qt::white, k_negativePx);
        negative.setCosmetic(true);
        negative.setJoinStyle(Qt::MiterJoin);
        const auto inNegative = [&](const auto& draw) {
            painter->save();
            painter->setCompositionMode(QPainter::CompositionMode_Difference);
            painter->setPen(negative);
            painter->setBrush(Qt::NoBrush);
            draw();
            painter->restore();
        };
        const QList<Geometry::Handle> handles = shapeHandles(o);
        for (int i = 0; i < handles.size(); ++i) {
            const Geometry::Handle& h  = handles.at(i);
            const QPointF                at = o->mapToScene(h.at);
            switch (h.glyph) {
            case Glyph::Node:
                inNegative([&] {
                    if (o->pickedElement() == h.element && o->pickedVertices().contains(h.node)) {
                        painter->setPen(Qt::NoPen);
                        painter->setBrush(Qt::white);
                    }
                    painter->drawRect(square(at, s));
                });
                break;
            case Glyph::Arrow: {
                // The arrow (icons/handles/radius.svg) in the highlight, edged in the colour that reads
                // on it so it shows on any fill, turned along its axis (a corner's diagonal, or into the
                // balloon for the edge's depth); pressed, the two colours swap.
                const QColor  light   = option->palette.color(QPalette::HighlightedText);
                const bool    pressed = i == o->activeShapeHandle();
                QSvgRenderer& arrow   = pressed ? radiusArrow(light, highlight.color())
                                                : radiusArrow(highlight.color(), light);
                const qreal   len   = s * k_arrowSpan;
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                painter->translate(at);
                painter->rotate(qRadiansToDegrees(std::atan2(h.axis.y(), h.axis.x())));
                arrow.render(painter, QRectF(-len / 2, -len / 2, len, len));
                painter->restore();
                break;
            }
            case Glyph::Plus: {
                // One path, so the middle where the arms cross is stroked once.
                const qreal  half = s * k_plusSpan / 2;
                QPainterPath plus;
                plus.moveTo(at - QPointF(half, 0));
                plus.lineTo(at + QPointF(half, 0));
                plus.moveTo(at - QPointF(0, half));
                plus.lineTo(at + QPointF(0, half));
                inNegative([&] { painter->drawPath(plus); });
                break;
            }
            case Glyph::FadeStart:
                // The fade's cross: a ring where it starts; the arm is drawn with its end, below.
                inNegative([&] { painter->drawEllipse(at, s * k_fadeRingSpan / 2, s * k_fadeRingSpan / 2); });
                break;
            case Glyph::FadeEnd: {
                // The arm from the centre to its end, broken round the start's ring and short of the centre
                // and of the end's dot, so no pixel is crossed twice; the end a dot inside the ring's room.
                const QPointF from  = o->mapToScene(h.origin);
                const QPointF start = o->mapToScene(h.start);   // the same arm's start
                const QPointF d     = at - from;
                const qreal   len   = std::hypot(d.x(), d.y());
                const qreal   ring  = s * k_fadeRingSpan / 2;
                const qreal   dot   = s * k_fadeDotSpan / 2;
                inNegative([&] {
                    if (len > 0.0) {
                        const QPointF u   = d / len;
                        const qreal   in  = std::hypot(start.x() - from.x(), start.y() - from.y());
                        const qreal   gap = s * k_fadeCentreGap;
                        if (in - ring > gap)
                            painter->drawLine(from + u * gap, start - u * ring);
                        if (len - dot > in + ring)
                            painter->drawLine(start + u * ring, at - u * dot);
                    }
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(Qt::white);
                    painter->drawEllipse(at, dot, dot);
                });
                break;
            }
            case Glyph::FadeCentre:
                inNegative([&] {
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(Qt::white);
                    painter->drawEllipse(at, s * k_fadeCentreSpan / 2, s * k_fadeCentreSpan / 2);
                });
                break;
            case Glyph::Anchor: {
                // A ring with a cross through it, one path, so where they meet is stroked once.
                const qreal  r = s * k_anchorSpan / 2;
                QPainterPath mark;
                mark.addEllipse(at, r, r);
                mark.moveTo(at - QPointF(r * k_anchorCross, 0));
                mark.lineTo(at + QPointF(r * k_anchorCross, 0));
                mark.moveTo(at - QPointF(0, r * k_anchorCross));
                mark.lineTo(at + QPointF(0, r * k_anchorCross));
                inNegative([&] { painter->drawPath(mark); });
                break;
            }
            case Glyph::Tangent: {
                // A line from its node, and a diamond: unlike a node's square and a tail's dot. The line
                // stops short of both, so no pixel is crossed twice.
                const qreal   half = s * k_tangentSpan / 2;
                const QPointF from = o->mapToScene(h.origin);
                const QPointF d    = at - from;
                const qreal   len  = std::hypot(d.x(), d.y());
                const qreal   gap  = s * k_tangentGap;
                inNegative([&] {
                    if (len > gap + half)
                        painter->drawLine(from + d / len * gap, at - d / len * half);
                    painter->drawPolygon(QPolygonF{at - QPointF(half, 0), at - QPointF(0, half),
                                                   at + QPointF(half, 0), at + QPointF(0, half)});
                });
                break;
            }
            }
        }
    }

    // In shape editing, the text area in the highlight, dashed like the selection's box; red over it when
    // the words do not fit, which is the same rectangle.
    pen.setStyle(Qt::DashLine);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    for (const QRectF& r : std::as_const(m_textAreas))
        painter->drawRect(r);
    // The picked words' frame, the one the Text section edits: thicker and lighter than the others.
    QPen marked = pen;
    marked.setWidth(k_markedFrameWidth);
    marked.setColor(pen.color().lighter(k_markedFrameLighter));
    painter->setPen(marked);
    for (const QRectF& r : std::as_const(m_markedAreas))
        painter->drawRect(r);

    QPen overflow(k_overflowColour);
    overflow.setCosmetic(true);
    overflow.setStyle(Qt::DashLine);
    overflow.setWidth(2);
    painter->setPen(overflow);
    painter->setBrush(Qt::NoBrush);
    for (const QRectF& r : std::as_const(m_overflows))
        painter->drawRect(r);
    painter->restore();
}

QSvgRenderer& SelectionChrome::radiusArrow(const QColor& fill, const QColor& edge)
{
    std::unique_ptr<QSvgRenderer>& renderer = m_arrows[fill.name() + edge.name()];
    if (!renderer) {
        QByteArray svg = radiusArrowSvg();
        svg.replace("FILL", fill.name().toLatin1());
        svg.replace("OUTLINE", edge.name().toLatin1());
        renderer = std::make_unique<QSvgRenderer>(svg);
    }
    return *renderer;
}

void SelectionChrome::mousePressEvent(QGraphicsSceneMouseEvent* e)
{
    const Hit hit = hitAt(e->scenePos());
    if (e->button() == Qt::RightButton) {
        if (hit.object && hit.grip == Grip::Shape)
            hit.object->pickNodeOf(hit.handle);
        e->ignore();
        return;
    }
    if (!hit.object) {
        e->ignore();   // not on a grip after all: let the press reach whatever is below
        return;
    }
    e->accept();
    m_target = hit.object;
    hit.object->beginDrag(hit.grip, hit.handle, e->scenePos());
}

void SelectionChrome::mouseMoveEvent(QGraphicsSceneMouseEvent* e)
{
    if (m_target)
        m_target->dragTo(e->scenePos(), e->modifiers());
}

void SelectionChrome::mouseReleaseEvent(QGraphicsSceneMouseEvent*)
{
    if (m_target)
        m_target->endDrag();
    m_target = nullptr;
}

void SelectionChrome::mouseDoubleClickEvent(QGraphicsSceneMouseEvent* e)
{
    // In shape editing a double-click is the mode's (CanvasInput), and never reaches here.
    const Hit hit = hitAt(e->scenePos());
    if (hit.object && hit.grip == Grip::Shape && hit.object->resetShapeHandle(hit.handle)) {
        e->accept();
        return;
    }
    QGraphicsItem::mouseDoubleClickEvent(e);   // a second press, as before
}

}  // namespace StripEdit
