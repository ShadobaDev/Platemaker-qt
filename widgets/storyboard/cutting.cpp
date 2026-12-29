#include "cutting.hpp"

#include <QDir>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Storyboard {

namespace {

//! Two panels nearer than this share of the strip's width stand together: no page ends between them.
constexpr double k_narrowestGap = 0.03;
//! A cut keeps this share of its gap on either side.
constexpr double k_besideCut = 0.1;
//! In widths: a panel no further past a line is only rounded there.
constexpr double k_touching = 0.001;

//! Sizes tried when those there are do not serve: the target and every so much of it more or less, a round number.
constexpr int k_sizeStepOf = 24, k_roundTo = 40;
constexpr int k_mostNewSizes = 4;

// What a page costs: how far it is from the target, as a share, squared; so does empty room at the chapter's end, which
// would be published. A change of its gaps weighs more than as much of its height, being seen, and a size there is no
// profile for as much as a page about a third off the target.
constexpr double k_gapWeight = 4.0;
constexpr double k_newSizeCost = 0.10;

//! Two shares nearer than this are the same: what is left of rounding is no change of a gap.
constexpr double k_sameShare = 1e-9;

constexpr double k_never = std::numeric_limits<double>::infinity();

/**
 * \brief A stretch of panels to be cut: what stands between two places a cut may be, and the gaps there. All in pixels.
 *
 * gaps[0] is above the first run, gaps[r] above run r, and gaps[runs.size()] below the last.
 */
struct Stretch
{
    struct Run
    {
        int    first, last;   //!< Its panels.
        double height;
    };
    QList<Run>    runs;
    QList<double> gaps;
    bool          open = false;   //!< Nothing stands below it: its last page may end in empty room,
    double        end  = 0.0;     //!< and has so much of it at least, which is not changed as the gaps are.
};

//! A page being weighed: it ends in the gap after a run, @c share of it down.
struct Step
{
    double cost  = k_never;
    double share = 0.0;
    int    from  = -1;      //!< The state it starts at.
    double height = 0.0;
    double scale  = 1.0;    //!< Its gaps' change.
};

constexpr int k_buckets = 10;   //!< Of each gap, the best page ending in each tenth is kept.

//! The cheapest pages found.
struct Weighed
{
    QList<Step> pages;        //!< In order.
    QList<int>  after;        //!< For each, the run it ends after.
    double      cost = k_never;
    int         reached = 0;  //!< How many runs were put on pages: all, unless it is stuck.
};

//! The cheapest pages for @p s of the heights @p sizes, or (none given) of any.
Weighed weigh(const Stretch& s, const PageRules& rules, const QList<int>& sizes)
{
    const int    runs = int(s.runs.size()), tallest = rules.tallest();
    const double flex = std::max(0.0, rules.gapChange);
    const auto   id   = [](int run, int bucket) { return run * k_buckets + bucket; };   // `run` runs are on pages
    QList<Step>  best((runs + 1) * k_buckets);
    best[0].cost = 0.0;
    Weighed out;
    for (int r = 0; r < runs; ++r)
        for (int b = 0; b < k_buckets; ++b) {
            const Step start = best[id(r, b)];
            if (start.cost == k_never)
                continue;
            out.reached  = std::max(out.reached, r);
            double solid = 0.0, gap = s.gaps[r] * (1.0 - (r == 0 ? 0.0 : start.share));
            for (int e = r + 1; e <= runs; ++e) {
                solid += s.runs[e - 1].height;
                if (e - 1 > r)
                    gap += s.gaps[e - 1];
                if (solid + gap * (1.0 - flex) > tallest)
                    break;
                const bool   last = e == runs;
                if (last && s.open)
                    solid += s.end;
                const double low = last ? 1.0 : k_besideCut, high = last ? 1.0 : 1.0 - k_besideCut;
                const auto   take = [&](double height, double share, double scale, double empty = 0.0) {
                    if (height > tallest || height <= 0.0)
                        return;
                    const double off  = (height - rules.target) / rules.target, change = scale - 1.0;
                    const double bare = empty / rules.target;
                    const double cost = start.cost + off * off + bare * bare + k_gapWeight * change * change;
                    Step&        there = best[id(e, std::min(k_buckets - 1, int(share * k_buckets)))];
                    if (cost < there.cost)
                        there = {cost, share, id(r, b), height, scale};
                };
                if (sizes.isEmpty()) {
                    for (const double share : {low, (low + high) / 2.0, high})
                        take(std::round(solid + gap + share * s.gaps[e]), share, 1.0);
                    continue;
                }
                for (const int height : sizes)
                    for (const double wanted : {1.0, 1.0 - flex, 1.0 + flex}) {
                        // Where the page ends for its gaps to be scaled as wanted; within its gap, scaled as little more.
                        const double room  = (height - solid) / wanted - gap;
                        const double share = s.gaps[e] > 0.0 ? std::clamp(room / s.gaps[e], low, high) : 1.0;
                        const double all   = gap + share * s.gaps[e];
                        const double scale = all > 0.0 ? (height - solid) / all : (height >= solid ? 1.0 : 0.0);
                        if (last && s.open && scale >= 1.0)
                            take(height, share, 1.0, height - solid - all);
                        else if (std::abs(scale - 1.0) <= flex + k_sameShare)
                            take(height, share, scale);
                    }
            }
        }
    int at = -1;
    for (int b = 0; b < k_buckets; ++b)
        if (best[id(runs, b)].cost < out.cost) {
            at       = id(runs, b);
            out.cost = best[at].cost;
        }
    if (at < 0)
        return out;
    out.reached = runs;
    for (; at > 0 && best[at].from >= 0; at = best[at].from) {
        out.pages.prepend(best[at]);
        out.after.prepend(at / k_buckets);
    }
    return out;
}

//! The pages for @p s, new sizes among them only where they are worth it; @p sizes grows by those.
Weighed choose(const Stretch& s, const PageRules& rules, QList<int>& sizes)
{
    if (!sizes.contains(rules.target) && rules.target <= rules.tallest())
        sizes.append(rules.target);
    Weighed   plan = weigh(s, rules, sizes);
    const int step = std::max(1, int(std::lround(double(rules.target) / k_sizeStepOf / k_roundTo))) * k_roundTo;
    for (int added = 0; added < k_mostNewSizes; ++added) {
        Weighed best;
        int  size = 0;
        for (int h = rules.target % step + step; h <= rules.tallest(); h += step) {
            if (sizes.contains(h))
                continue;
            const Weighed with = weigh(s, rules, sizes + QList<int>{h});
            if (with.cost < best.cost || (best.cost == k_never && with.reached > best.reached)) {
                best = with;
                size = h;
            }
        }
        if (size == 0 || (plan.cost != k_never && best.cost + k_newSizeCost >= plan.cost))
            break;
        plan = best;
        sizes.append(size);
    }
    return plan.cost != k_never ? plan : weigh(s, rules, {});   // each page as tall as it comes
}

Script::Text& textOf(Script::Document& script, const Placed& panel)
{
    return script.pages[panel.page].texts[panel.text];
}

//! @p page says @p value of @p key, after what it says already and before the author's notes.
void setKey(Script::Page& page, QLatin1StringView key, const QString& value)
{
    Script::setValue(page.meta, key, value, page.meta.size() - Script::commentsOf(page.meta).size());
}

void setCut(Script::Page& page, std::optional<double> cut)
{
    setKey(page, Script::k_cut, cut ? Script::measured(*cut) : QString());
}

/**
 * \brief Gives the panels of @p script the gaps their author gave them, where a cut changed them (Script::k_ownGap), but
 *        within the pages that @p stay (one for each of pagesOf()). The first panel of such a page is as far below its page's top as it was.
 */
void giveGapsBack(Script::Document& script, const QList<bool>& stay)
{
    const QList<Placed> panels = layOut(script);
    const QList<Page>   pages  = pagesOf(script);
    for (int g = 0; g < pages.size(); ++g) {
        const bool stays = stay[g], below = g > 0 && !stay[g - 1];
        for (int p = pages[g].first; p <= (stays ? pages[g].first : pages[g].last); ++p) {
            Script::Text& text = textOf(script, panels[p]);
            const auto    own  = Script::measureOf(Script::valueOf(text.meta, Script::k_ownGap));
            if (!own || (stays && !below))
                continue;
            Frame        frame = panels[p].frame;
            const double more  = *own - frame.gap;
            frame.gap          = *own;
            setFrame(text, frame);
            Script::Page& above = script.pages[pages[std::max(0, g - 1)].box];
            if (const auto cut = Script::measureOf(Script::valueOf(above.meta, Script::k_cut)); cut && stays)
                setCut(above, std::max(0.0, *cut + more));   // the gap's part above the cut was changed, not the page's own
        }
    }
}

/**
 * \brief Page-boxes @p from to @p to of @p script dealt anew: a box ends after each of @p ends (panels, as the script
 *        numbers them). Those that stand for a page of the strip, having no panels here, come after them as they were.
 */
void deal(Script::Document& script, int from, int to, const QList<int>& ends)
{
    const QList<Placed> panels = layOut(script);
    int                 panel  = int(std::count_if(panels.cbegin(), panels.cend(), [&](const Placed& p) { return p.page < from; }));
    QList<Script::Page> boxes{Script::Page{}}, drawn;
    QList<Script::Entries> said;   // what the author said of each old box
    int                    end = 0;
    for (int b = from; b <= to; ++b) {
        Script::Page& old = script.pages[b];
        if (isDrawn(old)) {
            drawn.append(old);
            continue;
        }
        setCut(old, std::nullopt);
        said.append(old.meta);
        for (const Script::Text& text : std::as_const(old.texts)) {
            if (text.panel) {
                if (end < ends.size() - 1 && panel > ends[end]) {
                    boxes.append(Script::Page{});
                    ++end;
                }
                ++panel;
            }
            boxes.last().texts.append(text);
        }
    }
    // It goes with the new boxes in order; with fewer of them than there were, the last takes the rest, but for their files.
    for (qsizetype b = boxes.size(); b < said.size(); ++b)
        Script::setValue(said[b], Script::k_template, {}, 0);
    for (int b = 0; b < said.size(); ++b)
        boxes[std::min<qsizetype>(b, boxes.size() - 1)].meta += said[b];
    script.pages.remove(from, to - from + 1);
    boxes += drawn;
    for (int b = 0; b < boxes.size(); ++b)
        script.pages.insert(from + b, boxes[b]);
}

}  // namespace

