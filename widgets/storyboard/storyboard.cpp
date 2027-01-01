#include "storyboard.hpp"

#include "cutting.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Storyboard {

namespace {

//! Two places this near are one: less than a measure is written to.
constexpr double k_same = 1e-5;
//! A scene's area this near to its frame is the frame: measures are written to a hundredth of a per cent.
constexpr double k_sameArea = 1e-4;
//! Frames that overlap by less than this only touch.
constexpr double k_touching = 1e-3;

bool overlap(const Placed& a, const Placed& b)
{
    const QRectF both = a.rect & b.rect;
    return both.width() > k_touching && both.height() > k_touching;
}

Script::Text& textOf(Script::Document& script, const Placed& panel)
{
    return script.pages[panel.page].texts[panel.text];
}

void setStack(Script::Text& panel, int stack)
{
    Script::setValue(panel.meta, Script::k_stack, stack != 0 ? QString::number(stack) : QString(), 5);
}

//! The panels and the pages of a script, laid out together: each needs the other where a page is shown as its picture.
struct Laid
{
    QList<Placed> panels;
    QList<Page>   pages;
};

Laid laid(const Script::Document& script)
{
    Laid                  out;
    std::optional<double> end    = 0.0;   // of the page before
    double                lowest = 0.0;   // what the next gap is counted from
    double                shown  = 0.0;   // to where pictures of pages reach: no panel after them is over them
    for (int b = 0; b < script.pages.size(); ++b) {
        const Script::Page& box = script.pages[b];
        Page                page{b, int(out.panels.size()), int(out.panels.size()) - 1, box.drawn.has_value(), 0.0, end, std::nullopt};
        for (int t = 0; t < box.texts.size(); ++t) {
            if (!box.texts[t].panel)
                continue;
            const Frame frame = frameOf(box.texts[t]);
            if (page.picture && !page.hasPanels() && !page.top)
                page.top = lowest + std::max(0.0, frame.gap) / 2.0;   // the page before is not cut: in the middle of the gap, as cutting it would
            const QRectF rect(frame.left, std::max(page.picture ? 0.0 : shown, lowest + frame.gap), frame.width, frame.height);
            out.panels.append({b, t, frame, rect, lowest, page.picture});
            lowest    = std::max(lowest, rect.bottom());
            page.last = int(out.panels.size()) - 1;
        }
        if (!page.hasPanels() && !page.picture)
            continue;
        const auto cut = page.hasPanels() ? Script::measureOf(Script::valueOf(box.meta, Script::k_cut)) : std::nullopt;
        if (page.picture) {
            page.top    = page.top.value_or(lowest + Frame{}.gap);
            page.bottom = *page.top + *box.drawn;
            shown       = *page.bottom;
            lowest      = shown - cut.value_or(0.0);   // the next panel is as far below the page's end as its script has it
        } else if (cut) {
            page.bottom = lowest + *cut;
        }
        page.lowest = lowest;
        end         = page.bottom;
        out.pages.append(page);
    }
    return out;
}

//! Gives the frames after panel @p panel the tops they have in @p before again.
void keepBelow(Script::Document& script, const QList<Placed>& before, int panel)
{
    // A page shown as its picture stands where the page before it ends: that end is kept first.
    const QList<Page> pages = pagesOf(script);
    for (int g = 0; g + 1 < pages.size(); ++g) {
        Script::Page& box = script.pages[pages[g].box];
        const auto    cut = Script::measureOf(Script::valueOf(box.meta, Script::k_cut));
        if (panel < pages[g].first || panel > pages[g].last || !cut || !pages[g + 1].picture)
            continue;
        double lowest = 0.0;   // as it was
        for (int p = pages[g].first; p <= pages[g].last; ++p)
            lowest = std::max(lowest, before[p].rect.bottom());
        Script::setValue(box.meta, Script::k_cut, Script::measured(std::max(0.0, *cut + lowest - pages[g].lowest)), 0);
    }
    QList<Placed> now = layOut(script);
    for (int p = panel + 1; p < before.size(); ++p) {
        const double moved = now[p].rect.top() - before[p].rect.top();
        if (std::abs(moved) < k_same)
            continue;
        Frame frame = now[p].frame;
        frame.gap -= moved;
        setFrame(textOf(script, now[p]), frame);
        now = layOut(script);   // what is below stands by it
    }
}

}  // namespace

Frame frameOf(const Script::Text& panel)
{
    Frame      frame;
    const auto read = [&panel](QLatin1StringView key, double& into, double least) {
        if (const auto value = Script::measureOf(Script::valueOf(panel.meta, key)); value && *value >= least)
            into = *value;
    };
    constexpr double k_any = -1e9;
    read(Script::k_gap, frame.gap, k_any);
    read(Script::k_left, frame.left, k_any);
    read(Script::k_width, frame.width, k_minSide);
    read(Script::k_height, frame.height, k_minSide);
    frame.border = Script::valueOf(panel.meta, Script::k_border).compare(Script::k_no, Qt::CaseInsensitive) != 0;
    frame.stack  = Script::valueOf(panel.meta, Script::k_stack).toShort();
    return frame;
}

