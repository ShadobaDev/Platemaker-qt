#pragma once

#include <QList>

#include <algorithm>
#include <functional>

/**
 * \brief Two sides of a diff scrolled together page by page: where one side stands when the other is at a height.
 *
 * Each pair of pages (one on each side) is level at its top and at its end; within it both sides move in proportion,
 * the taller page faster. Neither side waits, so scrolling either one moves the other smoothly: a side that waited
 * would make the other jump across what it passed. Between pairs, and past them, the sides move together.
 *
 * Pure: heights in, heights out.
 */
namespace Diff {

//! A height on the left side, and the height on the right side level with it.
struct Anchor
{
    int left  = 0;
    int right = 0;

    [[nodiscard]] bool operator==(const Anchor& o) const { return left == o.left && right == o.right; }
};

//! Two pages that stand level: their tops and heights, each on its side.
struct PagePair
{
    int leftTop     = 0;
    int leftHeight  = 0;
    int rightTop    = 0;
    int rightHeight = 0;
};

/**
 * \brief The heights that stand level for @p pairs, in order: each pair's tops and its ends. A pair that would run
 *        back up either side (out of order) is left out.
 */
[[nodiscard]] inline QList<Anchor> anchorsOf(const QList<PagePair>& pairs)
{
    QList<Anchor> out;
    const auto    add = [&out](Anchor a) {
        if (!out.isEmpty() && (a.left < out.last().left || a.right < out.last().right))
            return;
        if (out.isEmpty() || !(a == out.last()))
            out.append(a);
    };
    for (const PagePair& p : pairs) {
        if (!out.isEmpty() && (p.leftTop < out.last().left || p.rightTop < out.last().right))
            continue;   // out of order: it would scroll one side backwards
        add({p.leftTop, p.rightTop});
        add({p.leftTop + p.leftHeight, p.rightTop + p.rightHeight});
    }
    return out;
}

/**
 * \brief The height on the other side level with @p y on one side (@p fromLeft: @p y is a left height). Between two
 *        anchors the sides move in proportion; before the first and after the last, together.
 */
[[nodiscard]] inline int levelWith(const QList<Anchor>& anchors, int y, bool fromLeft)
{
    const auto from = [fromLeft](const Anchor& a) { return fromLeft ? a.left : a.right; };
    const auto to   = [fromLeft](const Anchor& a) { return fromLeft ? a.right : a.left; };
    if (anchors.isEmpty())
        return y;
    if (y <= from(anchors.first()))
        return to(anchors.first()) + y - from(anchors.first());
    for (int i = 1; i < anchors.size(); ++i) {
        const Anchor& a = anchors[i - 1];
        const Anchor& b = anchors[i];
        if (y > from(b))
            continue;   // so from(b) > from(a) below: a stretch where this side waits is passed, never divided
        return to(a) + int(qint64(y - from(a)) * (to(b) - to(a)) / (from(b) - from(a)));
    }
    return to(anchors.last()) + y - from(anchors.last());
}

//! A difference *Next* and *Previous* stop at: the top of what differs, on one side.
struct Stop
{
    bool left = true;
    int  y    = 0;
    //! Gone to: the owner shows which it is, framed and selected as the author's own pick is.
    std::function<void()> reached;
    //! Its ← (or →, @p right), as Alt+← and Alt+→ press them once gone to; unset where it has neither.
    std::function<void(bool right)> take;
};

/**
 * \brief Where the left side stands for each of @p stops, in order and once each: a right side's stop at the
 *        left height level with it.
 */
[[nodiscard]] inline QList<int> stopsOnLeft(const QList<Anchor>& anchors, const QList<Stop>& stops)
{
    QList<int> out;
    for (const Stop& s : stops)
        out.append(s.left ? s.y : levelWith(anchors, s.y, false));
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

/**
 * \brief The stop to go to from the left height @p at, among @p sorted: the first below it (@p forward), or the last
 *        above it; -1 when there is none.
 */
[[nodiscard]] inline int nextStop(const QList<int>& sorted, int at, bool forward)
{
    if (forward) {
        const auto it = std::upper_bound(sorted.begin(), sorted.end(), at);
        return it == sorted.end() ? -1 : *it;
    }
    const auto it = std::lower_bound(sorted.begin(), sorted.end(), at);
    return it == sorted.begin() ? -1 : *(it - 1);
}

/**
 * \brief Whether a difference whose top is at @p y is in a view of @p height scrolled to @p top: at least @p margin
 *        inside its top, and above its bottom @p low part (a fraction of its height), where what it says would be cut
 *        off. *Next* scrolls only to one that is not.
 */
[[nodiscard]] inline bool inView(int y, int top, int height, int margin, double low)
{
    return y >= top + margin && y <= top + height - int(height * low);
}

/**
 * \brief The first of @p stops that stands at the left height @p at (one of stopsOnLeft()), or none: the one *Next* or
 *        *Previous* came to. Two level with each other are one stop, so the second is never shown.
 */
[[nodiscard]] inline const Stop* stopAt(const QList<Anchor>& anchors, const QList<Stop>& stops, int at)
{
    for (const Stop& s : stops)
        if ((s.left ? s.y : levelWith(anchors, s.y, false)) == at)
            return &s;
    return nullptr;
}

//! A height @p y of a side, on a map @p length tall that shows the taller side, @p tallest tall, whole: both sides at
//! one scale, so the shorter one ends before the map does.
[[nodiscard]] inline int toMap(int y, int tallest, int length)
{
    return tallest > 0 ? int(qint64(y) * length / tallest) : 0;
}

//! The side's height at @p y on the map: toMap()'s inverse.
[[nodiscard]] inline int fromMap(int y, int tallest, int length)
{
    return length > 0 ? int(qint64(y) * tallest / length) : 0;
}

/**
 * \brief How far a view scrolls per tick while a drag is held at @p y in it (@p height tall): within @p edge of its
 *        top or bottom, up (negative) or down, faster the nearer the edge, @p fastest at the edge and past it; 0
 *        elsewhere.
 */
[[nodiscard]] inline int edgeScroll(int y, int height, int edge, int fastest)
{
    if (edge <= 0)
        return 0;
    const int into = y < edge ? y - edge : y > height - edge ? y - (height - edge) : 0;
    return std::clamp(into, -edge, edge) * fastest / edge;
}

//! A box stacked down a page by levelled(): its height, and the top it would stand at (-1: none, it follows the one
//! before it).
struct Level
{
    int height = 0;
    int target = -1;
};

/**
 * \brief Each of @p boxes' tops, in order, the first no higher than @p start: at its target, level with what it stands
 *        for on the other side, unless that would overlap the box before it (@p gap between them), when it stands just
 *        below it. The order is kept: boxes whose targets are close (things side by side) stack one under another.
 */
[[nodiscard]] inline QList<int> levelled(const QList<Level>& boxes, int start, int gap)
{
    QList<int> tops;
    int        next = start;
    for (const Level& box : boxes) {
        const int top = std::max(next, box.target);
        tops << top;
        next = top + box.height + gap;
    }
    return tops;
}

}  // namespace Diff