Shape shapeOf(const Script::Document& script, const Shape& usual)
{
    const auto numbers = [&](QLatin1StringView key) { return Script::pageNumbersOf(key, Script::valueOf(script.chapter, key)); };
    Shape      shape   = usual;
    if (const auto size = numbers(Script::k_pageSize)) {
        shape.width  = size->at(0);
        shape.height = size->at(1);
    }
    if (const auto margins = numbers(Script::k_pageMargins)) {
        shape.top    = margins->at(0);
        shape.right  = margins->at(1);
        shape.bottom = margins->at(2);
        shape.left   = margins->at(3);
    }
    if (const auto dpi = numbers(Script::k_pageDpi))
        shape.dpi = dpi->at(0);
    return shape;
}

void setShape(Script::Document& script, const Shape& shape, const Shape& usual)
{
    const bool own = !(shape == usual);
    const auto set = [&](QLatin1StringView key, const QString& value) {
        // After what is there already, before the author's notes.
        Script::setValue(script.chapter, key, own ? value : QString(),
                         script.chapter.size() - Script::commentsOf(script.chapter).size());
    };
    set(Script::k_pageSize, QStringLiteral("%1x%2").arg(shape.width).arg(shape.height));
    set(Script::k_pageMargins, QStringLiteral("%1 %2 %3 %4").arg(shape.top).arg(shape.right).arg(shape.bottom).arg(shape.left));
    set(Script::k_pageDpi, QString::number(shape.dpi));
}