void setFrame(Script::Text& panel, const Frame& frame)
{
    if (Script::measured(frame.gap) != Script::measured(frameOf(panel).gap))
        Script::setValue(panel.meta, Script::k_ownGap, {}, 0);
    Script::setValue(panel.meta, Script::k_gap, Script::measured(frame.gap), 0);
    Script::setValue(panel.meta, Script::k_left, Script::measured(frame.left), 1);
    Script::setValue(panel.meta, Script::k_width, Script::measured(frame.width), 2);
    Script::setValue(panel.meta, Script::k_height, Script::measured(frame.height), 3);
    Script::setValue(panel.meta, Script::k_border, frame.border ? QString() : QString(Script::k_no), 4);
    setStack(panel, frame.stack);
}

QRectF areaOf(const Script::Text& panel)
{
    if (const auto a = Script::sceneNumbersOf(Script::k_area, Script::valueOf(panel.scene.meta, Script::k_area)))
        return {(*a)[0], (*a)[1], (*a)[2], (*a)[3]};
    const Frame frame = frameOf(panel);
    return {0.0, 0.0, frame.width, frame.height};
}

void setArea(Script::Text& panel, const QRectF& area)
{
    const Frame frame = frameOf(panel);
    const bool  fits  = std::abs(area.left()) < k_sameArea && std::abs(area.top()) < k_sameArea && std::abs(area.width() - frame.width) < k_sameArea
                     && std::abs(area.height() - frame.height) < k_sameArea;
    Script::setValue(panel.scene.meta, Script::k_area,
                     fits ? QString() : Script::sceneNumbers(Script::k_area, {area.left(), area.top(), area.width(), area.height()}),
                     panel.scene.meta.size());
}

QList<Placed> layOut(const Script::Document& script) { return laid(script).panels; }

QList<Page> pagesOf(const Script::Document& script) { return laid(script).pages; }

std::optional<int> Page::height(int width) const
{
    return top && bottom ? std::optional(int(std::lround((*bottom - *top) * width))) : std::nullopt;
}

double lengthOf(const QList<Placed>& panels)
{
    double lowest = 0.0;
    for (const Placed& p : panels)
        lowest = std::max(lowest, p.rect.bottom());
    return lowest;
}

QList<int> stackOf(const QList<Placed>& panels)
{
    QList<int> out(panels.size());
    std::iota(out.begin(), out.end(), 0);
    std::ranges::stable_sort(out, {}, [&](int p) { return panels[p].frame.stack; });
    return out;
}

QList<int> over(const QList<Placed>& panels, int panel)
{
    QList<int> out = stackOf(panels);
    out.remove(0, out.indexOf(panel) + 1);
    out.removeIf([&](int p) { return !overlap(panels[p], panels[panel]); });
    return out;
}

void restack(Script::Document& script, int panel, bool up, bool all)
{
    const QList<Placed> panels = layOut(script);
    if (panel < 0 || panel >= panels.size())
        return;
    QList<int> order = stackOf(panels);   // the way it goes: from the lowest, or from the highest
    if (!up)
        std::ranges::reverse(order);
    const qsizetype from = order.indexOf(panel);
    qsizetype       to   = from;
    for (qsizetype i = from + 1; i < order.size() && (all || to == from); ++i)
        if (overlap(panels[order[i]], panels[panel]))
            to = i;
    if (to == from)
        return;
    order.move(from, to);
    // Each goes as far as those it is past now ask, and no farther.
    for (qsizetype i = 0; i < order.size(); ++i) {
        const int p     = order[i];
        int       stack = panels[p].frame.stack;
        for (const int q : order.first(i))
            if (overlap(panels[p], panels[q])) {
                const int other = frameOf(textOf(script, panels[q])).stack;
                stack           = up ? std::max(stack, q < p ? other : other + 1) : std::min(stack, p < q ? other : other - 1);
            }
        setStack(textOf(script, panels[p]), stack);
    }
}

int panelAt(const QList<Placed>& panels, int page, int text)
{
    for (int p = int(panels.size()) - 1; p >= 0; --p)
        if (panels[p].page == page && panels[p].text <= text)
            return p;
    return -1;
}

void move(Script::Document& script, int panel, QPointF by, bool alone)
{
    const QList<Placed> before = layOut(script);
    if (panel < 0 || panel >= before.size())
        return;
    Frame        frame = before[panel].frame;
    const double top   = before[panel].rect.top();
    // From where it is seen: a gap that would put it above the strip is taken as reaching its top.
    frame.gap           = std::max(0.0, top + by.y()) - before[panel].base;
    frame.left          = std::clamp(frame.left + by.x(), k_minSide - frame.width, 1.0 - k_minSide);
    setFrame(textOf(script, before[panel]), frame);
    if (alone)
        keepBelow(script, before, panel);
}

