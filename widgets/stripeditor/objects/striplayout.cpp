#include "objects/striplayout.hpp"

#include <algorithm>

namespace StripEdit {

namespace {
//! Returned for an out-of-range page, so every accessor can stay total (see page()).
const Page& nullPage()
{
    static const Page k_none;
    return k_none;
}
} // namespace

void StripLayout::build(const std::vector<Platemaker::Core::PagePreviewGeometry>& geometry,
                        const std::vector<Platemaker::Models::InputFile>&         inputs)
{
    clear();

    int y = 0;
    for (int i = 0; i < static_cast<int>(geometry.size()); ++i) {
        const auto& g = geometry[static_cast<std::size_t>(i)];
        // A page the render would skip contributes nothing to the strip. Dropping it here is what keeps
        // every page below it at the offset the render will give it.
        if (!g.readable || g.width <= 0 || g.height <= 0)
            continue;

        Page p;
        p.inputIndex = i;
        p.sourcePath = QString::fromStdString(g.sourceFilePath);
        if (i >= 0 && i < static_cast<int>(inputs.size()))
            p.inputUid = QString::fromStdString(inputs[static_cast<std::size_t>(i)].uid);
        p.top  = y;
        p.size = QSize(g.width, g.height);
        m_pages.append(p);

        y      += g.height;
        m_width = qMax(m_width, g.width);
    }
    m_height = y;
}

void StripLayout::clear()
{
    m_pages.clear();
    m_width  = 0;
    m_height = 0;
}

const Page& StripLayout::page(int i) const
{
    return (i >= 0 && i < m_pages.size()) ? m_pages.at(i) : nullPage();
}

QRectF StripLayout::pageRect(int i) const
{
    const Page& p = page(i);
    return QRectF(0, p.top, p.size.width(), p.size.height());
}

int StripLayout::pageAtSceneY(qreal y) const
{
    if (m_pages.isEmpty())
        return -1;
    for (int i = m_pages.size() - 1; i >= 0; --i)
        if (y >= m_pages.at(i).top)
            return i;
    return 0;   // above the first page: clamp, never fall through to an absolute placement
}

QString StripLayout::anchorUidForPage(int page) const
{
    return this->page(page).inputUid;
}

int StripLayout::pageForAnchor(const QString& uid) const
{
    if (uid.isEmpty())
        return -1;
    for (int p = 0; p < m_pages.size(); ++p)
        if (m_pages.at(p).inputUid == uid)
            return p;
    return -1;
}

QPointF StripLayout::scenePosOf(const Platemaker::Models::StripOverlay& o) const
{
    const int page = pageForAnchor(QString::fromStdString(o.anchorInputUid));
    const int top  = (page >= 0) ? m_pages.at(page).top : 0;
    return QPointF(pixels(o.xFrac), top + pixels(o.yFrac));
}

std::optional<StripLayout::Anchored> StripLayout::anchoredAt(const QPointF& topLeft, qreal width,
                                                             std::optional<qreal> pageY) const
{
    const int page = m_width > 0 ? pageAtSceneY(pageY.value_or(topLeft.y())) : -1;
    if (page < 0)
        return std::nullopt;
    return Anchored{anchorUidForPage(page), fraction(topLeft.x()), fraction(topLeft.y() - m_pages.at(page).top),
                    fraction(width)};
}

StripLayout::Anchored StripLayout::anchoredOn(const QString& anchor, const QPointF& topLeft, qreal width) const
{
    // Measured the way scenePosOf() reads it back.
    const int page = pageForAnchor(anchor);
    const int top  = page >= 0 ? m_pages.at(page).top : 0;
    return {anchor, fraction(topLeft.x()), fraction(topLeft.y() - top), fraction(width)};
}

qreal StripLayout::scaleOf(const Platemaker::Models::StripOverlay& o, qreal naturalWidth) const
{
    if (o.wFrac <= 0.0 || naturalWidth <= 0.0)
        return 1.0;
    return pixels(o.wFrac) / naturalWidth;
}

double StripLayout::percentOf(double wFrac, qreal naturalWidth) const
{
    return naturalWidth > 0.0 ? pixels(wFrac) * 100.0 / naturalWidth : 0.0;
}

namespace {
//! Two rectangles that only touch, a gap apart, may differ by rounding: they are not taken as overlapping.
constexpr qreal k_touchTolerance = 1e-6;
}  // namespace

std::optional<QPointF> StripLayout::freePlace(const QRectF& page, const QList<QRectF>& taken, const QSizeF& size,
                                              const QPointF& wanted, qreal gap)
{
    const QRectF inside = page.adjusted(-k_touchTolerance, -k_touchTolerance, k_touchTolerance, k_touchTolerance);
    const qreal  room   = gap - k_touchTolerance;
    const auto   fits   = [&](const QPointF& at) {
        const QRectF r(at, size);
        const QRectF around = r.adjusted(-room, -room, room, room);
        return inside.contains(r) && std::none_of(taken.cbegin(), taken.cend(),
                                                  [&](const QRectF& t) { return around.intersects(t); });
    };
    // The rows: the one wanted, then under each thing taken, downward; then from the page's top, those above it.
    QList<qreal> below{wanted.y()}, above{page.top()}, lefts{page.left()};
    for (const QRectF& t : taken) {
        (t.bottom() + gap >= wanted.y() ? below : above).append(t.bottom() + gap);
        lefts.append(t.right() + gap);
    }
    std::sort(below.begin(), below.end());
    std::sort(above.begin(), above.end());
    std::sort(lefts.begin(), lefts.end());
    const QList<qreal> rows = below + above;
    for (const qreal y : rows)
        if (fits({wanted.x(), y}))
            return QPointF(wanted.x(), y);
    for (const qreal x : lefts)
        for (const qreal y : rows)
            if (fits({x, y}))
                return QPointF(x, y);
    return std::nullopt;
}

}  // namespace StripEdit