Drawing drawingOn(const Shape& page, const QList<Canvas>& canvases)
{
    Drawing out{page, {}};
    for (const Canvas& c : canvases) {
        Shape like  = c.shape;
        like.height = page.height;
        like.dpi    = page.dpi;   // says nothing of the pixels
        if (like == page)
            out.sizes.append({c.name, c.shape.height});
    }
    return out;
}

int PageRules::tallest() const
{
    const int across = width + marginsAcross;
    if (across <= 0 || across > longestSide)
        return 0;
    return std::max(0, int(std::min(double(longestSide), std::floor(megapixels * 1e6 / across))) - marginsDown);
}

std::optional<int> Page::height(int width) const
{
    return top && bottom ? std::optional(int(std::lround((*bottom - *top) * width))) : std::nullopt;
}

QList<Page> pagesOf(const Script::Document& script)
{
    const QList<Placed>   panels = layOut(script);
    QList<Page>           out;
    std::optional<double> end    = 0.0;
    double                lowest = 0.0;
    for (int p = 0; p < panels.size();) {
        Page page{panels[p].page, p, p, 0.0, end, std::nullopt};
        for (; p < panels.size() && panels[p].page == page.box; ++p) {
            page.last = p;
            lowest    = std::max(lowest, panels[p].rect.bottom());
        }
        page.lowest = lowest;
        if (const auto cut = Script::measureOf(Script::valueOf(script.pages[page.box].meta, Script::k_cut)))
            page.bottom = lowest + *cut;
        end = page.bottom;
        out.append(page);
    }
    return out;
}

