#include "storyboard.hpp"

#include <algorithm>
#include <cmath>

namespace Storyboard {

namespace {

//! Two places this near are one: less than a measure is written to.
constexpr double k_same = 1e-5;

Script::Text& textOf(Script::Document& script, const Placed& panel)
{
    return script.pages[panel.page].texts[panel.text];
}

//! Gives the frames after panel @p panel the tops they have in @p before again.
void keepBelow(Script::Document& script, const QList<Placed>& before, int panel)
{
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
    return frame;
}

void setFrame(Script::Text& panel, const Frame& frame)
{
    Script::setValue(panel.meta, Script::k_gap, Script::measured(frame.gap), 0);
    Script::setValue(panel.meta, Script::k_left, Script::measured(frame.left), 1);
    Script::setValue(panel.meta, Script::k_width, Script::measured(frame.width), 2);
    Script::setValue(panel.meta, Script::k_height, Script::measured(frame.height), 3);
    Script::setValue(panel.meta, Script::k_border, frame.border ? QString() : QString(Script::k_no), 4);
}

QList<Placed> layOut(const Script::Document& script)
{
    QList<Placed> out;
    double        lowest = 0.0;
    for (int p = 0; p < script.pages.size(); ++p)
        for (int t = 0; t < script.pages[p].texts.size(); ++t) {
            const Script::Text& text = script.pages[p].texts[t];
            if (!text.panel)
                continue;
            const Frame  frame = frameOf(text);
            const QRectF rect(frame.left, std::max(0.0, lowest + frame.gap), frame.width, frame.height);
            lowest = std::max(lowest, rect.bottom());
            out.append({p, t, frame, rect});
        }
    return out;
}

double lengthOf(const QList<Placed>& panels)
{
    double lowest = 0.0;
    for (const Placed& p : panels)
        lowest = std::max(lowest, p.rect.bottom());
    return lowest;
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
    const double lowest = panel > 0 ? lengthOf(before.first(panel)) : 0.0;
    frame.gap           = std::max(0.0, top + by.y()) - lowest;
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
    frame.gap    = r.top() - (panel > 0 ? lengthOf(before.first(panel)) : 0.0);
    frame.left   = r.left();
    frame.width  = r.width();
    frame.height = r.height();
    setFrame(textOf(script, before[panel]), frame);
    if (alone)
        keepBelow(script, before, panel);
}

void setFrame(Script::Document& script, int panel, const Frame& frame)
{
    const QList<Placed> panels = layOut(script);
    if (panel >= 0 && panel < panels.size())
        setFrame(textOf(script, panels[panel]), frame);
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
    script.pages[page].texts.insert(text, Script::Text{{}, {}, true});
    return {page, text};
}

}  // namespace Storyboard
