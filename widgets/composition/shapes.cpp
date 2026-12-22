#include "shapes.hpp"
#include "lengthof.hpp"
#include "bezier.hpp"
#include "edgewalk.hpp"
#include "geometry.hpp"   // partAt(): what a click on the mask lands on
#include "styles.hpp"     // fadeTone(): what a pattern's cross hides

#include <QByteArray>
#include <QObject>
#include <QRandomGenerator>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <vector>

namespace Geometry {

namespace {

// ---------------------------------------------------------------------------
// The shapes' own numbers, beside the shapes that use them
// ---------------------------------------------------------------------------

/**
 *  Points on a "shout" burst — 12 spikes reads as a shout without turning into a sunburst.
 */
constexpr int   k_burstSpikes    = 12;
/**
 *  Inner radius of the burst, as a fraction of the outer one.
 */
constexpr qreal k_burstInner     = 0.74;
/**
 *  Below this tan(θ/2) a polygon's corner folds back on itself, and no arc fits in it.
 */
constexpr qreal k_hairpinCorner  = 1e-6;
/**
 *  Fraction of the width the trapezoid's top edge loses on each side.
 */
constexpr qreal k_trapezoidSlant = 0.16;
/**
 *  A lobe never smaller than this, in balloon pixels, so a tiny balloon still has an outline.
 */
constexpr qreal k_minLobePx      = 2.0;
/**
 *  A lobe's arc longer than this, in turns, is one its neighbours cover (the angle wrapped round): it is
 *  left out.
 */
constexpr qreal k_coveredArc     = 0.95;
/**
 *  How far in from the edge a Cloud's inner ellipse is, in lobe radii: a little short of the lobes'
 *  centres, so it is covered wherever two lobes meet and fills the gap wherever they do not.
 */
constexpr qreal k_innerReach     = 0.95;
//! The inner ellipse's smallest radius, in balloon pixels.
constexpr qreal k_minInnerPx     = 1.0;
//! Halvings that find where a lobe crosses the inner ellipse: well under a thousandth of a pixel.
constexpr int   k_crossingSteps  = 40;
/**
 *  Depth of a banner's end notch, as a fraction of its width.
 */
constexpr qreal k_bannerNotch    = 0.12;
//! A Hexagon's turn, in degrees: half a side's share of the round, so a side lies flat on top.
constexpr qreal k_hexagonTurn    = 30.0;
//! How far in an Octagon's corners are cut, along each side, as a share of it: a box with its corners cut.
constexpr qreal k_octagonCut     = 0.25;
//! How much irregularity shortens a regular node, at most, as a share of its radius.
constexpr qreal k_regularShorten = 0.5;
//! How far irregularity moves a regular node along the round, at most, as a share of its share of it.
constexpr qreal k_regularShift   = 0.25;
//! An inner radius this close under the whole one is a regular polygon, not a star.
constexpr qreal k_regularEpsilon = 1e-9;
/**
 *  Width of a scroll's rolled end, as a fraction of the balloon's width.
 */
constexpr qreal k_scrollRoll     = 0.10;
/**
 *  How far a scroll's long edges bow inward, as a fraction of its height: where a quadratic's middle
 *  handle sits, so the edge itself dips half of it.
 */
constexpr qreal k_scrollBow      = 0.06;
/**
 *  A quarter of an ellipse as one cubic: each handle is this fraction of its radius long.
 */
constexpr qreal k_quarterArc     = 0.5522847498307936;
/**
 *  A caption box's corner radius, in balloon pixels. The speech balloon's is the struct's default
 *  (CornerParams::radius): 0.28 of the default 160 px height, as it was before it was a number.
 */
constexpr qreal k_captionCorner  = 4.0;

// ---------------------------------------------------------------------------
// Box, Ellipse
// ---------------------------------------------------------------------------

//! The corner radius a Box in @p r actually gets: never negative, never past half the shorter side.
qreal boxRadius(const ShapeProperties& shape, const QRectF& r)
{
    return qBound(0.0, shape.corner.radius, cornerRadiusLimit(r.size()));
}

QPainterPath boxPath(const ShapeProperties& shape, const QRectF& r)
{
    const qreal radius = boxRadius(shape, r);
    QPainterPath p;
    p.addRoundedRect(r, radius, radius);
    return p;
}

QPainterPath ellipsePath(const ShapeProperties&, const QRectF& r)
{
    QPainterPath p;
    p.addEllipse(r);
    return p;
}

// ---------------------------------------------------------------------------
// Polygon
// ---------------------------------------------------------------------------

//! A Polygon's or a Curve's nodes: its own, or the rectangle's corners when it has fewer than three.
const QList<ShapeNode>& freeNodes(const ShapeProperties& shape)
{
    static const QList<ShapeNode> k_rectangle{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    return shape.nodes.size() >= 3 ? shape.nodes : k_rectangle;
}

//! A Polygon's and a Curve's nodes: a closed path of three at least.
constexpr Bezier::Rules k_outlineRules{3, true};

qreal length(const QPointF& v)
{
    return Geometry::lengthOf(v);
}

//! A Polygon's vertices in @p r.
QList<QPointF> polygonPoints(const ShapeProperties& shape, const QRectF& r)
{
    const QList<ShapeNode>& nodes = freeNodes(shape);
    QList<QPointF>          out;
    out.reserve(nodes.size());
    for (const ShapeNode& n : nodes)
        out.append(Bezier::inBox(n.at, r));
    return out;
}

qreal signedArea2(const QPolygonF& ring);

//! The deepest a bowed edge goes, as a share of its length, whatever its irregularity: half, a semicircle's.
constexpr qreal k_maxBowDepth = 0.5;

/**
 * \brief A number in [0, 1) dealt from an edge's two nodes, as they are saved: the same for the same
 *        edge, another when either node moves.
 */
qreal bowDeal(const ShapeNode& from, const ShapeNode& to)
{
    QByteArray key;
    for (const QPointF& p : {from.at, to.at})
        key += QByteArray::number(p.x(), 'f', ShapeProperties::k_nodeDecimals) + ','
             + QByteArray::number(p.y(), 'f', ShapeProperties::k_nodeDecimals) + ';';
    return QRandomGenerator(quint32(qHash(key, 0))).generateDouble();
}

/**
 * \brief The nodes joined by edges, straight or bowed in (`bow`), each corner rounded by an arc of
 *        `corner.radius`.
 *
 * A corner's arc is tangent to both its edges, and never reaches past the middle of either, so two
 * neighbouring corners cannot overlap; a sharp corner therefore rounds less than a wide one. The arc is
 * one cubic. A bowed edge is one quadratic whose middle lies `bow` of its length in from its chord, varied
 * per edge by `bow.irregularity` (bowDeal()), never deeper than k_maxBowDepth. Self-intersecting nodes are
 * allowed, and filled by the non-zero rule.
 */
QPainterPath polygonPath(const ShapeProperties& shape, const QRectF& r)
{
    const QList<QPointF> pts    = polygonPoints(shape, r);
    const qreal          radius = qMax(0.0, shape.corner.radius);
    const int            n      = int(pts.size());
    const qreal          bow    = qBound(0, shape.bow.depth, 100) / 100.0;
    const qreal          irr    = qBound(0, shape.bow.irregularity, 100) / 100.0;

    QPainterPath p;
    p.setFillRule(Qt::WindingFill);
    // Clockwise on screen (y down), the inside is on an edge's right; the other way, on its left.
    const qreal inward = signedArea2(QPolygonF(pts)) > 0.0 ? 1.0 : -1.0;
    // Edge @p edge, from node @p edge to the next, from where the path is to @p to.
    const auto edgeTo = [&](int edge, const QPointF& to) {
        const QPointF from = p.currentPosition();
        const QPointF d    = to - from;
        const qreal   l    = Geometry::lengthOf(d);
        if (bow <= 0.0 || l <= 0.0) {
            p.lineTo(to);
            return;
        }
        const QList<ShapeNode>& nodes = freeNodes(shape);
        const qreal deal  = bowDeal(nodes[edge], nodes[(edge + 1) % n]);
        const qreal depth = qMin(bow * (1.0 + irr * (2.0 * deal - 1.0)), k_maxBowDepth) * l;
        const QPointF in  = QPointF(-d.y(), d.x()) / l * inward;
        p.quadTo((from + to) / 2.0 + in * 2.0 * depth, to);   // a quadratic's middle is half way to its control
    };
    QPointF start;
    for (int i = 0; i < n; ++i) {
        const QPointF v  = pts[i];
        const QPointF a  = pts[(i + n - 1) % n] - v;   // towards the previous vertex
        const QPointF b  = pts[(i + 1) % n] - v;       // towards the next one
        const qreal   la = Geometry::lengthOf(a);
        const qreal   lb = Geometry::lengthOf(b);

        // How far the arc's ends sit from the vertex: r / tan(θ/2) for a corner of angle θ, no further
        // than half the shorter edge. Nothing to round at a zero-length edge or a hairpin.
        qreal tanHalf = 0.0;
        qreal reach   = 0.0;
        if (radius > 0.0 && la > 0.0 && lb > 0.0) {
            const qreal cosine = qBound(-1.0, (a.x() * b.x() + a.y() * b.y()) / (la * lb), 1.0);
            tanHalf            = std::tan(std::acos(cosine) / 2.0);
            if (tanHalf > k_hairpinCorner)
                reach = qMin(radius / tanHalf, qMin(la, lb) / 2.0);
        }
        if (reach <= 0.0) {
            if (i == 0) { p.moveTo(v); start = v; } else edgeTo(i - 1, v);
            continue;
        }

        const QPointF ua   = a / la;
        const QPointF ub   = b / lb;
        const QPointF from = v + ua * reach;
        const QPointF to   = v + ub * reach;
        // A circular arc of sweep φ as one cubic: handles 4/3·tan(φ/4)·r long, along the edges.
        const qreal arcRadius = reach * tanHalf;
        const qreal sweep     = M_PI - 2.0 * std::atan(tanHalf);
        const qreal handle    = 4.0 / 3.0 * std::tan(sweep / 4.0) * arcRadius;
        if (i == 0) { p.moveTo(from); start = from; } else edgeTo(i - 1, from);
        p.cubicTo(from - ua * handle, to - ub * handle, to);
    }
    if (bow > 0.0)
        edgeTo(n - 1, start);   // the last edge, back to the first node: closing would draw it straight
    p.closeSubpath();
    return p;
}

// ---------------------------------------------------------------------------
// Curve
// ---------------------------------------------------------------------------

//! The nodes joined by Bézier segments (Bezier::path()), filled by the non-zero rule, as a Polygon is.
QPainterPath curvePath(const ShapeProperties& shape, const QRectF& r)
{
    return Bezier::path(freeNodes(shape), k_outlineRules, r);
}

// ---------------------------------------------------------------------------
// Edit-mode handles
// ---------------------------------------------------------------------------

/**
 * \brief One corner, as far as its rounding is concerned: where the middle of its arc sits for a radius,
 *        and back. The same rule polygonPath() rounds by, and the Box's, whose corners are right angles.
 */
struct Corner
{
    QPointF vertex;
    QPointF bisector;          //!< Towards the arc, between the two edges.
    qreal   perRadius = 0.0;   //!< From the vertex to the arc's middle, per unit of radius: 1/sin(θ/2) − 1.
    qreal   maxRadius = 0.0;   //!< The radius whose arc reaches the middle of the shorter edge.

    [[nodiscard]] bool valid() const { return perRadius > k_hairpinCorner; }
};

Corner cornerAt(const QPointF& prev, const QPointF& vertex, const QPointF& next)
{
    Corner        c{vertex};
    const QPointF a  = prev - vertex;
    const QPointF b  = next - vertex;
    const qreal   la = Geometry::lengthOf(a);
    const qreal   lb = Geometry::lengthOf(b);
    if (la <= 0.0 || lb <= 0.0)
        return c;
    const QPointF sum = a / la + b / lb;
    const qreal   ls  = Geometry::lengthOf(sum);
    const qreal   half = std::acos(qBound(-1.0, (a.x() * b.x() + a.y() * b.y()) / (la * lb), 1.0)) / 2.0;
    if (ls <= k_hairpinCorner || std::sin(half) <= k_hairpinCorner)
        return c;   // a straight run or a hairpin: no arc to put a dot on
    c.bisector  = sum / ls;
    c.perRadius = 1.0 / std::sin(half) - 1.0;
    c.maxRadius = qMin(la, lb) / 2.0 * std::tan(half);
    return c;
}

//! The radius handle of @p corner rounded by @p radius: in the middle of the arc drawn, @p clearance further in.
QPointF radiusDot(const Corner& corner, qreal radius, qreal clearance)
{
    return corner.vertex + corner.bisector * (qBound(0.0, radius, corner.maxRadius) * corner.perRadius + clearance);
}

//! The radius whose dot sits nearest @p to, in whole pixels, from 0 to @p limit.
qreal radiusAt(const Corner& corner, const QPointF& to, qreal clearance, qreal limit)
{
    const QPointF d     = to - corner.vertex;
    const qreal   along = d.x() * corner.bisector.x() + d.y() * corner.bisector.y() - clearance;
    return qBound(0.0, qreal(qRound(along / corner.perRadius)), limit);
}

//! The Box's first corner, the top-left one.
/**
 * \brief A shape's handle: its part, and the glyph and the node that part has (a node and its tangents pick
 *        their node; the radius and the depth are arrows along @p axis).
 */
Handle shapeHandle(ShapePart part, int index, const QPointF& at, const QPointF& axis = {}, const QPointF& origin = {})
{
    Handle h;
    h.part   = int(part);
    h.index  = index;
    h.at     = at;
    h.axis   = axis;
    h.origin = origin;
    switch (part) {
    case ShapePart::Vertex:
        h.glyph = Handle::Glyph::Node;
        h.node  = index;
        break;
    case ShapePart::InHandle:
    case ShapePart::OutHandle:
        h.glyph = Handle::Glyph::Tangent;
        h.node  = index;
        break;
    case ShapePart::AddVertex:
        h.glyph = Handle::Glyph::Plus;
        break;
    case ShapePart::Radius:
    case ShapePart::Depth:
        h.glyph = Handle::Glyph::Arrow;
        break;
    }
    return h;
}

Corner boxCorner(const QRectF& body)
{
    return cornerAt(body.bottomLeft(), body.topLeft(), body.topRight());
}

QList<Handle> boxHandles(const ShapeProperties& shape, const QRectF& body, qreal clearance, int)
{
    const Corner c = boxCorner(body);
    return {shapeHandle(ShapePart::Radius, 0, radiusDot(c, shape.corner.radius, clearance), -c.bisector)};
}

ShapeProperties dragBoxHandle(const ShapeProperties& shape, const QRectF& body, const Handle& handle,
                              const QPointF& to, qreal clearance)
{
    ShapeProperties s = shape;
    if (partOf<ShapePart>(handle) == ShapePart::Radius)
        s.corner.radius = radiusAt(boxCorner(body), to, clearance, cornerRadiusLimit(body.size()));
    return s;
}

//! The Polygon's first corner, at node 0, whose dot sets the radius every corner shares.
Corner polygonCorner(const QList<QPointF>& pts)
{
    return cornerAt(pts.last(), pts.first(), pts[1]);
}

/**
 * Every node, then the radius dot, then a "+" in the middle of each edge: the order a press is answered
 * in, so a node wins over a "+" on a short edge.
 */
QList<Handle> polygonHandles(const ShapeProperties& shape, const QRectF& body, qreal clearance, int)
{
    const QList<QPointF> pts = polygonPoints(shape, body);
    const int            n   = int(pts.size());
    QList<Handle>   out;
    for (int i = 0; i < n; ++i)
        out.append(shapeHandle(ShapePart::Vertex, i, pts[i]));
    if (const Corner c = polygonCorner(pts); c.valid())
        out.append(shapeHandle(ShapePart::Radius, 0, radiusDot(c, shape.corner.radius, clearance), -c.bisector));
    for (int i = 0; i < n; ++i)
        out.append(shapeHandle(ShapePart::AddVertex, i, (pts[i] + pts[(i + 1) % n]) / 2.0));
    return out;
}

ShapeProperties dragPolygonHandle(const ShapeProperties& shape, const QRectF& body, const Handle& handle,
                                  const QPointF& to, qreal clearance)
{
    ShapeProperties s = shape;
    switch (partOf<ShapePart>(handle)) {
    case ShapePart::Vertex:
        s.nodes = freeNodes(shape);   // a Polygon drawing the box's rectangle gets nodes of its own
        if (handle.index >= 0 && handle.index < s.nodes.size() && !body.isEmpty())
            s.nodes[handle.index].at = QPointF((to.x() - body.left()) / body.width(),
                                               (to.y() - body.top()) / body.height());
        break;
    case ShapePart::Radius:
        if (const Corner c = polygonCorner(polygonPoints(shape, body)); c.valid())
            s.corner.radius = radiusAt(c, to, clearance, cornerRadiusLimit(body.size()));
        break;
    case ShapePart::AddVertex:
        break;   // a press adds the node (withVertexAdded()); the drag is that node's
    case ShapePart::InHandle:
    case ShapePart::OutHandle:
        break;   // a Curve's
    case ShapePart::Depth:
        break;   // the edge's (dragShapeHandle())
    }
    return s;
}

//! The shape's part an engine grip is.
ShapePart shapePartOf(Bezier::Part part)
{
    switch (part) {
    case Bezier::Part::Node:      return ShapePart::Vertex;
    case Bezier::Part::AddNode:   return ShapePart::AddVertex;
    case Bezier::Part::InHandle:  return ShapePart::InHandle;
    case Bezier::Part::OutHandle: break;
    }
    return ShapePart::OutHandle;
}

//! The engine's part @p part is; none for a part of the shape's own (the radius, the depth).
std::optional<Bezier::Part> bezierPartOf(ShapePart part)
{
    switch (part) {
    case ShapePart::Vertex:    return Bezier::Part::Node;
    case ShapePart::AddVertex: return Bezier::Part::AddNode;
    case ShapePart::InHandle:  return Bezier::Part::InHandle;
    case ShapePart::OutHandle: return Bezier::Part::OutHandle;
    case ShapePart::Radius:
    case ShapePart::Depth:     break;
    }
    return std::nullopt;
}

//! The engine's grips (Bezier::grips()), as the shape's handles.
QList<Handle> curveHandles(const ShapeProperties& shape, const QRectF& body, qreal, int picked)
{
    QList<Handle> out;
    for (const Bezier::Grip& g : Bezier::grips(freeNodes(shape), k_outlineRules, body, picked))
        out.append(shapeHandle(shapePartOf(g.part), g.index, g.at, {}, g.origin));
    return out;
}

ShapeProperties dragCurveHandle(const ShapeProperties& shape, const QRectF& body, const Handle& handle,
                                const QPointF& to, qreal)
{
    ShapeProperties s = shape;
    s.nodes           = freeNodes(shape);   // a Curve drawing the box's rectangle gets nodes of its own
    if (handle.index < 0 || handle.index >= s.nodes.size() || body.isEmpty())
        return shape;
    // No radius; a press on a "+" adds the node (withVertexAdded()); the edge's is not here.
    if (const std::optional<Bezier::Part> part = bezierPartOf(partOf<ShapePart>(handle)))
        s.nodes = Bezier::dragged(s.nodes, k_outlineRules, body, *part, handle.index, to);
    return s;
}

// ---------------------------------------------------------------------------
// Cloud
// ---------------------------------------------------------------------------

/**
 * \brief Appends the arc of the ellipse round @p c with radii @p rx, @p ry, from parameter @p start on by
 *        @p sweep (radians, clockwise on screen), as cubics of at most a quarter turn; @p p is at its start.
 *
 * Not QPainterPath::arcTo(): that finds the arc's first point on its own Bézier approximation, a few
 * thousandths of a pixel off the curve, and joins it with a line — a sliver, and a node of its own once
 * the outline is converted to a Curve. A circle is the ellipse with equal radii.
 */
void addArc(QPainterPath& p, const QPointF& c, qreal rx, qreal ry, qreal start, qreal sweep)
{
    const int   pieces = qMax(1, qCeil(sweep / (M_PI / 2.0)));
    const qreal step   = sweep / pieces;
    const qreal handle = 4.0 / 3.0 * std::tan(step / 4.0);
    const auto  at     = [&](qreal t) { return c + QPointF(rx * qCos(t), ry * qSin(t)); };
    const auto  ahead  = [&](qreal t) { return QPointF(-rx * qSin(t), ry * qCos(t)) * handle; };
    for (int j = 0; j < pieces; ++j) {
        const qreal a0 = start + j * step;
        const qreal a1 = a0 + step;
        p.cubicTo(at(a0) + ahead(a0), at(a1) - ahead(a1), at(a1));
    }
}

//! A Cloud's lobe radius in @p r.
qreal lobeRadius(const ShapeProperties& shape, const QRectF& r)
{
    const int size = qBound(k_minLobeSize, shape.cloud.lobeSize, k_maxLobeSize);
    return qMax(k_minLobePx, qMin(r.width(), r.height()) / 2.0 * size / 100.0);
}

//! Lobe @p i of a Cloud's @p n's centre: on the ellipse a lobe's radius in from @p r's edge, the first on the right.
QPointF lobeCentre(int i, int n, qreal lobe, const QRectF& r)
{
    const qreal ang = (2.0 * M_PI * i) / n;
    return {r.center().x() + qCos(ang) * qMax(0.0, r.width() / 2.0 - lobe),
            r.center().y() + qSin(ang) * qMax(0.0, r.height() / 2.0 - lobe)};
}

/**
 * \brief The parameter between @p from and @p to where the inner ellipse @p at crosses the circle round
 *        @p c of radius @p radius, inside it at @p from and outside at @p to (or the other way round).
 */
qreal crossing(const std::function<QPointF(qreal)>& at, const QPointF& c, qreal radius, qreal from, qreal to)
{
    const auto inside = [&](qreal t) { return length(at(t) - c) < radius; };
    const bool startIn = inside(from);
    for (int k = 0; k < k_crossingSteps; ++k) {
        const qreal mid = (from + to) / 2.0;
        (inside(mid) == startIn ? from : to) = mid;
    }
    return (from + to) / 2.0;
}

/**
 * \brief A cloud: a ring of circles around an inner ellipse, the outline of their union.
 *
 * Built from arcs rather than by uniting circles, so the path is a few cubics a lobe (and *Convert to
 * Curve* gets a node per arc piece, not a polygon of hundreds), and nothing is computed by clipping.
 * Each lobe's outer arc runs from where it meets the lobe before to where it meets the one after: their
 * outer crossing, or, where two lobes do not meet outside the inner ellipse (the long sides of a wide
 * cloud), the ellipse itself carries the outline from one to the next. The inner ellipse is what keeps
 * the middle solid when the lobes are small.
 */
QPainterPath cloudPath(const ShapeProperties& shape, const QRectF& r)
{
    const int     n    = qBound(k_minLobes, shape.cloud.lobes, k_maxLobes);
    const qreal   lobe = lobeRadius(shape, r);
    const QPointF c    = r.center();
    const qreal   ex   = qMax(k_minInnerPx, r.width() / 2.0 - lobe * k_innerReach);
    const qreal   ey   = qMax(k_minInnerPx, r.height() / 2.0 - lobe * k_innerReach);
    const auto    onInner = [&](qreal t) { return c + QPointF(ex * qCos(t), ey * qSin(t)); };
    const auto    outsideInner = [&](const QPointF& q) {
        const qreal x = (q.x() - c.x()) / ex, y = (q.y() - c.y()) / ey;
        return x * x + y * y > 1.0;
    };
    QList<QPointF> centre;
    for (int i = 0; i < n; ++i)
        centre.append(lobeCentre(i, n, lobe, r));

    // Where each lobe is left for the next (exit) and the next one taken up (entry). Where they meet
    // outside the ellipse, the two are one point; else each is where its lobe crosses the ellipse, and
    // the ellipse runs between them (bridge, its parameters).
    QList<QPointF>                 exit(n), entry(n);
    QList<std::pair<qreal, qreal>> bridge(n, {0.0, 0.0});
    for (int i = 0; i < n; ++i) {
        const int     j = (i + 1) % n;
        const QPointF v = centre[j] - centre[i];
        const qreal   d = length(v);
        // Outwards from the chord: the ring runs clockwise on screen, so its outside is on the left of
        // the way it goes. Two lobes on one spot (they meet in the middle) take the direction between.
        const qreal   mid = (2.0 * M_PI * (i + 0.5)) / n;
        const QPointF out = d > k_hairpinCorner ? QPointF(v.y(), -v.x()) / d : QPointF(qCos(mid), qSin(mid));
        if (d <= 2.0 * lobe) {
            const QPointF meet = (centre[i] + centre[j]) / 2.0 + out * std::sqrt(lobe * lobe - d * d / 4.0);
            if (outsideInner(meet)) {
                exit[i] = entry[j] = meet;
                continue;
            }
        }
        const qreal a = (2.0 * M_PI * i) / n;
        const qreal b = a + 2.0 * M_PI / n;
        bridge[i]     = {crossing(onInner, centre[i], lobe, a, b), crossing(onInner, centre[j], lobe, a, b)};
        exit[i]       = onInner(bridge[i].first);
        entry[j]      = onInner(bridge[i].second);
    }

    QPainterPath p;
    p.setFillRule(Qt::WindingFill);
    p.moveTo(entry[0]);
    for (int i = 0; i < n; ++i) {
        const QPointF from = entry[i] - centre[i];
        const QPointF to   = exit[i] - centre[i];
        // Clockwise on screen, from the entry round the outside to the exit.
        const qreal start = std::atan2(from.y(), from.x());
        qreal       sweep = std::atan2(to.y(), to.x()) - start;
        while (sweep < 0.0)
            sweep += 2.0 * M_PI;
        if (sweep <= k_coveredArc * 2.0 * M_PI)
            addArc(p, centre[i], lobe, lobe, start, sweep);
        else
            p.lineTo(exit[i]);   // covered by its neighbours: straight on to where the next one starts
        if (const auto [t0, t1] = bridge[i]; t1 > t0)
            addArc(p, c, ex, ey, t0, t1 - t0);
    }
    p.closeSubpath();
    return p;
}

/**
 * The lobe size: an arrow at the first lobe's centre, along the way the lobe grows (outwards). The
 * centre is a lobe's radius in from the edge, so dragging it in grows the lobes.
 */
QList<Handle> cloudHandles(const ShapeProperties& shape, const QRectF& body, qreal, int)
{
    const qreal lobe = lobeRadius(shape, body);
    return {shapeHandle(ShapePart::Radius, 0, lobeCentre(0, qBound(k_minLobes, shape.cloud.lobes, k_maxLobes), lobe, body),
             QPointF(1, 0))};
}

ShapeProperties dragCloudHandle(const ShapeProperties& shape, const QRectF& body, const Handle& handle,
                                const QPointF& to, qreal)
{
    ShapeProperties s     = shape;
    const qreal     shortHalf = qMin(body.width(), body.height()) / 2.0;
    if (partOf<ShapePart>(handle) != ShapePart::Radius || shortHalf <= 0.0)
        return s;
    const qreal lobe = body.right() - to.x();   // the first lobe's centre is a radius in from the right
    s.cloud.lobeSize = qBound(k_minLobeSize, qRound(lobe / shortHalf * 100.0), k_maxLobeSize);
    return s;
}

// ---------------------------------------------------------------------------
// The table
// ---------------------------------------------------------------------------
// Edges: the outline pushed in along it, in a pattern
// ---------------------------------------------------------------------------

//! The closest two teeth may be, in balloon pixels: below it the edge is a blur, and the count unbounded.
constexpr qreal   k_minEdgePitch = 2.0;
//! The fewest teeth round an edge: fewer reads as a polygon, not as a modulated edge.
constexpr int     k_minTeeth     = 3;
//! Mixed into the style seed for the edge's irregularity, so it draws from a stream of its own.
constexpr quint32 k_edgeStream   = 0xC2B2AE35u;
//! A corner whose fade would be shorter than this, in balloon pixels, does not fade: it is flat enough.
constexpr qreal   k_fadeFrom     = 0.5;
//! How much of the room to a sharp corner's middle a push may take: half, so the two sides never meet.
constexpr qreal   k_fadeShare    = 0.5;

//! Twice @p ring's signed area: positive when it runs clockwise on screen (y down).
qreal signedArea2(const QPolygonF& ring)
{
    qreal sum = 0.0;
    for (qsizetype i = 0; i < ring.size(); ++i) {
        const QPointF& p = ring[i];
        const QPointF& q = ring[(i + 1) % ring.size()];
        sum += p.x() * q.y() - q.x() * p.y();
    }
    return sum;
}

//! The unit normal at @p p pointing into a ring that runs clockwise (@p clockwise) or the other way.
QPointF inwards(const EdgeWalk::Point& p, bool clockwise)
{
    const QPointF n(-p.tangent.y(), p.tangent.x());   // into a clockwise ring
    return clockwise ? n : -n;
}

//! How many teeth go round an edge of @p length, and how far apart: whole, so there is no seam.
std::pair<int, qreal> teethOf(qreal length, const ShapeProperties& shape)
{
    const int teeth = qMax(k_minTeeth, qRound(length / qMax(shape.teeth.pitch, k_minEdgePitch)));
    return {teeth, length / teeth};
}

/**
 * \brief @p walk's edge pushed in by @p depthAt(s) at each of @p stations (distances along it) and at each
 *        of its own corners, in order; never deeper than @p depth.
 *
 * The corners are what keep the shape: a point between two stations would otherwise be cut off by the
 * straight line between them (a star loses its spikes). A corner is pushed along the line between its
 * two edges, so it stays a corner; anywhere else, straight in.
 *
 * Near a sharp outward corner the push fades to nothing at the corner itself: the two edges pushed in
 * would otherwise cross where the shape is narrower than twice the depth, and a spike's tip would turn
 * into a loop. At a distance x from a corner of half-angle a the edges are x · tan(a) from its middle,
 * and either may go half of that deep there (`k_fadeShare`), so the two never meet. A smooth curve's corners are nearly flat, so they barely
 * fade at all.
 */
template <class DepthAt>
QPolygonF pushedIn(const EdgeWalk& walk, bool clockwise, const std::vector<qreal>& stations, qreal depth,
                   DepthAt depthAt)
{
    const std::vector<qreal>& corners = walk.corners();
    const qreal               length  = walk.length();
    const auto                before  = [&](qreal s) {
        // walk.at() at a corner answers for the edge after it; the one before is a hair back.
        return walk.at(s > k_hairpinCorner ? s - k_hairpinCorner : s - k_hairpinCorner + length);
    };

    // The outward corners sharp enough to fade near: where, and tan of half their angle.
    std::vector<std::pair<qreal, qreal>> sharp;
    for (size_t i = 0; i + 1 < corners.size(); ++i) {
        const QPointF a     = before(corners[i]).tangent;
        const QPointF b     = walk.at(corners[i]).tangent;
        const qreal   cross = a.x() * b.y() - a.y() * b.x();
        if ((cross > 0.0) != clockwise)
            continue;   // turning away from the inside: an inward corner, wide enough inside
        const qreal turn     = std::atan2(std::abs(cross), a.x() * b.x() + a.y() * b.y());
        const qreal tanHalf  = std::tan((M_PI - turn) / 2.0);
        if (depth / (k_fadeShare * qMax(tanHalf, k_hairpinCorner)) > k_fadeFrom)
            sharp.push_back({corners[i], tanHalf});
    }
    const auto fade = [&](qreal s) {
        qreal f = 1.0;
        for (const auto& [at, tanHalf] : sharp) {
            const qreal d = std::abs(s - at);
            const qreal x = qMin(d, length - d);   // round the edge, either way
            f             = qMin(f, k_fadeShare * x * tanHalf / depth);
        }
        return qBound(0.0, f, 1.0);
    };

    std::vector<std::pair<qreal, bool>> at;   // a distance along the edge, and whether it is a corner
    at.reserve(stations.size() + corners.size());
    for (qreal s : stations)
        at.push_back({s, false});
    for (size_t i = 0; i + 1 < corners.size(); ++i)   // the last is the first again
        at.push_back({corners[i], true});
    // Stable: a station and a corner at one distance keep the order they were given in, on every system.
    std::stable_sort(at.begin(), at.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

    QPolygonF poly;
    poly.reserve(qsizetype(at.size()));
    for (const auto& [s, corner] : at) {
        const EdgeWalk::Point p = walk.at(s);
        QPointF               n = inwards(p, clockwise);
        if (corner) {
            const QPointF both = n + inwards(before(s), clockwise);
            if (const qreal l = Geometry::lengthOf(both); l > k_hairpinCorner)
                n = both / l;
        }
        poly << p.at + n * qMin(depthAt(s), depth) * fade(s);
    }
    return poly;
}

//! How far apart a curved edge's points are sampled along the outline, in balloon pixels.
constexpr qreal k_edgeSample = 2.0;
//! How much of a tooth, either side of its valley, a spike's notch takes: the rest of the edge stays flat.
constexpr qreal k_spikeShare = 0.25;

/**
 * \brief Teeth along every ring of @p outline: from each point on the outline in to a valley `teeth.depth`
 *        deep between it and the next, the way down shaped by @p profile.
 *
 * @p profile takes how far from a point towards its valley (0 at the point, 1 at the valley) and answers how
 * deep, as a share of the valley's depth: the same rise both ways, so a tooth is symmetric about its valley.
 * A straight profile needs only its points and valleys; a curved one (@p curved) is sampled every
 * k_edgeSample as well.
 *
 * The points stay on the outline and the valleys go in, so the balloon keeps its bounds. Irregularity
 * makes each valley shallower by up to its share and moves it along by up to a quarter of a tooth,
 * seeded, so it stays put while the balloon is edited. The outline's own corners ride on the teeth
 * (pushedIn()), so a polygon keeps its points.
 */
template <class Profile>
QPainterPath teethEdge(const QPainterPath& outline, const ShapeProperties& shape, quint32 seed, Profile profile,
                       bool curved)
{
    const qreal depth = qMax(shape.teeth.depth, 0.0);
    const qreal irr   = qBound(0, shape.teeth.irregularity, 100) / 100.0;
    if (depth <= 0.0)
        return outline;
    QRandomGenerator rng(seed ^ k_edgeStream);
    QPainterPath     out;
    out.setFillRule(Qt::WindingFill);
    for (const QPolygonF& ring : outline.toSubpathPolygons()) {
        const EdgeWalk walk(ring);
        if (walk.length() <= 0.0)
            continue;
        // Not a structured binding: a C++17 lambda cannot capture one.
        const std::pair<int, qreal> spacing = teethOf(walk.length(), shape);
        const int                   teeth   = spacing.first;
        const qreal                 step    = spacing.second;
        std::vector<qreal>          deep(static_cast<size_t>(teeth)), valley(static_cast<size_t>(teeth)), stations;
        stations.reserve(size_t(teeth) * 2);
        for (int k = 0; k < teeth; ++k) {
            // Both drawn before either is used, so a change to one does not re-deal the other.
            deep[size_t(k)]   = depth * (1.0 - irr * rng.generateDouble());
            valley[size_t(k)] = k * step + step / 2.0 + irr * (rng.generateDouble() - 0.5) * step / 2.0;
            stations.push_back(k * step);
            stations.push_back(valley[size_t(k)]);
        }
        if (curved)
            for (qreal s = k_edgeSample; s < walk.length(); s += k_edgeSample)
                stations.push_back(s);
        // Straight from a point (0 deep) down to its tooth's valley and up to the next point.
        const auto depthAt = [&](qreal s) {
            const int   k    = qBound(0, int(s / step), teeth - 1);
            const qreal from = k * step;
            const qreal v    = valley[size_t(k)];
            const qreal to   = from + step;
            const qreal f    = s <= v ? (s - from) / (v - from) : (to - s) / (to - v);
            return deep[size_t(k)] * profile(qBound(0.0, f, 1.0));
        };
        out.addPolygon(pushedIn(walk, signedArea2(ring) > 0.0, stations, depth, depthAt));
        out.closeSubpath();
    }
    return out;
}

//! A zigzag: straight teeth, a valley halfway between two points.
QPainterPath zigzagEdge(const QPainterPath& outline, const ShapeProperties& shape, quint32 seed)
{
    return teethEdge(outline, shape, seed, [](qreal f) { return f; }, false);
}

//! A wave: smooth valleys, eased in and out of each point and valley, the zigzag's soft cousin.
QPainterPath waveEdge(const QPainterPath& outline, const ShapeProperties& shape, quint32 seed)
{
    return teethEdge(outline, shape, seed, [](qreal f) { return (1.0 - std::cos(M_PI * f)) / 2.0; }, true);
}

/**
 * \brief A scallop: a row of arcs bowing in, sharp where two meet: a cloud turned inside out. Each arc a
 *        parabola, steepest at its points and flat at its valley.
 */
QPainterPath scallopEdge(const QPainterPath& outline, const ShapeProperties& shape, quint32 seed)
{
    return teethEdge(outline, shape, seed, [](qreal f) { return f * (2.0 - f); }, true);
}

//! A spike: short narrow notches in, flat between them, as a torn or nicked edge.
QPainterPath spikeEdge(const QPainterPath& outline, const ShapeProperties& shape, quint32 seed)
{
    return teethEdge(outline, shape, seed,
                     [](qreal f) { return qMax(0.0, (f - (1.0 - k_spikeShare)) / k_spikeShare); }, true);
}

//! Mixed into a torn front's seed for its jag, so the jag and the wobble are dealt apart.
constexpr quint32 k_tornJagStream  = 0x27D4EB2Fu;
//! How much of a torn front's depth is its wobble; the rest is the finer jag on it.
constexpr qreal   k_tornWobbleShare = 0.7;
// SplitMix64's constants (Steele, Lea, Flood, 2014): its step, and its two mixing multipliers.
constexpr quint64 k_splitMixStep  = 0x9E3779B97F4A7C15ull;
constexpr quint64 k_splitMixMul1  = 0xBF58476D1CE4E5B9ull;
constexpr quint64 k_splitMixMul2  = 0x94D049BB133111EBull;
constexpr int     k_doubleMantissa = 53;   //!< The bits of a double's mantissa: what a dealt number keeps.

/**
 * \brief A number in [0, 1) dealt from @p seed and @p index, the same for the same two. Hashed rather than drawn
 *        from a generator: a torn front asks for one per point, on every drag step.
 */
qreal dealt(quint32 seed, qint64 index)
{
    quint64 z = ((quint64(seed) << 32) ^ quint64(index)) + k_splitMixStep;
    z = (z ^ (z >> 30)) * k_splitMixMul1;
    z = (z ^ (z >> 27)) * k_splitMixMul2;
    z ^= z >> 31;
    return qreal(z >> (64 - k_doubleMantissa)) / qreal(quint64(1) << k_doubleMantissa);
}

/**
 * \brief A torn edge: every ring of @p outline pushed in by tornDepth() at points a quarter of a tooth apart
 *        (teethOf(), so a whole number of wobbles goes round), as deep as `teeth.depth` at most, straight from point
 *        to point. Each ring is dealt apart. Irregular by itself, so `teeth.irregularity` is not read.
 */
QPainterPath tornEdge(const QPainterPath& outline, const ShapeProperties& shape, quint32 seed)
{
    const qreal depth = qMax(shape.teeth.depth, 0.0);
    if (depth <= 0.0)
        return outline;
    QPainterPath out;
    out.setFillRule(Qt::WindingFill);
    quint32 ringSeed = seed ^ k_edgeStream;
    for (const QPolygonF& ring : outline.toSubpathPolygons()) {
        const EdgeWalk walk(ring);
        ++ringSeed;
        if (walk.length() <= 0.0)
            continue;
        const qint64 points = qint64(teethOf(walk.length(), shape).first) * k_tornPointsPerPitch;
        const qreal  step   = walk.length() / qreal(points);
        std::vector<qreal> stations;
        stations.reserve(size_t(points));
        for (qint64 k = 0; k < points; ++k)
            stations.push_back(qreal(k) * step);
        const quint32 rs      = ringSeed;
        const auto    depthAt = [&](qreal s) {   // between two points, a straight line (corners fall there)
            const qreal  at = s / step;
            const qint64 k  = qFloor(at);
            const qreal  f  = at - qreal(k);
            return depth * ((1.0 - f) * tornDepth(k, points, rs) + f * tornDepth(k + 1, points, rs));
        };
        out.addPolygon(pushedIn(walk, signedArea2(ring) > 0.0, stations, depth, depthAt));
        out.closeSubpath();
    }
    return out;
}

//! In the enum's order; edgeInfo() checks every entry names its kind.
const std::array<EdgeInfo, int(ShapeProperties::k_lastEdge) + 1> k_edges{{
    {ShapeProperties::Edge::None,   "none",   QT_TRANSLATE_NOOP("QObject", "None"),   nullptr},
    {ShapeProperties::Edge::Zigzag, "zigzag", QT_TRANSLATE_NOOP("QObject", "Zigzag"), zigzagEdge},
    {ShapeProperties::Edge::Wave,    "wave",    QT_TRANSLATE_NOOP("QObject", "Wave"),    waveEdge},
    {ShapeProperties::Edge::Scallop, "scallop", QT_TRANSLATE_NOOP("QObject", "Scallop"), scallopEdge},
    {ShapeProperties::Edge::Spike,   "spike",   QT_TRANSLATE_NOOP("QObject", "Spike"),   spikeEdge},
    {ShapeProperties::Edge::Torn,    "torn",    QT_TRANSLATE_NOOP("QObject", "Torn"),    tornEdge},
}};

/**
 * \brief Where the edge's depth handle sits: on the bare outline at its first valley, and the way in
 *        there. Invalid with no edge, or no outline.
 */
struct DepthAnchor
{
    QPointF base;
    QPointF inward;
    bool    valid = false;
};

DepthAnchor depthAnchor(const ShapeProperties& shape, const QRectF& body)
{
    const auto outline = shapeInfo(shape.kind).outline;
    if (shape.edge == ShapeProperties::Edge::None || !outline || body.isEmpty())
        return {};
    const QList<QPolygonF> rings = outline(shape, body).toSubpathPolygons();
    if (rings.isEmpty())
        return {};
    const EdgeWalk walk(rings.first());
    if (walk.length() <= 0.0)
        return {};
    const qreal           step = teethOf(walk.length(), shape).second;
    const EdgeWalk::Point v    = walk.at(step / 2.0);
    return {v.at, inwards(v, signedArea2(rings.first()) > 0.0), true};
}

// The sections' rows: what the Shape panel calls each number, and what its spin offers. No headings: the
// tiles and the Edge combo say whose they are.
#define PM_TR(s) QT_TRANSLATE_NOOP("QObject", s)
const Fields::RowSpec k_cornerRows[] = {
    {"cornerRadius", PM_TR("Corner radius:"), 0, 500, " px",
     PM_TR("How round the corners are. Never more than half the shorter side, which makes the ends round.")},
};
// The bounds are the ones the outline keeps to.
const Fields::RowSpec k_cloudRows[] = {
    {"lobes",    PM_TR("Lobes:"),     k_minLobes,    k_maxLobes,    "",
     PM_TR("How many circles make the cloud's edge.")},
    {"lobeSize", PM_TR("Lobe size:"), k_minLobeSize, k_maxLobeSize, " %",
     PM_TR("How big each circle is, against half the balloon's shorter side. At 100 % they meet in the middle.")},
};
const Fields::RowSpec k_bowRows[] = {
    {"bow",             PM_TR("Bow:"),              0, 50,  " %",
     PM_TR("How far each edge bows in between two points, as a share of its length. The points stay sharp; 0 is straight.")},
    {"bowIrregularity", PM_TR("Bow irregularity:"), 0, 100, " %",
     PM_TR("How much each edge's bow varies, deeper or flatter. Moving a point deals its two edges again.")},
};
const Fields::RowSpec k_edgeRows[] = {
    // First, under the Edge combo: whether it reaches the tails is part of which edge it is.
    {"edgeTails",        PM_TR("Include tails"), 0, 1,   "",
     PM_TR("The tails wear the edge too, each its own, so moving a tail leaves the balloon's edge as it was. Off, "
           "the tails stay smooth.")},
    // Whole pixels: the spacing is fitted to a whole number of teeth round the edge (teethOf()), so a tenth
    // of a pixel seldom changes the count, and nothing shows.
    {"edgePitch",        PM_TR("Spacing:"),      2, 200, " px",
     PM_TR("One tooth about every this many pixels along the edge, fitted so a whole number of them goes round."), 0, 0.0, 60},
    {"edgeDepth",        PM_TR("Depth:"),        0, 200, " px", PM_TR("How far in from the outline a tooth reaches. The lettering's room gives it up."), 1, 0.0, 60},
    {"edgeIrregularity", PM_TR("Irregularity:"), 0, 100, " %",  PM_TR("How much each tooth's depth and place vary. Re-roll deals them again.")},
};
#undef PM_TR

// ---------------------------------------------------------------------------

using Kind = ShapeProperties::Kind;

//! In the enum's order, so a kind is its own index; shapeInfo() checks every entry names its kind.
// The flash stretches were chosen by eye, shape by shape, on rendered sheets; the Box's is
// a round number between its two templates' old values, to be checked by eye.
const std::array<ShapeInfo, int(ShapeProperties::k_lastKind) + 1> k_shapes{{
    {Kind::None,      "none",      QT_TRANSLATE_NOOP("QObject", "Text only — no balloon"), false, {},         nullptr,       0},
    {Kind::Box,       "box",       QT_TRANSLATE_NOOP("QObject", "Box"),                    true,  {"corner"}, boxPath,       50,
     boxHandles, dragBoxHandle},
    {Kind::Ellipse,   "ellipse",   QT_TRANSLATE_NOOP("QObject", "Round balloon"),          true,  {},         ellipsePath,   0},
    {Kind::Polygon,   "polygon",   QT_TRANSLATE_NOOP("QObject", "Polygon"),                false, {"corner", "bow"}, polygonPath,   0,
     polygonHandles, dragPolygonHandle},
    {Kind::Cloud,     "cloud",     QT_TRANSLATE_NOOP("QObject", "Cloud"),                  true,  {"cloud"},  cloudPath,     0,
     cloudHandles, dragCloudHandle},
    {Kind::Curve,     "curve",     QT_TRANSLATE_NOOP("QObject", "Curve"),                  false, {},         curvePath,     0,
     curveHandles, dragCurveHandle},
}};

//! A kind with every parameter at its default — the template of a kind that has no parameters.
ShapeProperties plain(Kind kind)
{
    ShapeProperties s;
    s.kind = kind;
    return s;
}

//! A Box with corner radius @p radius.
ShapeProperties box(qreal radius)
{
    ShapeProperties s = plain(Kind::Box);
    s.corner.radius   = radius;
    return s;
}

//! @p p rounded to the decimals a node is saved with.
QPointF saved(const QPointF& p)
{
    const qreal scale = std::pow(10.0, ShapeProperties::k_nodeDecimals);
    return {qRound(p.x() * scale) / scale, qRound(p.y() * scale) / scale};
}

//! A sharp-cornered Polygon through @p nodes, already rounded as they are saved (regularNodes()).
ShapeProperties polygonOf(const QList<ShapeNode>& nodes)
{
    ShapeProperties s = plain(Kind::Polygon);
    s.corner.radius   = 0.0;
    s.nodes           = nodes;
    return s;
}

/**
 * \brief A sharp-cornered Polygon through @p nodes, rounded to the decimals a node is saved with, so a
 *        placed template reads back from its file as itself.
 */
ShapeProperties polygon(const QList<QPointF>& nodes)
{
    ShapeProperties s = plain(Kind::Polygon);
    s.corner.radius   = 0.0;
    for (const QPointF& n : nodes)
        s.nodes.append(ShapeNode(saved(n), {}, {}));
    return s;
}

//! A Curve through @p nodes, rounded to the decimals a node is saved with, as polygon()'s are.
ShapeProperties curve(const QList<ShapeNode>& nodes)
{
    ShapeProperties s = plain(Kind::Curve);
    for (const ShapeNode& n : nodes)
        s.nodes.append(ShapeNode(saved(n.at), saved(n.in), saved(n.out), n.type));
    return s;
}

/**
 * \brief An unrolled scroll: bowed long edges, and a rolled end on each side that is half an ellipse.
 *
 * Each long edge is a quadratic, as a cubic: its handles two thirds of the way to the quadratic's one.
 * Each rolled end is two quarters of an ellipse, through the end's outermost point.
 */
QList<ShapeNode> scrollNodes()
{
    using Type       = ShapeNode::Type;
    const qreal roll = k_scrollRoll;
    const qreal arc  = k_quarterArc;
    const qreal run  = 2.0 / 3.0 * (0.5 - roll);   // a long edge's handles, along it...
    const qreal sag  = 2.0 / 3.0 * k_scrollBow;     // ...and in towards the middle
    return {
        {{roll, 0},     {-arc * roll, 0}, {run, sag}},
        {{1 - roll, 0}, {-run, sag},      {arc * roll, 0}},
        {{1, 0.5},      {0, -arc / 2},    {0, arc / 2},     Type::Symmetric},
        {{1 - roll, 1}, {arc * roll, 0},  {-run, -sag}},
        {{roll, 1},     {run, -sag},      {-arc * roll, 0}},
        {{0, 0.5},      {0, arc / 2},     {0, -arc / 2},    Type::Symmetric},
    };
}

//! A star of @p spikes points, its inner vertices at @p inner of the outer radius, the first one on top.
QList<QPointF> starNodes(int spikes, qreal inner)
{
    QList<QPointF> out;
    for (int i = 0; i < spikes * 2; ++i) {
        const qreal ang = (M_PI * i) / spikes - M_PI / 2.0;
        const qreal k   = (i % 2 == 0) ? 0.5 : 0.5 * inner;
        out.append(QPointF(0.5 + qCos(ang) * k, 0.5 + qSin(ang) * k));
    }
    return out;
}

} // namespace

qreal tornDepth(qint64 index, qint64 period, quint32 seed)
{
    const auto floorDiv = [](qint64 a, qint64 b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    const auto wrap     = [](qint64 i, qint64 n) { return n > 0 ? ((i % n) + n) % n : i; };
    const qint64 cells  = period / k_tornPointsPerPitch;
    const qint64 cell   = floorDiv(index, k_tornPointsPerPitch);
    const qreal  f      = qreal(index - cell * k_tornPointsPerPitch) / k_tornPointsPerPitch;
    const qreal  ease   = f * f * (3.0 - 2.0 * f);   // smoothstep: the wobble bends rather than kinks
    const qreal  wobble = (1.0 - ease) * dealt(seed, wrap(cell, cells)) + ease * dealt(seed, wrap(cell + 1, cells));
    const qreal  jag    = dealt(seed ^ k_tornJagStream, wrap(index, period));
    return k_tornWobbleShare * wobble + (1.0 - k_tornWobbleShare) * jag;
}

QList<ShapeNode> regularNodes(int points, qreal inner, qreal turn, qreal irregularity, quint32 seed)
{
    points               = qBound(k_minRegularPoints, points, k_maxRegularPoints);
    inner                = qBound(0.0, inner, 1.0);
    const qreal irr      = qBound(0.0, irregularity, 1.0);
    const bool  star     = inner < 1.0 - k_regularEpsilon;
    const int   count    = star ? 2 * points : points;
    const qreal share    = 2.0 * M_PI / count;
    QRandomGenerator rng(seed);
    QPolygonF pts;
    for (int i = 0; i < count; ++i) {
        // Both drawn before either is used, so a change to one number does not re-deal the other.
        const qreal shorten = rng.generateDouble();
        const qreal shift   = rng.generateDouble() - 0.5;
        const qreal angle   = qDegreesToRadians(qreal(turn)) - M_PI / 2.0 + share * (i + 2.0 * k_regularShift * irr * shift);
        const qreal radius  = (star && i % 2 == 1 ? inner : 1.0) * (1.0 - k_regularShorten * irr * shorten);
        pts << QPointF(std::cos(angle), std::sin(angle)) * radius;
    }
    const QRectF bounds = pts.boundingRect();
    QList<ShapeNode> out;
    for (const QPointF& p : std::as_const(pts))
        out.append(ShapeNode(saved({(p.x() - bounds.left()) / bounds.width(), (p.y() - bounds.top()) / bounds.height()}),
                             {}, {}));
    return out;
}

const ShapeInfo& shapeInfo(ShapeProperties::Kind kind)
{
    const int i = int(kind);
    // A kind past the table is a file from a newer build, or a corrupt value: draw a Box, the fallback
    // the readers already use, rather than reading past the end.
    if (i < 0 || i >= int(k_shapes.size()))
        return k_shapes[int(Kind::Box)];
    Q_ASSERT(k_shapes[i].kind == kind);   // the table is out of the enum's order
    return k_shapes[i];
}

const QList<ShapeTemplate>& shapeTemplates()
{
    // The picker's order: the speaking shapes first, the most used of them leading.
    static const QList<ShapeTemplate> templates{
        {"speech",    QT_TRANSLATE_NOOP("QObject", "Speech balloon"),  plain(Kind::Box),       true},
        {"ellipse",   QT_TRANSLATE_NOOP("QObject", "Round balloon"),   plain(Kind::Ellipse),   true},
        {"thought",   QT_TRANSLATE_NOOP("QObject", "Thought balloon"), plain(Kind::Cloud),     true},
        {"shout",     QT_TRANSLATE_NOOP("QObject", "Shout"),
         polygon(starNodes(k_burstSpikes, k_burstInner)), true},
        {"caption",   QT_TRANSLATE_NOOP("QObject", "Caption box"),     box(k_captionCorner),   false},
        // A caption plate seen in perspective: full width at the bottom, narrowed at the top.
        {"trapezoid", QT_TRANSLATE_NOOP("QObject", "Caption plate"),
         polygon({{k_trapezoidSlant, 0}, {1 - k_trapezoidSlant, 0}, {1, 1}, {0, 1}}), false},
        {"diamond",   QT_TRANSLATE_NOOP("QObject", "Diamond"),
         polygon({{0.5, 0}, {1, 0.5}, {0.5, 1}, {0, 0.5}}), false},
        // Regular, flat on top and at the bottom, stretched to the balloon's box.
        {"hexagon",   QT_TRANSLATE_NOOP("QObject", "Hexagon"),
         polygonOf(regularNodes(6, 1.0, k_hexagonTurn, 0.0, 0)),  true},
        // A box with its corners cut off at an angle.
        {"octagon",   QT_TRANSLATE_NOOP("QObject", "Octagon"),
         polygon({{k_octagonCut, 0}, {1 - k_octagonCut, 0}, {1, k_octagonCut}, {1, 1 - k_octagonCut},
                  {1 - k_octagonCut, 1}, {k_octagonCut, 1}, {0, 1 - k_octagonCut}, {0, k_octagonCut}}), true},
        // A ribbon with a V notched into each end.
        {"banner",    QT_TRANSLATE_NOOP("QObject", "Banner"),
         polygon({{0, 0}, {1, 0}, {1 - k_bannerNotch, 0.5}, {1, 1}, {0, 1}, {k_bannerNotch, 0.5}}), false},
        {"scroll",    QT_TRANSLATE_NOOP("QObject", "Scroll"),          curve(scrollNodes()),   false},
    };
    return templates;
}

const ShapeTemplate& shapeTemplate(const char* id)
{
    for (const ShapeTemplate& t : shapeTemplates())
        if (qstrcmp(t.id, id) == 0)
            return t;
    Q_ASSERT_X(false, "shapeTemplate", "no template has this id");
    return shapeTemplates().first();
}

const ShapeTemplate* templateOf(const ShapeProperties& shape)
{
    // The edge is laid over any outline and kept by a picked tile, so it does not tell templates apart.
    for (const ShapeTemplate& t : shapeTemplates())
        if (withEdgeOf(t.shape, shape) == shape)
            return &t;
    return nullptr;
}

const EdgeInfo& edgeInfo(ShapeProperties::Edge kind)
{
    const int i = int(kind);
    if (i < 0 || i >= int(k_edges.size()))
        return k_edges[int(ShapeProperties::Edge::None)];
    Q_ASSERT(k_edges[i].kind == kind);   // the table is out of the enum's order
    return k_edges[i];
}

qreal edgeInset(const ShapeProperties& shape)
{
    return edgeInfo(shape.edge).modulate ? qMax(shape.teeth.depth, 0.0) : 0.0;
}

ShapeProperties withEdgeOf(ShapeProperties shape, const ShapeProperties& from)
{
    shape.edge  = from.edge;
    shape.teeth = from.teeth;
    return shape;
}

bool hasShapeHandles(const ShapeProperties& shape)
{
    return shapeInfo(shape.kind).handles != nullptr || edgeInfo(shape.edge).modulate != nullptr;
}

bool hasShapeHandles(const Mask& mask)
{
    const auto handled = [](const Body& r) { return hasShapeHandles(r.shape); };
    return mask.shape != Mask::Fade::None || std::any_of(mask.regions.cbegin(), mask.regions.cend(), handled)
        || std::any_of(mask.holes.cbegin(), mask.holes.cend(), handled);
}

QList<Handle> shapeHandles(const ShapeProperties& shape, const QRectF& body, qreal clearance, int picked)
{
    const ShapeInfo&   info = shapeInfo(shape.kind);
    QList<Handle> out  = info.handles ? info.handles(shape, body, clearance, picked) : QList<Handle>();
    if (const DepthAnchor d = depthAnchor(shape, body); d.valid)
        out.append(shapeHandle(ShapePart::Depth, 0, d.base + d.inward * qMax(shape.teeth.depth, 0.0), d.inward));
    return out;
}

ShapeProperties dragShapeHandle(const ShapeProperties& shape, const QRectF& body, const Handle& handle,
                                const QPointF& to, qreal clearance)
{
    if (partOf<ShapePart>(handle) != ShapePart::Depth) {
        const ShapeInfo& info = shapeInfo(shape.kind);
        return info.dragHandle ? info.dragHandle(shape, body, handle, to, clearance) : shape;
    }
    ShapeProperties   s = shape;
    const DepthAnchor d = depthAnchor(shape, body);
    if (d.valid) {
        const QPointF along = to - d.base;
        const qreal   depth = along.x() * d.inward.x() + along.y() * d.inward.y();
        s.teeth.depth       = qBound(0.0, qreal(qRound(depth)), cornerRadiusLimit(body.size()));
    }
    return s;
}

bool shapeSpeaks(const ShapeProperties& shape)
{
    const ShapeTemplate* t = templateOf(shape);
    return t ? t->speaks : shapeInfo(shape.kind).speaks;
}

qreal cornerRadiusLimit(const QSizeF& size)
{
    return qMin(size.width(), size.height()) / 2.0;
}

ShapeProperties withVertexAdded(const ShapeProperties& shape, int edge)
{
    ShapeProperties s = shape;
    s.nodes           = freeNodes(shape);
    const int n       = int(s.nodes.size());
    if (edge < 0 || edge >= n)
        return shape;
    if (shape.kind != ShapeProperties::Kind::Curve) {   // a Polygon's edge is straight, whatever its nodes hold
        s.nodes.insert(edge + 1, ShapeNode((s.nodes[edge].at + s.nodes[(edge + 1) % n].at) / 2.0, {}, {}));
        return s;
    }
    s.nodes = Bezier::withNodeAdded(s.nodes, k_outlineRules, edge);
    return s;
}

ShapeProperties withNodesMoved(const ShapeProperties& shape, const QRectF& body, const QList<int>& indices,
                               const QPointF& by)
{
    if (body.isEmpty())
        return shape;
    ShapeProperties s = shape;
    // A Polygon drawing the box's rectangle gets nodes of its own.
    s.nodes = Bezier::withNodesMoved(freeNodes(shape), k_outlineRules, body, indices, by);
    return s;
}

ShapeProperties withVertexRemoved(const ShapeProperties& shape, int index)
{
    const QList<ShapeNode> fewer = Bezier::withNodeRemoved(freeNodes(shape), k_outlineRules, index);
    if (fewer.size() == freeNodes(shape).size())
        return shape;   // refused: three is the fewest
    ShapeProperties s = shape;
    s.nodes           = fewer;
    return s;
}

QRectF outlineExtent(const ShapeProperties& shape, const QRectF& body)
{
    if (body.isEmpty())
        return {};
    if (shape.kind == ShapeProperties::Kind::Curve) {
        const QRectF drawn = curvePath(shape, body).boundingRect();
        return {Bezier::relativeTo(drawn.topLeft(), body), Bezier::relativeTo(drawn.bottomRight(), body)};
    }
    if (shape.kind != ShapeProperties::Kind::Polygon)
        return {};
    const QList<ShapeNode>& nodes = freeNodes(shape);
    QPointF low = nodes.first().at, high = low;
    for (const ShapeNode& n : nodes) {
        low  = {qMin(low.x(), n.at.x()), qMin(low.y(), n.at.y())};
        high = {qMax(high.x(), n.at.x()), qMax(high.y(), n.at.y())};
    }
    return {low, high};
}

ShapeProperties withHandlesGrown(const ShapeProperties& shape, int index)
{
    ShapeProperties s = shape;
    s.nodes           = Bezier::withHandlesGrown(freeNodes(shape), k_outlineRules, index);
    return s.nodes == freeNodes(shape) ? shape : s;
}

ShapeProperties withNodeType(const ShapeProperties& shape, const QRectF& body, int index, ShapeNode::Type type)
{
    if (index < 0 || index >= freeNodes(shape).size() || body.isEmpty())
        return shape;
    ShapeProperties s = shape;
    s.nodes           = Bezier::withNodeType(freeNodes(shape), k_outlineRules, body, index, type);
    return s;
}

ShapeProperties curveOf(const QPainterPath& outline, const QRectF& body)
{
    ShapeProperties s;
    s.kind = ShapeProperties::Kind::Curve;
    if (body.isEmpty())
        return s;
    QList<ShapeNode>& nodes = s.nodes;
    const auto        point = [&](int i) { return Bezier::relativeTo(outline.elementAt(i), body); };
    for (int i = 0; i < outline.elementCount(); ++i) {
        const QPainterPath::Element e = outline.elementAt(i);
        const QPointF               p = point(i);
        if (e.isMoveTo()) {
            if (!nodes.isEmpty())
                break;   // the first subpath only: the outlines converted have one
            nodes.append(ShapeNode(p, {}, {}));
        } else if (e.isLineTo()) {
            if (!Fields::same(p, nodes.last().at))
                nodes.append(ShapeNode(p, {}, {}));
        } else if (e.isCurveTo() && i + 2 < outline.elementCount()) {
            nodes.last().out = p - nodes.last().at;   // p is the first control point
            const QPointF end = point(i + 2);
            nodes.append(ShapeNode(end, point(i + 1) - end, {}));
            i += 2;
        }
    }
    // A closed path comes back to where it began: that last node is the first one.
    if (nodes.size() > 1 && Fields::same(nodes.last().at, nodes.first().at)) {
        nodes.first().in = nodes.last().in;
        nodes.removeLast();
    }
    for (ShapeNode& node : nodes)
        node.type = Bezier::typeOf(node, body);
    return s;
}

QRectF fillBox(const Balloon& b)
{
    QRectF box;
    for (const Body& x : b.bodies)
        box = box.isNull() ? balloonRect(b, x) : box.united(balloonRect(b, x));
    return box;
}

QRectF balloonRect(const Balloon& b, const Body& body)
{
    const qreal sw = b.style.line.strokeWidth / 2.0;
    QRectF      r(body.place.pos, QSizeF(body.size));
    r.adjust(sw, sw, -sw, -sw);
    return r.normalized();
}

QPointF anchorAt(const QRectF& rect, const QPointF& anchor)
{
    return rect.topLeft() + QPointF(anchor.x() * rect.width(), anchor.y() * rect.height());
}

QPainterPath maskOutline(const Mask& mask, quint32 seed)
{
    return maskOutline(mask.regions, mask.holes, seed);
}

namespace {

/**
 *  How many masks with holes maskOutline() remembers, per thread: those on screen while one is moved, painted, cut
 *  and hit — a moved group's, and a censor's reading what is under it.
 */
constexpr qsizetype k_outlineMemo = 8;

//! A mask outline with its holes cut, and what it was cut from.
struct OutlineMemo
{
    QList<Body>  regions;
    QList<Body>  holes;
    quint32      seed = 0;
    QPainterPath outline;
};

} // namespace

QPainterPath maskOutline(const QList<Body>& regions, const QList<Body>& holes, quint32 seed)
{
    // Cutting the holes is a path boolean: tens of milliseconds on a wand's mask of thousands of nodes, asked for by
    // every paint, cut and hit while it moves, when nothing it is made of changes. So it is remembered, keyed by what
    // it is made of, compared by value: a mask edited is a new key. Per thread, as a QPainterPath is not shared.
    thread_local QList<OutlineMemo> memo;
    if (!holes.isEmpty())
        for (const OutlineMemo& m : std::as_const(memo))
            if (m.seed == seed && m.holes == holes && m.regions == regions)
                return m.outline;

    // They lie apart, each a subpath of its own; the first's fill rule kept, so one region's outline is its own.
    const auto all = [seed](const QList<Body>& bodies) {
        QPainterPath out;
        for (const Body& r : bodies) {
            const QPainterPath one = outlineOf(r, QRectF(r.place.pos, QSizeF(r.size)), seed);
            if (out.isEmpty())
                out = one;
            else
                out.addPath(one);
        }
        return out;
    };
    const QPainterPath kept = all(regions);
    if (holes.isEmpty())
        return kept;
    QPainterPath nested = kept;   // a region, a hole in it, an island in that: in and out by odd-even
    nested.addPath(all(holes));
    nested.setFillRule(Qt::OddEvenFill);
    memo.prepend({regions, holes, seed, nested.intersected(kept)});
    if (memo.size() > k_outlineMemo)
        memo.removeLast();
    return memo.first().outline;
}

QRectF maskBox(const Mask& mask)
{
    QRectF box;
    for (const Body& r : mask.regions)
        box = box.united(QRectF(r.place.pos, QSizeF(r.size)));
    return box;
}

std::optional<QLineF> maskFade(const Mask& mask)
{
    if (!mask.fade || mask.shape != Mask::Fade::Linear)
        return std::nullopt;
    const QRectF box = maskBox(mask);
    return QLineF(anchorAt(box, mask.fade->p1()), anchorAt(box, mask.fade->p2()));
}

namespace {

//! How hidden a place must be for a click there to pick the mask (maskHidesAt()): half, where the eye says so.
constexpr qreal k_maskPickCover = 0.5;

} // namespace

bool maskHidesAt(const Composition& c, const QPointF& at)
{
    if (!c.mask)
        return false;
    // What the region covers there: none outside it, inside it as its fade says.
    const qreal cover = maskOutline(*c.mask, c.seed).contains(at) ? maskCover(*c.mask, c.seed, at) : 0.0;
    // It hides what it covers, or, kept inside, what it does not.
    const qreal hidden = c.mask->keepInside ? 1.0 - cover : cover;
    if (hidden < k_maskPickCover)
        return false;
    const bool onPicture = c.picture && QRectF(c.picture->place.pos, QSizeF(c.picture->size)).contains(at);
    return onPicture || partAt(c, at, 0.0) != Part::None;
}

QPainterPath outlineOf(const Body& body, const QRectF& rect, quint32 seed)
{
    if (body.shape.kind == ShapeProperties::Kind::None || rect.isEmpty())
        return {};
    const auto outline = shapeInfo(body.shape.kind).outline;
    if (!outline)
        return {};
    // The edge on the bare outline, before any tail is united into it.
    const auto modulate = edgeInfo(body.shape.edge).modulate;
    return modulate ? modulate(outline(body.shape, rect), body.shape, seed) : outline(body.shape, rect);
}

}  // namespace Geometry

const Fields::Section& CornerParams::section()
{
    static const Fields::Section s = Fields::sectionOf("corner", nullptr, Geometry::k_cornerRows);
    return s;
}

const Fields::Section& CloudParams::section()
{
    static const Fields::Section s = Fields::sectionOf("cloud", nullptr, Geometry::k_cloudRows);
    return s;
}

const Fields::Section& BowParams::section()
{
    static const Fields::Section s = Fields::sectionOf("bow", nullptr, Geometry::k_bowRows);
    return s;
}

const Fields::Section& EdgeParams::section()
{
    static const Fields::Section s = Fields::sectionOf("teeth", nullptr, Geometry::k_edgeRows);
    return s;
}