QString templateOf(const Script::Page& page)
{
    // The script may have been written anywhere: its path must not lead out of the folder.
    const QString path = QDir::cleanPath(Script::valueOf(page.meta, Script::k_template));
    const bool    out  = QDir::isAbsolutePath(path) || path.contains(u':') || path.startsWith(QLatin1StringView(".."));
    return out || !path.endsWith(QLatin1StringView(".psd"), Qt::CaseInsensitive) ? QString() : path;
}

void setTemplate(Script::Page& page, const QString& path)
{
    setKey(page, Script::k_template, path);
}

bool isDrawn(const Script::Page& page)
{
    return !Script::valueOf(page.meta, Script::k_pageId).isEmpty();
}

QList<bool> staysOf(const Script::Document& script, std::optional<int> from)
{
    QList<bool> stay;
    for (const Page& page : pagesOf(script)) {
        const Script::Page& box = script.pages[page.box];
        const bool          cut = page.top && page.bottom;
        stay.append(isDrawn(box) || (cut && !templateOf(box).isEmpty() && (!from || stay.size() < *from)));
    }
    return stay;
}

int panelAcross(const Script::Document& script, int page)
{
    const QList<Page>   pages  = pagesOf(script);
    const QList<Placed> panels = layOut(script);
    if (page < 0 || page >= pages.size() || !pages[page].bottom)
        return -1;
    for (int p = pages[page].last + 1; p < panels.size(); ++p)
        if (panels[p].rect.top() < *pages[page].bottom - k_touching)
            return p;
    return -1;
}