void resize(Script::Document& script, int panel, Qt::Edges edges, QPointF by, bool alone)
{
    const QList<Placed> before = layOut(script);
    if (panel < 0 || panel >= before.size())
        return;
    QRectF r = before[panel].rect;
    if (edges & Qt::LeftEdge)
        r.setLeft(std::min(r.left() + by.x(), r.right() - k_minSide));
    if (edges & Qt::RightEdge)
        r.setRight(std::max(r.right() + by.x(), r.left() + k_minSide));
    if (edges & Qt::TopEdge)
        r.setTop(std::clamp(r.top() + by.y(), 0.0, r.bottom() - k_minSide));
    if (edges & Qt::BottomEdge)
        r.setBottom(std::max(r.bottom() + by.y(), r.top() + k_minSide));
    Frame frame  = before[panel].frame;
    frame.gap    = r.top() - before[panel].base;
    frame.left   = r.left();
    frame.width  = r.width();
    frame.height = r.height();
    Script::Text& text = textOf(script, before[panel]);
    const QRectF  area = areaOf(text).translated(before[panel].rect.topLeft() - r.topLeft());   // of the frame as it was
    setFrame(text, frame);
    if (!text.scene.file().isEmpty())
        setArea(text, area);
    if (alone)
        keepBelow(script, before, panel);
}

void setFrame(Script::Document& script, int panel, const Frame& frame)
{
    const QList<Placed> panels = layOut(script);
    if (panel < 0 || panel >= panels.size())
        return;
    Script::Text& text = textOf(script, panels[panel]);
    const QRectF  area = areaOf(text);   // of the frame as it was: the scene keeps to its corner
    setFrame(text, frame);
    if (!text.scene.file().isEmpty())
        setArea(text, area);
}

int sceneAbove(const Script::Document& script, int panel, const QString& file)
{
    const QList<Placed> panels = layOut(script);
    for (int p = std::min(panel, int(panels.size())) - 1; p >= 0; --p)
        if (const QString has = script.pages[panels[p].page].texts[panels[p].text].scene.file(); file.isEmpty() ? !has.isEmpty() : has == file)
            return p;
    return -1;
}

void setScene(Script::Document& script, int panel, const QString& file)
{
    const QList<Placed> panels = layOut(script);
    if (panel < 0 || panel >= panels.size())
        return;
    if (const int above = file.isEmpty() ? -1 : sceneAbove(script, panel, file); above >= 0) {
        takeScene(script, panel, above);
        return;
    }
    Script::Scene& scene = textOf(script, panels[panel]).scene;
    scene                = {};
    Script::setValue(scene.meta, Script::k_file, file, 0);
}

void takeScene(Script::Document& script, int panel, int other)
{
    const QList<Placed> panels = layOut(script);
    if (panel < 0 || panel >= panels.size() || other < 0 || other >= panels.size())
        return;
    Script::Text& text = textOf(script, panels[panel]);
    text.scene         = textOf(script, panels[other]).scene;
    Script::setValue(text.scene.meta, Script::k_area, {}, 0);
}

void startScene(Script::Document& script, int panel, QLatin1StringView start)
{
    const QList<Placed> panels = layOut(script);
    if (panel < 0 || panel >= panels.size())
        return;
    Script::Entries& meta = textOf(script, panels[panel]).scene.meta;
    for (const QLatin1StringView camera : {Script::k_at, Script::k_yaw, Script::k_pitch, Script::k_roll, Script::k_lens, Script::k_takesIn,
                                           Script::k_verticals, Script::k_area})
        Script::setValue(meta, camera, {}, 0);
    Script::setValue(meta, Script::k_start, start, 1);   // after the file, as it is written
}

std::pair<int, int> addPanel(Script::Document& script, int panel)
{
    const QList<Placed> panels = layOut(script);
    if (script.pages.isEmpty())
        script.pages.append(Script::Page{});
    int page = int(script.pages.size()) - 1;
    int text = int(script.pages[page].texts.size());
    if (panel >= 0 && panel < panels.size()) {
        page = panels[panel].page;
        text = panels[panel].text + Script::panelSize(script.pages[page], panels[panel].text);
    }
    if (isDrawn(script.pages[page])) {
        ++page;
        if (page == script.pages.size() || isDrawn(script.pages[page]))
            script.pages.insert(page, Script::Page{});
        const QList<Script::Text>& there = script.pages[page].texts;
        text = int(std::ranges::find_if(there, &Script::Text::panel) - there.begin());
    }
    script.pages[page].texts.insert(text, Script::Text{{}, {}, true});
    return {page, text};
}

}  // namespace Storyboard
