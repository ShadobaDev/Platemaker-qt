#include "objects/maskarea.hpp"

#include <QImage>
#include <QLineF>
#include <QList>
#include <QPainterPathStroker>
#include <QRectF>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace StripEdit {

namespace {

constexpr qreal k_snapStepDeg = 45.0;   //!< A polygon's edge with Shift: horizontal, vertical or diagonal.
constexpr int   k_fewestCorners = 3;    //!< Fewer points close round nothing.

//! The box from @p a to @p b, as @p box says.
QRectF boxOf(const QPointF& a, const QPointF& b, BoxDraw box)
{
    QPointF reach = b - a;
    if (box.square) {
        const qreal side = qMax(std::abs(reach.x()), std::abs(reach.y()));
        reach = {std::copysign(side, reach.x()), std::copysign(side, reach.y())};
    }
    return box.fromCentre ? QRectF(a - reach, a + reach).normalized() : QRectF(a, a + reach).normalized();
}

} // namespace

QPainterPath maskArea(MaskStroke stroke, const QPolygonF& points, qreal size, BoxDraw box)
{
    QPainterPath out;
    if (points.isEmpty())
        return out;
    switch (stroke) {
    case MaskStroke::Brush: {
        if (points.size() == 1) {
            out.addEllipse(points.first(), size / 2.0, size / 2.0);
            return out;
        }
        QPainterPath track;
        track.addPolygon(points);
        QPainterPathStroker stroker;
        stroker.setWidth(size);
        stroker.setCapStyle(Qt::RoundCap);
        stroker.setJoinStyle(Qt::RoundJoin);
        return stroker.createStroke(track);
    }
    case MaskStroke::Rectangle:
    case MaskStroke::Ellipse: {
        const QRectF r = boxOf(points.first(), points.last(), box);
        if (r.isEmpty())
            return out;
        if (stroke == MaskStroke::Rectangle)
            out.addRect(r);
        else
            out.addEllipse(r);
        return out;
    }
    case MaskStroke::Freehand:
    case MaskStroke::Polygon:
        if (points.size() < k_fewestCorners)
            return out;
        out.addPolygon(points);
        out.closeSubpath();
        out.setFillRule(Qt::WindingFill);   // a track crossing itself still covers what it went round
        return out;
    case MaskStroke::Wand:
        return out;   // read from the page, not drawn
    }
    return out;
}