Cut cutIntoPages(Script::Document& script, const PageRules& rules, std::optional<int> from)
{
    const QList<bool> stay = staysOf(script, from);
    Script::Document own = script;   // as its author laid it out: cut again, the same comes out
    giveGapsBack(own, stay);
    const QList<Placed> panels = layOut(own);
    const QList<Page>   pages  = pagesOf(own);
    const int           n      = int(panels.size());
    const double        w      = rules.width;
    Cut                 cut;
    if (n == 0 || w <= 0)
        return cut;

    // Of the panels down to each, the lowest edge; of those from each on, the highest: a cut may be where they part.
    QList<double> lowest(n), highest(n + 1, k_never);
    for (int p = 0; p < n; ++p)
        lowest[p] = std::max(p > 0 ? lowest[p - 1] : 0.0, panels[p].rect.bottom());
    for (int p = n - 1; p >= 0; --p)
        highest[p] = std::min(highest[p + 1], panels[p].rect.top());
    // Where a page ends now: at its cut, or with none in the middle of the gap below it.
    const auto endOf = [&](const Page& page) {
        const double below = page.last + 1 < n ? std::max(0.0, highest[page.last + 1] - page.lowest) : 0.0;
        return page.bottom.value_or(page.lowest + below / 2.0);
    };

    struct Deal
    {
        int        from, to;
        QList<int> ends;
    };
    QList<Deal>   deals;
    QList<double> heights;          // of every page to come, in pixels
    QList<double> wider(n, 0.0);    // how much each panel's gap changes, in widths
    double        begin = 0.0;      // where the next page begins now, in widths
    QList<int>    sizes;
    for (const int size : rules.sizes)
        if (size > 0 && size <= rules.tallest() && !sizes.contains(size))
            sizes.append(size);
    const QList<int> had = sizes;

    for (int g = 0; g < pages.size(); ++g) {
        if (stay[g]) {
            heights.append(std::round((endOf(pages[g]) - begin) * w));
            begin = endOf(pages[g]);
            continue;
        }
        int until = g;   // the pages from g to this one are cut anew
        while (until + 1 < pages.size() && !stay[until + 1])
            ++until;
        const int first = pages[g].first, last = pages[until].last;

        Stretch s;
        s.open = until + 1 == pages.size();
        s.end  = s.open ? rules.endGap : 0.0;
        s.gaps.append(std::max(0.0, highest[first] - begin) * w);
        for (int p = first, from = first; p <= last; ++p) {
            const double gap = p < last ? highest[p + 1] - lowest[p] : endOf(pages[until]) - lowest[last];
            if (p < last && gap < k_narrowestGap)
                continue;
            s.runs.append({from, p, (lowest[p] - highest[from]) * w});
            s.gaps.append(p == last && s.open ? 0.0 : std::max(0.0, gap) * w);
            from = p + 1;
        }

        Weighed plan = choose(s, rules, sizes);
        if (plan.pages.isEmpty() && s.end > 0.0) {   // rather no room at the end than no pages
            s.end = 0.0;
            plan  = choose(s, rules, sizes);
        }
        if (plan.pages.isEmpty()) {
            const Stretch::Run& run = s.runs[std::min<qsizetype>(plan.reached, s.runs.size() - 1)];
            cut.stuck               = {run.first, run.last};
            return cut;
        }
        QList<int> ends;
        int        run   = 0;
        double     share = 0.0;   // how much of the gap above is the page before's,
        double     tail  = 0.0;   // and how tall that part is now, in pixels
        for (int p = 0; p < plan.pages.size(); ++p) {
            const Step& page = plan.pages[p];
            for (const int top = run; run < plan.after[p]; ++run) {
                const double was = s.gaps[run];
                const double is  = run == top ? tail + was * (1.0 - share) * page.scale : was * page.scale;
                wider[s.runs[run].first] = (is - was) / w;
            }
            share = page.share;
            tail  = s.gaps[run] * share * page.scale;
            ends.append(s.runs[run - 1].last);
            heights.append(page.height);
            cut.gapChange = std::max(cut.gapChange, std::abs(page.scale - 1.0));
        }
        if (!s.open)   // the drawn page below stands as far under this one's end as it did
            wider[last + 1] = (tail - s.gaps.last()) / w;
        deals.append({pages[g].box, pages[until].box, ends});
        g = until;
        begin = endOf(pages[until]);
    }

    Script::Document now = own;
    for (int p = 0; p < n; ++p)
        if (wider[p] != 0.0) {
            Frame         frame = panels[p].frame;
            const QString was   = Script::measured(frame.gap);
            frame.gap           = panels[p].rect.top() - (p > 0 ? lowest[p - 1] : 0.0) + wider[p];
            Script::Text& text  = textOf(now, panels[p]);
            setFrame(text, frame);
            if (Script::measured(frame.gap) != was)
                Script::setValue(text.meta, Script::k_ownGap, was, 1);
        }
    for (int d = int(deals.size()) - 1; d >= 0; --d)   // from the end: the boxes above keep their places
        deal(now, deals[d].from, deals[d].to, deals[d].ends);

    // Each page's end from where its panels stand now, so what rounding left is taken up at every page.
    double top = 0.0;
    for (int p = 0; p < heights.size(); ++p) {
        const Page page = pagesOf(now)[p];
        top += heights[p] / w;
        setCut(now.pages[page.box], top - page.lowest);
        cut.heights.append(int(std::lround(heights[p])));
        if (!had.contains(cut.heights.last()) && !cut.newSizes.contains(cut.heights.last()))
            cut.newSizes.append(cut.heights.last());
    }
    script = now;
    return cut;
}

