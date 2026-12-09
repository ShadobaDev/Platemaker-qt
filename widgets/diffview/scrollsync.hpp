#pragma once

#include <QList>

#include <algorithm>

/**
 * \brief Two sides of a diff scrolled together page by page: where one side stands when the other is at a height.
 *
 * Each pair of pages (one on each side) is level at its top, and both scroll together while both have height left;
 * then the shorter side waits at its page's end while the taller one goes on, as side-by-side diff tools keep
 * matching blocks level. Between pairs, and past them, the sides move together.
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
 * \brief The heights that stand level for @p pairs, in order: each pair's tops, the point where the shorter page
 *        ends, and both ends. A pair that would run back up either side (out of order) is left out.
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
        const int together = std::min(p.leftHeight, p.rightHeight);
        add({p.leftTop, p.rightTop});
        add({p.leftTop + together, p.rightTop + together});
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

}  // namespace Diff