namespace {

//! Each of @p a's channels within @p tolerance of @p b's.
bool near(QRgb a, QRgb b, int tolerance)
{
    return std::abs(qRed(a) - qRed(b)) <= tolerance && std::abs(qGreen(a) - qGreen(b)) <= tolerance
        && std::abs(qBlue(a) - qBlue(b)) <= tolerance;
}

//! The pixels a wand's click takes, one byte each (1 taken), and the box round them.
struct Taken
{
    std::vector<uint8_t> in;
    QRect                box;
    int                  width = 0;
    [[nodiscard]] bool at(int x, int y) const { return box.contains(x, y) && in[size_t(y) * width + x]; }
};

//! The pixels reached from @p seed through its neighbours (4-connected) whose colour is near its: a scanline fill.
Taken flooded(const QImage& image, QPoint seed, int tolerance)
{
    Taken t;
    t.width = image.width();
    t.in.assign(size_t(image.width()) * image.height(), 0);
    const QRgb     colour = image.pixel(seed);
    QList<QPoint>  todo{seed};
    int            left = seed.x(), right = seed.x(), top = seed.y(), bottom = seed.y();
    const auto     row  = [&image](int y) { return reinterpret_cast<const QRgb*>(image.constScanLine(y)); };
    while (!todo.isEmpty()) {
        const QPoint   p    = todo.takeLast();
        const QRgb*    line = row(p.y());
        uint8_t* const in   = &t.in[size_t(p.y()) * t.width];
        if (in[p.x()] || !near(line[p.x()], colour, tolerance))
            continue;
        int l = p.x(), r = p.x();
        while (l > 0 && !in[l - 1] && near(line[l - 1], colour, tolerance))
            --l;
        while (r + 1 < t.width && !in[r + 1] && near(line[r + 1], colour, tolerance))
            ++r;
        std::fill(in + l, in + r + 1, uint8_t(1));
        left = qMin(left, l), right = qMax(right, r), top = qMin(top, p.y()), bottom = qMax(bottom, p.y());
        for (const int y : {p.y() - 1, p.y() + 1}) {
            if (y < 0 || y >= image.height())
                continue;
            const QRgb*    next  = row(y);
            const uint8_t* there = &t.in[size_t(y) * t.width];
            bool           open  = false;   // one seed per run of pixels to take, not one per pixel
            for (int x = l; x <= r; ++x) {
                const bool takes = !there[x] && near(next[x], colour, tolerance);
                if (takes && !open)
                    todo.append({x, y});
                open = takes;
            }
        }
    }
    t.box = QRect(QPoint(left, top), QPoint(right, bottom));
    return t;
}

//! The holes in @p t (pixels not taken, apart from its outside) of at most @p area pixels, taken.
void specksFilled(Taken& t, qsizetype area)
{
    std::vector<uint8_t> seen(t.in.size(), 0);
    QList<int>           hole, todo;
    for (int y = t.box.top(); y <= t.box.bottom(); ++y) {
        for (int x = t.box.left(); x <= t.box.right(); ++x) {
            const int first = y * t.width + x;
            if (t.in[first] || seen[first])
                continue;
            hole.clear();
            todo = {first};
            seen[first] = 1;
            bool outside = false;   // it reaches the box's edge: the outside, or open to it
            while (!todo.isEmpty()) {
                const int i = todo.takeLast();
                hole.append(i);
                const int hx = i % t.width, hy = i / t.width;
                outside = outside || hx == t.box.left() || hx == t.box.right() || hy == t.box.top()
                       || hy == t.box.bottom();
                const QPoint around[] = {{hx - 1, hy}, {hx + 1, hy}, {hx, hy - 1}, {hx, hy + 1}};
                for (const QPoint n : around) {
                    const int j = n.y() * t.width + n.x();
                    if (t.box.contains(n) && !t.in[j] && !seen[j]) {
                        seen[j] = 1;
                        todo.append(j);
                    }
                }
            }
            if (!outside && hole.size() <= area)
                for (const int i : std::as_const(hole))
                    t.in[i] = 1;
        }
    }
}

/**
 * \brief @p t's outline along the pixels' edges, each closed contour a polygon with only its corners: the regions'
 *        outlines and their holes'. Edges are followed with the taken pixel on one side, so they join round it.
 */
QPainterPath traced(const Taken& t)
{
    const QRect around = t.box.adjusted(0, 0, 1, 1);   // the pixels' corners
    const int   across = around.width() + 1;
    const auto  corner = [&](int x, int y) { return (y - around.top()) * across + (x - around.left()); };
    const auto  point  = [&](int c) { return QPointF(around.left() + c % across, around.top() + c / across); };
    // Where each edge leaving a corner goes; two leave where two pixels touch only at a corner.
    std::vector<int> first(size_t(across) * (around.height() + 1), -1), second(first.size(), -1);
    const auto edge = [&](int x0, int y0, int x1, int y1) {
        const int from = corner(x0, y0);
        (first[from] < 0 ? first[from] : second[from]) = corner(x1, y1);
    };
    for (int y = t.box.top(); y <= t.box.bottom(); ++y) {
        for (int x = t.box.left(); x <= t.box.right(); ++x) {
            if (!t.at(x, y))
                continue;
            if (!t.at(x, y - 1))
                edge(x, y, x + 1, y);
            if (!t.at(x + 1, y))
                edge(x + 1, y, x + 1, y + 1);
            if (!t.at(x, y + 1))
                edge(x + 1, y + 1, x, y + 1);
            if (!t.at(x - 1, y))
                edge(x, y + 1, x, y);
        }
    }
    QPainterPath out;
    for (int start = 0; start < int(first.size()); ++start) {
        while (first[start] >= 0 || second[start] >= 0) {
            QPolygonF contour;
            QPointF   heading;
            int       at = start;
            do {
                int&      next = first[at] >= 0 ? first[at] : second[at];
                const int to   = next;
                next           = -1;
                if (const QPointF step = point(to) - point(at); contour.isEmpty() || step != heading) {
                    contour.append(point(at));   // a turn: a straight run keeps its ends only
                    heading = step;
                }
                at = to;
            } while (at != start);
            out.addPolygon(contour);
            out.closeSubpath();
        }
    }
    return out;
}

} // namespace

QPainterPath wandArea(const QImage& image, QPoint seed, int tolerance, qreal grow)
{
    if (!image.rect().contains(seed))
        return {};
    const QImage pixels = image.convertToFormat(QImage::Format_RGB32);
    Taken        taken  = flooded(pixels, seed, tolerance);
    specksFilled(taken, k_wandSpeckArea);
    QPainterPath area = traced(taken);
    if (grow > 0.0) {
        QPainterPathStroker stroker;
        stroker.setWidth(2.0 * grow);
        stroker.setJoinStyle(Qt::RoundJoin);
        area = area.united(stroker.createStroke(area));
    }
    return area;
}

QPointF snappedTo45(const QPointF& from, const QPointF& to)
{
    QLineF edge(from, to);
    edge.setAngle(std::round(edge.angle() / k_snapStepDeg) * k_snapStepDeg);
    return edge.p2();
}

}  // namespace StripEdit