std::optional<std::pair<double, double>> cutReach(const Script::Document& script, int box)
{
    const QList<Placed> panels = layOut(script);
    const QList<Page>   pages  = pagesOf(script);
    for (int g = 0; g < pages.size(); ++g) {
        const Page& page = pages[g];
        if (page.box != box || !page.bottom)
            continue;
        if (isDrawn(script.pages[box]) || (g + 1 < pages.size() && isDrawn(script.pages[pages[g + 1].box])))
            break;
        double below = k_never;
        for (int p = page.last + 1; p < panels.size(); ++p)
            below = std::min(below, panels[p].rect.top());
        return std::pair{page.lowest - *page.bottom, std::max(below, *page.bottom) - *page.bottom};
    }
    return std::nullopt;
}

void moveCut(Script::Document& script, int box, double by)
{
    const auto reach = cutReach(script, box);
    const auto cut   = reach ? Script::measureOf(Script::valueOf(script.pages[box].meta, Script::k_cut)) : std::nullopt;
    if (cut)
        setCut(script.pages[box], *cut + std::clamp(by, reach->first, reach->second));
}

QRectF frameOnPage(const Script::Document& script, int box, int text)
{
    const QList<Placed> panels = layOut(script);
    const int           panel  = panelAt(panels, box, text);
    for (const Page& page : pagesOf(script))
        if (page.box == box && panel >= 0 && page.top && page.bottom && *page.bottom > *page.top) {
            const double tall = *page.bottom - *page.top;
            const QRectF r    = panels[panel].rect;
            return QRectF(r.left(), (r.top() - *page.top) / tall, r.width(), r.height() / tall) & QRectF(0.0, 0.0, 1.0, 1.0);
        }
    return {};
}

void removeCuts(Script::Document& script)
{
    const QList<Page> pages = pagesOf(script);
    QList<bool>       drawn;
    for (const Page& page : pages)
        drawn.append(isDrawn(script.pages[page.box]));
    giveGapsBack(script, drawn);
    QSet<int> kept;   // page-boxes
    for (int g = 0; g < pages.size(); ++g)
        if (drawn[g] || drawn.value(g + 1))
            kept.insert(pages[g].box);
    for (int b = 0; b < script.pages.size(); ++b)
        if (!kept.contains(b) && !isDrawn(script.pages[b]))
            setCut(script.pages[b], std::nullopt);
}

}  // namespace Storyboard
