// The chapter's storyboard: a frame on the strip for each panel of the script.

#include <gtest/gtest.h>

#include "pagefiles.hpp"

#include <QTemporaryDir>

#include <algorithm>

using namespace Storyboard;

namespace {

constexpr double k_near = 1e-4;   //!< A frame's measures are kept to a hundredth of a per cent.

Script::Document script(const char* panels)
{
    return Script::read(QByteArray("<script><page>") + panels + "</page></script>").document;
}

//! The tops of the frames, in per cent of the strip's width.
QList<int> tops(const Script::Document& d)
{
    QList<int> out;
    for (const Placed& p : layOut(d))
        out << qRound(p.rect.top() * 100);
    return out;
}

}  // namespace

/**
 * \brief Each panel has a frame, the default one until it is given another, under the ones before it; a gap below zero
 *        puts it beside them. Three of the default are one page of 1600 x 7680.
 */
TEST(Storyboard, EachPanelHasItsFrameUnderTheOnesBeforeIt)
{
    const Script::Document d = script(R"(<text>no panel yet</text><panel>A</panel><text>a</text><panel/><panel/>)");
    const QList<Placed>    p = layOut(d);
    ASSERT_EQ(p.size(), 3);
    EXPECT_EQ(p[1].text, 3);
    EXPECT_NEAR(lengthOf(p), 7680.0 / 1600.0, k_near);
    EXPECT_NEAR(p[1].rect.top() - p[0].rect.bottom(), Frame{}.gap, k_near);

    const Script::Document beside = script(R"(<panel gap="10%" left="0%" width="45%" height="100%"/>
        <panel gap="-100%" left="50%" width="50%" height="60%" border="no"/><panel gap="20%"/>)");
    EXPECT_EQ(tops(beside), (QList<int>{10, 10, 130})) << "the third is under the taller of the two";
    EXPECT_FALSE(layOut(beside)[1].frame.border);
    EXPECT_EQ(panelAt(layOut(d), 0, 0), -1) << "said before the first panel";
    EXPECT_EQ(panelAt(layOut(d), 0, 2), 0);
    EXPECT_EQ(panelAt(layOut(d), 0, 4), 2);
    EXPECT_EQ(lengthOf(layOut(Script::Document{})), 0.0);
}

/**
 * \brief Of two frames that overlap the later is over the earlier, until one is brought over or sent under the other: its
 *        number stays, and so does how the others lie. Frames that only touch have no order to change.
 */
TEST(Storyboard, AFrameIsPutOverOrUnderThoseItOverlaps)
{
    // A, B and C overlap each other; D only touches C.
    Script::Document d = script(R"(<panel gap="0%" height="100%">A</panel><panel gap="-50%" height="100%">B</panel>
        <panel gap="-80%" height="100%">C</panel><panel gap="0%" height="50%">D</panel>)");
    const Script::Document made = d;
    const auto stack = [&] { return stackOf(layOut(d)); };
    ASSERT_EQ(stack(), (QList<int>{0, 1, 2, 3}));
    EXPECT_EQ(over(layOut(d), 0), (QList<int>{1, 2}));
    EXPECT_TRUE(over(layOut(d), 2).isEmpty()) << "D begins where C ends";

    restack(d, 2, true, true);
    restack(d, 3, false, true);
    restack(d, 0, false, false);
    EXPECT_EQ(d, made) << "nowhere to go";

    restack(d, 2, false, false);
    EXPECT_EQ(over(layOut(d), 2), QList<int>{1}) << "under B, over A still";
    EXPECT_EQ(over(layOut(d), 0), (QList<int>{2, 1}));
    EXPECT_EQ(tops(d), tops(made));
    restack(d, 2, true, false);
    EXPECT_EQ(over(layOut(d), 0), (QList<int>{1, 2})) << "and back";

    d = made;
    restack(d, 1, false, true);
    EXPECT_TRUE(Script::write(d).contains(R"(stack="-1">B)")) << "the least that says it";
    EXPECT_EQ(Script::read(Script::write(d)).document, d);
    restack(d, 1, true, false);
    EXPECT_EQ(over(layOut(d), 0), (QList<int>{1, 2}));
    EXPECT_EQ(d, made) << "nothing is written of the usual order";

    restack(d, 0, true, true);
    EXPECT_TRUE(over(layOut(d), 0).isEmpty());
    EXPECT_EQ(over(layOut(d), 1), (QList<int>{2, 0})) << "C over B still";
    move(d, 0, {0.1, 0.0}, true);
    EXPECT_TRUE(over(layOut(d), 0).isEmpty()) << "a frame moved keeps its place in the stack";

    const Script::Reading wrong = Script::read(R"(<script><page><panel stack="top">A</panel></page></script>)");
    EXPECT_EQ(wrong.document.pages[0].texts[0].meta.size(), 0);
    EXPECT_FALSE(wrong.problems.isEmpty());
}

/**
 * \brief A frame moved or made taller moves what is below it, or alone leaves it where it was; its top edge moves nothing
 *        else. It stays on the strip and keeps a side to take hold of. A panel nobody touched says nothing of its frame.
 */
TEST(Storyboard, WhatIsBelowFollowsUnlessAFrameIsMovedAlone)
{
    const Script::Document start = script("<panel>A</panel><panel>B</panel><panel>C</panel>");
    ASSERT_EQ(tops(start), (QList<int>{30, 190, 350}));

    Script::Document d = start;
    move(d, 1, {0.1, 0.5}, false);
    EXPECT_EQ(tops(d), (QList<int>{30, 240, 400}));
    EXPECT_NEAR(layOut(d)[1].frame.left, 0.15, k_near);
    EXPECT_TRUE(d.pages[0].texts[0].meta.isEmpty() && d.pages[0].texts[2].meta.isEmpty()) << "only what was moved is written";

    d = start;
    move(d, 1, {0, 0.5}, true);
    EXPECT_EQ(tops(d), (QList<int>{30, 240, 350})) << "alone: over the next, which stays";
    move(d, 1, {0, -0.5}, true);
    EXPECT_EQ(tops(d), (QList<int>{30, 190, 350})) << "and back";

    d = start;
    resize(d, 0, Qt::BottomEdge, {0, 1.0}, false);
    EXPECT_EQ(tops(d), (QList<int>{30, 290, 450}));
    d = start;
    resize(d, 0, Qt::BottomEdge | Qt::RightEdge, {-0.2, 1.0}, true);
    EXPECT_EQ(tops(d), (QList<int>{30, 190, 350}));
    EXPECT_NEAR(layOut(d)[0].frame.width, 0.7, k_near);
    d = start;
    resize(d, 1, Qt::TopEdge, {0, 0.4}, false);
    EXPECT_EQ(tops(d), (QList<int>{30, 230, 350})) << "its bottom, and what is below, in place";

    d = start;
    move(d, 0, {-9, -9}, false);
    EXPECT_EQ(tops(d)[0], 0) << "never above the strip";
    EXPECT_NEAR(layOut(d)[0].rect.right(), k_minSide, k_near) << "nor out of its side";
    resize(d, 1, Qt::BottomEdge | Qt::LeftEdge, {9, -9}, false);
    EXPECT_NEAR(layOut(d)[1].rect.width(), k_minSide, k_near);
    EXPECT_NEAR(layOut(d)[1].rect.height(), k_minSide, k_near);
}

/**
 * \brief A frame is kept in the script's file and goes with its panel wherever that is moved; a measure nobody can read
 *        is told and left out.
 */
TEST(Storyboard, AFrameIsKeptWithItsPanel)
{
    Script::Document d = script("<panel>A</panel><text>a</text><panel>B</panel>");
    setFrame(d, 0, Frame{-0.125, 0.0, 1.0, 0.33333, false});
    const QByteArray file = Script::write(d);
    EXPECT_TRUE(file.contains(R"(<panel gap="-12.5%" left="0%" width="100%" height="33.33%" border="no">A</panel>)")) << file.constData();
    EXPECT_EQ(Script::read(file).document, d);
    Script::moveText(d, 0, 0, 0, 3);
    EXPECT_FALSE(layOut(d)[1].frame.border) << "moved below B, its frame with it";
    EXPECT_EQ(addPanel(d, 0), (std::pair{0, 1})) << "after B, above A";
    EXPECT_EQ(addPanel(d, -1), (std::pair{0, 4}));
    Script::Document none;
    EXPECT_EQ(addPanel(none, -1), (std::pair{0, 0}));

    const Script::Reading bad = Script::read(R"(<script><page><panel gap="wide" left="5" width="-20%"/></page></script>)");
    ASSERT_EQ(bad.problems.size(), 2);
    EXPECT_EQ(bad.problems[0].kind, Script::Problem::Kind::NotAMeasure);
    const Frame frame = layOut(bad.document)[0].frame;
    EXPECT_NEAR(frame.gap, Frame{}.gap, k_near);
    EXPECT_NEAR(frame.width, Frame{}.width, k_near) << "a width no frame can have";
}

namespace {

//! The pages' heights on a strip 1600 px wide; -1 for one not cut.
QList<int> heights(const Script::Document& d)
{
    QList<int> out;
    for (const Page& p : pagesOf(d))
        out << p.height(1600).value_or(-1);
    return out;
}

//! @p n panels as tall as @p height and as far apart as @p gap, in per cent, all on one page-box.
Script::Document column(int n, int height, int gap)
{
    QByteArray panels;
    for (int i = 0; i < n; ++i)
        panels += QByteArrayLiteral("<panel gap=\"") + QByteArray::number(gap) + "%\" height=\"" + QByteArray::number(height)
                + "%\"/><text>t" + QByteArray::number(i) + "</text>";
    return script(panels.constData());
}

//! No page of @p d ends within one of its panels.
bool cutsBetweenPanels(const Script::Document& d)
{
    for (const Page& page : pagesOf(d))
        for (const Placed& p : layOut(d))
            if (page.bottom && *page.bottom > p.rect.top() + k_near && *page.bottom < p.rect.bottom() - k_near)
                return false;
    return true;
}

}  // namespace

/**
 * \brief A storyboard is cut between its panels into pages near the target height, of sizes there are profiles for where
 *        the gaps allow, each gap changed by no more than was let. Every panel keeps its words, and a panel made taller
 *        afterwards changes its own page alone.
 */
TEST(Cutting, PagesAreCutBetweenPanelsAtSizesThereAre)
{
    PageRules rules;
    rules.sizes  = {7680};
    rules.endGap = 0;
    Script::Document d = column(9, 130, 30);   // three to a page
    Cut              c = cutIntoPages(d, rules);
    ASSERT_TRUE(c.done());
    EXPECT_EQ(c.heights, (QList<int>{7680, 7680, 7680}));
    EXPECT_TRUE(c.newSizes.isEmpty());
    EXPECT_EQ(heights(d), c.heights);
    EXPECT_LE(c.gapChange, rules.gapChange + k_near);
    EXPECT_TRUE(cutsBetweenPanels(d));
    ASSERT_EQ(d.pages.size(), 3);
    EXPECT_EQ(d.pages[1].texts.size(), 6);
    EXPECT_EQ(d.pages[1].texts[1].text, QStringLiteral("t3"));
    EXPECT_EQ(Script::read(Script::write(d)).document, d) << "the cuts are kept in the script";

    resize(d, 4, Qt::BottomEdge, {0, 0.25}, false);
    EXPECT_EQ(heights(d), (QList<int>{7680, 8080, 7680})) << "its own page alone";
    EXPECT_TRUE(cutsBetweenPanels(d));

    // Uneven panels: the gaps give a little, and the sizes are few.
    Script::Document uneven = script(R"(<panel height="70%"/><panel gap="25%" height="155%"/><panel gap="40%" height="60%"/>
        <panel gap="20%" height="210%"/><panel gap="35%" height="95%"/><panel gap="30%" height="90%"/><panel gap="45%" height="120%"/>
        <panel gap="25%" height="180%"/><panel gap="30%" height="75%"/><panel gap="35%" height="140%"/>)");
    const QList<Placed> before = layOut(uneven);
    c = cutIntoPages(uneven, rules);
    ASSERT_TRUE(c.done());
    EXPECT_EQ(heights(uneven), c.heights);
    EXPECT_LE(c.gapChange, rules.gapChange + k_near);
    EXPECT_LE(c.newSizes.size(), 2);
    EXPECT_TRUE(cutsBetweenPanels(uneven));
    const QList<Placed> after = layOut(uneven);
    for (int p = 1; p < before.size(); ++p)
        EXPECT_NEAR(after[p].frame.gap, before[p].frame.gap, before[p].frame.gap * rules.gapChange + 2 * k_near) << "gap above " << p + 1;

    rules.gapChange = 0.0;
    uneven          = column(9, 130, 30);
    ASSERT_TRUE(cutIntoPages(uneven, rules).done());
    for (const Placed& p : layOut(uneven))
        EXPECT_NEAR(p.frame.gap, 0.30, k_near) << "no gap changed when none may be";

    Script::Document one = script("<panel/>");
    EXPECT_EQ(cutIntoPages(one, PageRules{}).heights.size(), 1);
    Script::Document none;
    EXPECT_TRUE(cutIntoPages(none, PageRules{}).heights.isEmpty());
}

/**
 * \brief The chapter ends so far below its last panel as was asked, whatever the gaps do; cut again, it stays; there may be
 *        more of it for a size there is, and none where the page would be past the limits.
 */
TEST(Cutting, TheChapterEndsBelowItsLastPanel)
{
    const auto below = [](const Script::Document& d) { return (*pagesOf(d).last().bottom - pagesOf(d).last().lowest) * PageRules{}.width; };
    constexpr double k_px = 1.0;   // what rounding a page to whole pixels leaves
    PageRules rules;
    rules.endGap       = 600;
    Script::Document d = column(4, 100, 30);
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    EXPECT_GE(below(d), 600 - k_px);
    const Script::Document once = d;
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    EXPECT_EQ(d, once) << "cut again as it was";

    rules.gapChange   = 0.0;
    rules.sizes       = {4000};   // 480 + 1600 + 600 and room
    rules.target      = 4000;
    Script::Document sized = column(1, 100, 30);
    EXPECT_EQ(cutIntoPages(sized, rules).heights, QList<int>{4000});
    EXPECT_NEAR(below(sized), 4000 - 480 - 1600, k_px);

    rules             = PageRules{};
    rules.longestSide = 8000;
    Script::Document full = script(R"(<panel gap="0%" height="500%"/>)");
    EXPECT_EQ(cutIntoPages(full, rules).heights, QList<int>{8000});
    EXPECT_NEAR(below(full), 0.0, k_px);
}

/**
 * \brief Panels that touch, or stand beside one another, share a page. A page is never past what the drawing program
 *        takes, margins included; panels that would need one are named and nothing is cut.
 */
TEST(Cutting, APageIsNeverPastTheLimits)
{
    PageRules rules;
    EXPECT_EQ(rules.tallest(), 16384);
    rules.marginsAcross = rules.marginsDown = 400;
    EXPECT_EQ(rules.tallest(), 15984);
    rules.megapixels = 20.0;
    EXPECT_EQ(rules.tallest(), 10000 - 400) << "20 million pixels, 2000 across";
    rules.width = 20000;
    EXPECT_EQ(rules.tallest(), 0);

    rules             = PageRules{};
    rules.longestSide = 8000;
    // 500 % of 1600 px is 8000: a panel as tall as the limit, alone on its page with no gap at its sides.
    Script::Document fits = script(R"(<panel gap="0%" height="500%"/>)");
    EXPECT_EQ(cutIntoPages(fits, rules).heights, QList<int>{8000});
    Script::Document past = script(R"(<panel gap="0%" height="100%"/><panel gap="20%" height="500.1%"/><panel/>)");
    const Script::Document was = past;
    Cut c = cutIntoPages(past, rules);
    EXPECT_FALSE(c.done());
    EXPECT_EQ(c.stuck, (std::pair{1, 1}));
    EXPECT_EQ(past, was) << "left as it was";

    Script::Document touching = script(R"(<panel/><panel gap="0%" height="200%"/><panel gap="-200%" left="50%" height="200%"/>
        <panel gap="1%" height="200%"/><panel gap="30%"/>)");
    c = cutIntoPages(touching, rules);
    EXPECT_EQ(c.stuck, (std::pair{0, 3})) << "together they are taller than a page may be";
    rules.longestSide = 16384;
    c = cutIntoPages(touching, rules);
    ASSERT_TRUE(c.done());
    EXPECT_GE(pagesOf(touching)[0].last, 3) << "and with room for them, on one page";
}

/**
 * \brief A page that is drawn (its page-box stands for a page of the strip) keeps its panels and its height, and the pages
 *        after it theirs, however what is between is cut again.
 */
TEST(Cutting, ADrawnPageStaysAsItIs)
{
    PageRules        rules;
    rules.endGap = 0;
    Script::Document d = column(12, 130, 30);
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    ASSERT_EQ(heights(d), (QList<int>{7680, 7680, 7680, 7680}));
    Script::setValue(d.pages[2].meta, Script::k_pageId, QStringLiteral("file-3"), 0);
    d.pages[2].drawn         = 4.8;
    const Script::Page drawn = d.pages[2];

    addPanel(d, 1);
    resize(d, 1, Qt::BottomEdge, {0, 0.8}, false);
    d.pages[1].meta.append({Script::Entry::Kind::Comment, {}, QStringLiteral("rain")});
    const Cut c = cutIntoPages(d, rules);
    ASSERT_TRUE(c.done());
    EXPECT_EQ(heights(d), c.heights);
    const auto same = std::find_if(d.pages.cbegin(), d.pages.cend(), [](const Script::Page& p) { return !Script::valueOf(p.meta, Script::k_pageId).isEmpty(); });
    ASSERT_NE(same, d.pages.cend());
    EXPECT_EQ(same->texts.size(), drawn.texts.size());
    EXPECT_EQ(same->drawn, drawn.drawn) << "how tall its picture is goes with it";
    EXPECT_EQ(same->texts.last().text, drawn.texts.last().text);
    const int at = int(same - d.pages.cbegin());
    EXPECT_EQ(heights(d)[at], 7680);
    EXPECT_EQ(heights(d).last(), 7680);
    EXPECT_TRUE(cutsBetweenPanels(d));
    EXPECT_EQ(Script::commentsOf(d.pages[1].meta), QStringList{"rain"}) << "what the author said stays";
}

namespace {

//! A page of the strip nobody planned, its picture @p tall widths of the strip tall.
Script::Page drawnPage(const char* id, double tall)
{
    Script::Page page;
    Script::setValue(page.meta, Script::k_pageId, QLatin1StringView(id), 0);
    page.drawn = tall;
    return page;
}

}  // namespace

/**
 * \brief A chapter begun without a storyboard goes on from its last page: each page drawn stands in its place, as tall as its
 *        picture, and is counted; the first panel's gap is from the last one's end. Cutting leaves them, and writes nothing on them.
 */
TEST(Cutting, TheStoryboardGoesOnFromThePagesDrawn)
{
    Script::Document d = column(6, 130, 30);
    d.pages.prepend(drawnPage("b", 4.8));
    d.pages.prepend(drawnPage("a", 6.4));
    QList<Page> pages = pagesOf(d);
    ASSERT_EQ(pages.size(), 3);
    EXPECT_TRUE(pages[0].picture && pages[1].picture && !pages[2].picture);
    EXPECT_FALSE(pages[0].hasPanels() || pages[1].hasPanels());
    EXPECT_EQ(pages[2].first, 0);
    EXPECT_EQ(heights(d), (QList<int>{10240, 7680, -1}));
    EXPECT_NEAR(*pages[1].top, 6.4, k_near);
    EXPECT_NEAR(layOut(d)[0].rect.top(), 6.4 + 4.8 + 0.3, k_near);

    PageRules rules;
    rules.sizes  = {7680};
    rules.endGap = 0;
    const Cut c  = cutIntoPages(d, rules);
    ASSERT_TRUE(c.done());
    EXPECT_EQ(c.heights, (QList<int>{10240, 7680, 7680, 7680}));
    EXPECT_TRUE(c.newSizes.isEmpty()) << "no profile is made for a page that is drawn";
    EXPECT_EQ(heights(d), c.heights);
    EXPECT_TRUE(cutsBetweenPanels(d));
    EXPECT_TRUE(Script::valueOf(d.pages[0].meta, Script::k_cut).isEmpty() && Script::valueOf(d.pages[1].meta, Script::k_cut).isEmpty());
    const Script::Document once = d;
    cutIntoPages(d, rules);
    EXPECT_EQ(d, once);
    EXPECT_EQ(templatesFor(d, "Chapter").mid(2), (QStringList{"Chapter/Chapter_003.psd", "Chapter/Chapter_004.psd"}));
    EXPECT_EQ(staysOf(d), (QList<bool>{true, true, false, false}));
    EXPECT_FALSE(cutReach(d, 0) || cutReach(d, 1)) << "their ends are the pictures'";

    move(d, 0, {0, -3}, false);
    EXPECT_NEAR(layOut(d)[0].rect.top(), 11.2, k_near) << "not over the picture of a page";
    removeCuts(d);
    EXPECT_EQ(pagesOf(d).size(), 4);
    EXPECT_NEAR(layOut(d)[0].rect.top(), 11.2, k_near);

    // A panel is added after the pages drawn, never on one.
    Script::Document begun;
    begun.pages = {drawnPage("a", 6.4), drawnPage("b", 4.8)};
    EXPECT_EQ(addPanel(begun, -1), (std::pair{2, 0}));
    EXPECT_EQ(addPanel(begun, -1), (std::pair{2, 1})) << "on the page begun";
    EXPECT_FALSE(layOut(begun)[0].fixed);
    begun.pages[1].texts.append(Script::Text{{}, {}, true});   // it had been planned
    EXPECT_EQ(addPanel(begun, 0), (std::pair{2, 0}));
    begun.pages[0].texts.append(Script::Text{{}, {}, true});
    EXPECT_EQ(addPanel(begun, 0), (std::pair{1, 0})) << "between two that are drawn, on a page of its own";
    EXPECT_EQ(begun.pages.size(), 4);

    d.pages[0].drawn.reset();   // its picture cannot be read: it takes no room
    EXPECT_EQ(pagesOf(d).size(), 3);
    EXPECT_NEAR(layOut(d)[0].rect.top(), 4.8, k_near);
}

/**
 * \brief A page drawn in the middle of planned ones stands where the page before it ends, and keeps to it: those after it follow
 *        its picture, also when that is not as tall as the page was planned. Its frames are fixed.
 */
TEST(Cutting, APageDrawnAmongPlannedOnesIsAsTallAsItsPicture)
{
    Script::Document d = column(3, 130, 60);
    PageRules        rules;
    rules.target = 1600 * 19 / 10;   // a panel to a page
    rules.endGap = 0;
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    ASSERT_EQ(d.pages.size(), 3);
    const QList<Page>   planned = pagesOf(d);
    const QList<Placed> before  = layOut(d);
    Script::setValue(d.pages[1].meta, Script::k_pageId, QStringLiteral("b"), 0);
    d.pages[1].drawn = *planned[1].bottom - *planned[1].top;
    for (int p = 0; p < 3; ++p)
        EXPECT_NEAR(layOut(d)[p].rect.top(), before[p].rect.top(), k_near) << "drawn as it was planned, nothing moves";
    EXPECT_TRUE(!layOut(d)[0].fixed && layOut(d)[1].fixed && !layOut(d)[2].fixed);

    *d.pages[1].drawn += 1.0;
    EXPECT_NEAR(layOut(d)[1].rect.top(), before[1].rect.top(), k_near);
    EXPECT_NEAR(layOut(d)[2].rect.top(), before[2].rect.top() + 1.0, k_near);
    const Script::Document was = d;
    const Cut c = cutIntoPages(d, rules);
    ASSERT_TRUE(c.done());
    EXPECT_NEAR(c.heights[1], *was.pages[1].drawn * 1600, 1.0);
    EXPECT_EQ(d.pages[1].meta, was.pages[1].meta);

    // One with no panels, after a page planned: that page made taller alone does not move it.
    d.pages.insert(1, drawnPage("x", 2.0));
    const double top = *pagesOf(d)[1].top;
    resize(d, 0, Qt::BottomEdge, {0, 0.05}, true);
    EXPECT_NEAR(*pagesOf(d)[1].top, top, 2 * k_near);
    resize(d, 0, Qt::BottomEdge, {0, 0.05}, false);
    EXPECT_NEAR(*pagesOf(d)[1].top, top + 0.05, 2 * k_near);
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    EXPECT_EQ(heights(d)[1], 3200);
    EXPECT_EQ(heights(d).size(), 4);

    // And after one that is not cut yet: a gap below its panels.
    Script::Document uncut = column(1, 130, 30);
    uncut.pages.append(drawnPage("y", 2.0));
    EXPECT_NEAR(*pagesOf(uncut)[1].top, 1.6 + Frame{}.gap, k_near);
    ASSERT_TRUE(cutIntoPages(uncut, rules).done());
    EXPECT_NEAR(*pagesOf(uncut)[1].top, *pagesOf(uncut)[0].bottom, k_near);
}

/**
 * \brief A cut is moved within the gap it is in, giving to one page what it takes from the other; taken away, the pages
 *        have no height and the panels stand as their author laid them.
 */
TEST(Cutting, TheChapterKeepsThePageItIsDrawnOn)
{
    const Shape      usual{1600, 5120, 300, 300, 300, 300, 300};
    Script::Document d = script("<panel/>");
    EXPECT_EQ(shapeOf(d, usual), usual) << "until it is changed, the project's";

    const Shape own{1400, 9000, 100, 200, 0, 50, 350};
    setShape(d, own, usual);
    const auto read = Script::read(Script::write(d));
    EXPECT_EQ(read.document, d);
    EXPECT_TRUE(read.problems.isEmpty());
    EXPECT_EQ(shapeOf(read.document, usual), own);
    EXPECT_EQ(shapeOf(read.document, Shape{}), own) << "whatever the project's is";
    setShape(d, usual, usual);
    EXPECT_EQ(d, script("<panel/>")) << "the project's own is not written";

    const auto odd = Script::read(R"(<script page-size="1600 by 7680" page-margins="1 2 3" page-dpi="0"><page/></script>)");
    EXPECT_EQ(odd.problems.size(), 3);
    EXPECT_EQ(shapeOf(odd.document, usual), usual);

    // Profiles as wide and with the same margins are its sizes, whatever their resolution.
    const QList<Canvas> canvases{{"a", {1600, 7680, 300, 300, 300, 300, 72}}, {"b", {1600, 7680, 200, 300, 300, 300, 300}}, {"c", {800, 5120}}};
    const Drawing       drawing = drawingOn(usual, canvases);
    ASSERT_EQ(drawing.sizes.size(), 1);
    EXPECT_EQ(drawing.sizes[0].name, "a");
    EXPECT_EQ(drawing.sizes[0].height, 7680);
}

TEST(Cutting, ACutIsMovedWithinItsGap)
{
    Script::Document d = column(6, 130, 30);
    ASSERT_TRUE(cutIntoPages(d, PageRules{}).done());
    ASSERT_EQ(d.pages.size(), 2);
    const auto reach = cutReach(d, 0);
    ASSERT_TRUE(reach);
    EXPECT_NEAR(reach->second - reach->first, layOut(d)[3].frame.gap, 3 * k_near) << "the whole gap";
    const int before = heights(d)[0] + heights(d)[1];
    moveCut(d, 0, reach->second / 2);
    EXPECT_GT(heights(d)[0], 7680);
    EXPECT_NEAR(heights(d)[0] + heights(d)[1], before, 1);
    moveCut(d, 0, 9.0);
    EXPECT_TRUE(cutsBetweenPanels(d));
    EXPECT_NEAR(*pagesOf(d)[0].bottom, layOut(d)[3].rect.top(), 2 * k_near) << "no further than the next panel";
    removeCuts(d);
    EXPECT_EQ(heights(d), (QList<int>{-1, -1}));
    EXPECT_EQ(tops(d), tops(column(6, 130, 30)));
    EXPECT_FALSE(cutReach(d, 0));
}

/**
 * \brief A cut begins from the gaps the author gave, however often it is made: cut again, nothing changes, and with the cuts
 *        taken away the gaps are the author's. A gap the author changes meanwhile is the author's from then on.
 */
TEST(Cutting, CutAgainNothingChanges)
{
    const auto gaps = [](const Script::Document& d) {
        QStringList out;
        for (const Placed& p : layOut(d))
            out << Script::measured(p.frame.gap);
        return out;
    };
    const Script::Document laid = script(R"(<panel height="70%"/><panel gap="25%" height="155%"/><panel gap="40%" height="60%"/>
        <panel gap="20%" height="210%"/><panel gap="35%" height="95%"/><panel gap="30%" height="90%"/><panel gap="45%" height="120%"/>
        <panel gap="25%" height="180%"/><panel gap="30%" height="75%"/><panel gap="35%" height="140%"/>)");
    PageRules rules;
    rules.sizes = {7680, 5120};
    Script::Document d = laid;
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    ASSERT_NE(gaps(d), gaps(laid)) << "a cut that changes gaps, or this shows nothing";
    const Script::Document once = d;
    EXPECT_EQ(Script::read(Script::write(d)).document, d);
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    EXPECT_EQ(d, once);
    removeCuts(d);
    EXPECT_EQ(gaps(d), gaps(laid));
    EXPECT_FALSE(Script::write(d).contains("own-gap"));

    // Moved by the author, a panel keeps its new gap; the others are given theirs back.
    d = once;
    move(d, 4, {0.0, 0.1}, false);
    const QString moved = gaps(d)[4];
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    removeCuts(d);
    QStringList want = gaps(laid);
    want[4]          = moved;
    EXPECT_EQ(gaps(d), want);

    // Around a page that is drawn: it stays as tall as its drawing, its panels where they are on it.
    d = once;
    ASSERT_GE(d.pages.size(), 3);
    Script::setValue(d.pages[1].meta, Script::k_pageId, QStringLiteral("a"), 0);
    const auto onPage = [](const Script::Document& s, int box) {
        const Page page = pagesOf(s)[box];
        QList<int> out{*page.height(1600)};
        for (int p = page.first; p <= page.last; ++p)
            out << int(std::lround((layOut(s)[p].rect.top() - *page.top) * 1600));
        return out;
    };
    const QList<int> drawn = onPage(d, 1);
    rules.sizes            = {4000};   // the pages around it come out otherwise
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    int box = 0;
    while (!isDrawn(d.pages[box]))
        ++box;
    const QList<int> after = onPage(d, box);
    ASSERT_EQ(after.size(), drawn.size());
    for (int i = 0; i < after.size(); ++i)
        EXPECT_NEAR(after[i], drawn[i], 1) << i;
    const Script::Document around = d;
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    EXPECT_EQ(d, around);
}

/**
 * \brief A text is said in the frame of the panel above it, told in fractions of the page that is cut; one said in no panel,
 *        or on a page with no cut, has none.
 */
TEST(Cutting, ATextHasItsPanelsPlaceOnThePage)
{
    Script::Document d = script(R"(<text>before</text><panel gap="50%" left="10%" width="60%" height="100%"/><text>a</text>
        <panel gap="50%" left="60%" width="60%" height="100%"/><text>b</text><text>c</text>)");
    EXPECT_TRUE(frameOnPage(d, 0, 2).isNull()) << "not cut";
    Script::setValue(d.pages[0].meta, Script::k_cut, QStringLiteral("100%"), 0);   // four widths tall
    const auto expectFrame = [&](int text, const QRectF& want) {
        const QRectF is = frameOnPage(d, 0, text);
        EXPECT_NEAR(is.left(), want.left(), k_near) << text;
        EXPECT_NEAR(is.top(), want.top(), k_near) << text;
        EXPECT_NEAR(is.width(), want.width(), k_near) << text;
        EXPECT_NEAR(is.height(), want.height(), k_near) << text;
    };
    expectFrame(2, {0.1, 0.125, 0.6, 0.25});
    expectFrame(4, {0.6, 0.5, 0.4, 0.25});   // what of it is on the strip
    expectFrame(5, {0.6, 0.5, 0.4, 0.25});
    EXPECT_TRUE(frameOnPage(d, 0, 0).isNull());
}

namespace {

//! A chapter of @p pages pages of one panel each, cut: 1600 x 2560 each.
Script::Document chapter(int pages)
{
    Script::Document d;
    for (int p = 0; p < pages; ++p)
        // From the second page on, half of the gap is the page's above.
        d.pages += script(p == 0 ? R"(<panel gap="30%" height="100%">A</panel><text speaker="Mara">Hello?</text>)"
                                 : R"(<panel gap="60%" height="100%">A</panel><text speaker="Mara">Hello?</text>)").pages;
    for (Script::Page& page : d.pages)
        Script::setValue(page.meta, Script::k_cut, QStringLiteral("30%"), 0);
    return d;
}

}  // namespace

/**
 * \brief A page made for drawing keeps its file and its cut when the chapter is cut again, until its cut is taken away; its
 *        file then goes with the page in its place, and one with no page left for it is let go. A path that leads out of
 *        the folder is none.
 */
TEST(PageFiles, APageWithAFileKeepsItsCut)
{
    Script::Document d = chapter(3);
    setTemplate(d.pages[1], QStringLiteral("C/C_002.psd"));
    PageRules rules;   // one page would hold all three
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    ASSERT_EQ(d.pages.size(), 3);
    EXPECT_EQ(templateOf(d.pages[1]), "C/C_002.psd");
    EXPECT_EQ(pagesOf(d)[1].height(rules.width), 2560);

    setTemplate(d.pages[0], QStringLiteral("C/C_001.psd"));
    removeCuts(d);
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    ASSERT_EQ(d.pages.size(), 1);
    EXPECT_EQ(templateOf(d.pages[0]), "C/C_001.psd");
    EXPECT_EQ(Script::write(d).count("template="), 1) << "the other two pages' files are let go";

    // A drawn page is as tall as its drawing: its cut is not taken away.
    d = chapter(3);
    Script::setValue(d.pages[0].meta, Script::k_pageId, QStringLiteral("a"), 0);
    removeCuts(d);
    EXPECT_EQ(pagesOf(d)[0].height(rules.width), 2560);
    EXPECT_FALSE(pagesOf(d)[1].bottom);
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    EXPECT_EQ(pagesOf(d)[0].height(rules.width), 2560);

    // Nor is the cut right above it, its top. With no top of its own a page is free, its file or not.
    d = chapter(4);
    Script::setValue(d.pages[2].meta, Script::k_pageId, QStringLiteral("a"), 0);
    setTemplate(d.pages[1], QStringLiteral("C/C_002.psd"));
    removeCuts(d);
    EXPECT_FALSE(pagesOf(d)[0].bottom);
    EXPECT_TRUE(pagesOf(d)[1].bottom);
    EXPECT_EQ(pagesOf(d)[2].height(rules.width), 2560);
    EXPECT_FALSE(pagesOf(d)[3].bottom);
    EXPECT_EQ(staysOf(d), (QList<bool>{false, false, true, false}));
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    ASSERT_EQ(d.pages.size(), 3) << "the two above on one page";
    EXPECT_TRUE(isDrawn(d.pages[1]));
    EXPECT_EQ(pagesOf(d)[1].height(rules.width), 2560);
    // Neither line of it can be dragged.
    EXPECT_FALSE(cutReach(d, 0));
    EXPECT_FALSE(cutReach(d, 1));
    EXPECT_TRUE(cutReach(d, 2));

    for (const char* out : {"../C_001.psd", "/C_001.psd", "D:/C_001.psd", "a/../../C_001.psd", "C_001.exe"}) {
        setTemplate(d.pages[0], QString::fromLatin1(out));
        EXPECT_TRUE(templateOf(d.pages[0]).isEmpty()) << out;
    }
}

/**
 * \brief Files are numbered on from the page before; a page put in between two that have theirs takes a letter, and no two
 *        pages one name.
 */
TEST(PageFiles, AFileKeepsItsNameWhenAPageIsPutIn)
{
    Script::Document  d   = chapter(3);
    const QStringList all = templatesFor(d, QStringLiteral("C"));
    EXPECT_EQ(all, (QStringList{"C/C_001.psd", "C/C_002.psd", "C/C_003.psd"}));
    for (int p = 0; p < 3; ++p)
        setTemplate(d.pages[p], all[p]);

    for (const Script::Page& page : chapter(2).pages)
        d.pages.insert(2, page);
    d.pages += chapter(1).pages;
    d.pages.prepend(chapter(1).pages.first());
    EXPECT_EQ(templatesFor(d, QStringLiteral("C")),
              (QStringList{"C/C_000b.psd", all[0], all[1], "C/C_002b.psd", "C/C_002c.psd", all[2], "C/C_004.psd"}));

    Script::Document turned = chapter(3);   // the pages with files in another order than their numbers
    setTemplate(turned.pages[0], all[1]);
    setTemplate(turned.pages[1], all[0]);
    EXPECT_EQ(templatesFor(turned, QStringLiteral("C")), (QStringList{all[1], all[0], "C/C_001b.psd"}));
    setTemplate(turned.pages[0], QStringLiteral("Old name/Old name_007 (2).psd"));
    setTemplate(turned.pages[1], {});
    EXPECT_EQ(templatesFor(turned, QStringLiteral("C")).at(1), "C/C_008.psd") << "a renamed chapter's numbers go on";
}

/**
 * \brief A file tells what changed since it was made: the canvas, the number of panels, or which panels. A panel added on
 *        an earlier page changes nothing on this one. What is known of it is kept in its folder.
 */
TEST(PageFiles, AFileSaysWhatChangedSinceItWasMade)
{
    constexpr int     width  = 1600;
    Script::Document  d      = chapter(2);
    const QString     canvas = QStringLiteral("cw=2200");
    const auto        second = [&](const Script::Document& now) { return contentsOf(now, pagesOf(now).last(), width, canvas); };
    const QJsonObject made   = second(d);

    const QTemporaryDir folder;
    EXPECT_TRUE(readRecords(folder.path()).isEmpty());
    ASSERT_TRUE(writeRecords(folder.path(), {{QStringLiteral("C_002.psd"), {QStringLiteral("uid"), QStringLiteral("ab"), made}}}));
    const Record kept = readRecords(folder.path()).value(QStringLiteral("C_002.psd"));
    EXPECT_EQ(kept.project, "uid");
    EXPECT_EQ(kept.sha256, "ab");
    EXPECT_FALSE(changesOf(kept.contents, second(d)).any());

    Script::Document earlier = d;
    addPanel(earlier, 0);
    EXPECT_FALSE(changesOf(made, second(earlier)).any());

    Script::Document now = d;
    now.pages[1].texts[1].text = QStringLiteral("Who is there?");
    EXPECT_FALSE(changesOf(made, second(now)).any()) << "its words are not on the file";
    now                  = d;
    now.pages[1].texts[0].text = QStringLiteral("B");
    EXPECT_EQ(changesOf(made, second(now)).panels, QList<int>{0}) << "what it shows";
    now         = d;
    Frame frame = layOut(now)[1].frame;
    frame.left += 0.01;
    setFrame(now, 1, frame);
    EXPECT_EQ(changesOf(made, second(now)).panels, QList<int>{0}) << "its place";
    now = d;
    addPanel(now, 1);
    EXPECT_TRUE(changesOf(made, second(now)).count);

    // Its scene: another view of it is the panel's, the file changed is the file's.
    QString    bytes  = QStringLiteral("ab");
    const auto shows  = [&](const Script::Document& doc) { return contentsOf(doc, pagesOf(doc).last(), width, canvas, [&](const QString&) { return bytes; }); };
    Script::Document staged = d;
    setScene(staged, 1, QStringLiteral("a.glb"));
    EXPECT_EQ(changesOf(made, shows(staged)).views, QList<int>{0}) << "it has one now";
    const QJsonObject seen = shows(staged);
    EXPECT_FALSE(changesOf(seen, shows(staged)).any());
    now = staged;
    Script::setValue(now.pages[1].texts[0].scene.meta, Script::k_yaw, QStringLiteral("10"), 1);
    EXPECT_EQ(changesOf(seen, shows(now)).views, QList<int>{0});
    EXPECT_TRUE(changesOf(seen, shows(now)).panels.isEmpty());
    now = staged;
    setArea(now.pages[1].texts[0], {0.1, 0.0, 0.9, 1.0});
    EXPECT_EQ(changesOf(seen, shows(now)).views, QList<int>{0}) << "where it lies behind the frame";
    bytes = QStringLiteral("cd");
    EXPECT_EQ(changesOf(seen, shows(staged)).scenes, QStringList{QStringLiteral("a.glb")});
    EXPECT_TRUE(changesOf(seen, shows(staged)).views.isEmpty());
    EXPECT_TRUE(changesOf(made, contentsOf(d, pagesOf(d).last(), width, QStringLiteral("cw=2000"))).canvas);

    // The colours: the guide's on every page, the characters' on one with a scene, the background its panel's.
    now = d;
    setPerson(now, {"Mara", "#c02020"});
    EXPECT_FALSE(changesOf(made, second(now)).any()) << "no scene, nobody on it";
    now = staged;
    setPerson(now, {"Mara", "#c02020"});
    bytes = QStringLiteral("ab");
    EXPECT_TRUE(changesOf(seen, shows(now)).colours);
    now = d;
    setGuideColours(now, "#1f6fc4", Qt::black);
    EXPECT_TRUE(changesOf(made, second(now)).colours);
    EXPECT_FALSE(changesOf(made, second(now)).frames);
    now = d;
    setBackground(now.pages[1].texts[0], "#dfe8f0");
    EXPECT_EQ(changesOf(made, second(now)).panels, QList<int>{0});
}

/**
 * \brief The guide is as large as the page's canvas and transparent but for the panels, each where it stands on the page. Their
 *        words are not on it.
 */
TEST(PageFiles, TheGuideShowsThePagesPanelsWhereTheyStand)
{
    const Script::Document d = chapter(2);
    const Shape            shape;
    const QImage           guide = guideOf(d, pagesOf(d)[1], shape, QFont());
    Script::Document       silent = d;
    ASSERT_FALSE(silent.pages[1].texts[1].text.isEmpty());
    silent.pages[1].texts[1].text.clear();
    EXPECT_EQ(guide, guideOf(silent, pagesOf(silent)[1], shape, QFont()));
    ASSERT_EQ(guide.size(), QSize(1600 + 600, 2560 + 600));
    ASSERT_EQ(guide.format(), QImage::Format_RGBA8888);
    const auto alpha = [&](int x, int y) { return qAlpha(guide.pixel(x, y)); };
    const int  left = 300 + 80, top = 300 + 480;   // 5 % and 30 % of 1600, inside the margins
    EXPECT_GT(alpha(left + 700, top), 0) << "its upper edge";
    EXPECT_GT(alpha(left, top + 1500), 0) << "its left edge";
    EXPECT_EQ(alpha(left + 700, top + 1200), 0) << "nothing inside";
    EXPECT_EQ(alpha(left + 700, top - 100), 0);
    EXPECT_EQ(guide.pixel(left + 700, top), qRgb(0, 0, 0)) << "black, until another colour is chosen";
    setGuideColours(silent, "#1f6fc4", Qt::black);
    EXPECT_EQ(guideOf(silent, pagesOf(silent)[1], shape, QFont()).pixel(left + 700, top), qRgb(0x1f, 0x6f, 0xc4));
}

/**
 * \brief What is under another frame is not on the guide, and a file made before the frames were put the other way is
 *        outdated by it; that alone is no reason to cut anew.
 */
TEST(PageFiles, TheGuideLeavesOutWhatIsUnderAnotherFrame)
{
    Script::Document d = script(R"(<panel gap="10%" left="10%" width="60%" height="100%"/><panel gap="-50%" left="40%" width="50%" height="100%"/>)");
    Script::setValue(d.pages[0].meta, Script::k_cut, QStringLiteral("10%"), 0);
    const Shape shape;
    const auto  inked = [&](int across, int down) {   // near there, in per cent of the strip
        const QImage guide = guideOf(d, pagesOf(d)[0], shape, QFont());
        return qAlpha(guide.pixel(300 + across * 16, 300 + down * 16)) > 0;
    };
    EXPECT_FALSE(inked(70, 80)) << "the first one's right side, under the second";
    EXPECT_TRUE(inked(70, 40)) << "and above it";
    EXPECT_TRUE(inked(40, 80)) << "the second one's left side, over the first";
    const auto holds = [&] { return contentsOf(d, pagesOf(d)[0], shape.width, {}); };
    const QJsonObject was = holds();
    restack(d, 1, false, true);
    EXPECT_TRUE(inked(70, 80));
    EXPECT_FALSE(inked(40, 80));
    EXPECT_TRUE(inked(40, 130)) << "below the first";
    EXPECT_TRUE(changesOf(was, holds()).any());
    EXPECT_FALSE(changesOf(was, holds()).frames);
}

/**
 * \brief Cut again from a page on, that page and those after it are cut anew though they have files, those before with a file
 *        stay, and so does a drawn one. The files the cut leaves behind are told, one with no page left for it among them.
 */
TEST(PageFiles, ACutFromAPageOnLeavesThePSDsBefore)
{
    PageRules        rules;   // one page would hold three
    Script::Document made = chapter(5);
    for (int p = 0; p < 5; ++p)
        setTemplate(made.pages[p], QStringLiteral("C/C_00%1.psd").arg(p + 1));
    Script::Document d = made;
    ASSERT_TRUE(cutIntoPages(d, rules).done());
    EXPECT_EQ(d, made) << "all have files";
    EXPECT_TRUE(filesUnlike(made, d, rules.width).isEmpty());

    ASSERT_TRUE(cutIntoPages(d, rules, 2).done());
    ASSERT_EQ(d.pages.size(), 3);
    EXPECT_EQ(d.pages[0], made.pages[0]);
    EXPECT_EQ(d.pages[1], made.pages[1]);
    EXPECT_EQ(templateOf(d.pages[2]), "C/C_003.psd");
    EXPECT_EQ(filesUnlike(made, d, rules.width), (QList<int>{2, 3, 4}));
    EXPECT_EQ(pagesUnlike(made, d, rules.width), (QList<int>{2, 3, 4}));
    const Script::Document once = d;
    ASSERT_TRUE(cutIntoPages(d, rules, 2).done());
    EXPECT_EQ(d, once);

    d = made;
    Script::setValue(d.pages[3].meta, Script::k_pageId, QStringLiteral("a"), 0);
    const Script::Document drawn = d;
    ASSERT_TRUE(cutIntoPages(d, rules, 1).done());
    ASSERT_EQ(d.pages.size(), 4);
    EXPECT_TRUE(isDrawn(d.pages[2]));
    EXPECT_EQ(pagesOf(d)[2].height(rules.width), 2560);
    EXPECT_FALSE(filesUnlike(drawn, d, rules.width).contains(3)) << "a drawn page needs its file no more";
}

/**
 * \brief A panel moved up over the line above it is found, whatever its page has, and cut again the line goes between panels.
 *        What a page's file shows says whether frames changed, or only words.
 */
TEST(PageFiles, ALineThroughAPanelIsFound)
{
    Script::Document d = chapter(3);
    for (int p = 0; p < 3; ++p)
        EXPECT_EQ(panelAcross(d, p), -1);
    EXPECT_EQ(panelAcross(d, -1), -1);
    setTemplate(d.pages[0], QStringLiteral("C/C_001.psd"));
    setTemplate(d.pages[1], QStringLiteral("C/C_002.psd"));
    const auto shown = [&d] { return contentsOf(d, pagesOf(d)[1], 1600, {}); };
    const auto was   = shown();
    d.pages[1].texts[0].text = QStringLiteral("B");
    EXPECT_FALSE(changesOf(was, shown()).frames);
    EXPECT_TRUE(changesOf(was, shown()).any());

    move(d, 1, {0.0, -0.5}, false);
    EXPECT_EQ(panelAcross(d, 0), 1);
    EXPECT_EQ(panelAcross(d, 1), -1);
    EXPECT_TRUE(changesOf(was, shown()).frames);
    ASSERT_TRUE(cutIntoPages(d, PageRules{}, 0).done());
    for (int p = 0; p < pagesOf(d).size(); ++p)
        EXPECT_EQ(panelAcross(d, p), -1) << p;
}

/**
 * \brief A canvas of a storyboard's width and margins is left over once no page has its height, drawn or to be drawn, nor is it
 *        the height aimed at. One no storyboard is drawn on is not the storyboard's to judge.
 */
TEST(PageFiles, ACanvasNoPageHasAnyMoreIsLeftOver)
{
    Shape canvas;
    canvas.height = 5000;
    canvas.dpi    = 72;   // of no matter to a page
    const QList<Chapter> chapters{{Shape{}, {4000, 6000}}};
    EXPECT_TRUE(isLeftOver(canvas, chapters, {}));
    EXPECT_FALSE(isLeftOver(canvas, {}, {}));
    EXPECT_FALSE(isLeftOver(canvas, chapters + QList<Chapter>{{Shape{}, {5000}}}, {})) << "another chapter's page";
    EXPECT_FALSE(isLeftOver(canvas, chapters, {QSize(2200, 5600)})) << "a page drawn on it";
    EXPECT_TRUE(isLeftOver(canvas, chapters, {QSize(1600, 5000)}));
    canvas.height = Shape{}.height;
    EXPECT_FALSE(isLeftOver(canvas, chapters, {})) << "aimed at";
    canvas.height = 5000;
    canvas.left   = 0;
    EXPECT_FALSE(isLeftOver(canvas, chapters, {})) << "other margins";
}

/**
 * \brief Pages drawn are compared with the storyboard's by number and height: more of them, or one as tall as no page, is
 *        told; fewer, or a page the storyboard never had, is not.
 */
TEST(PageFiles, PagesUnlikeTheStoryboardAreFound)
{
    const Shape      shape;
    const double     right = 2560.0 / 1600, wrong = 3160.0 / 2200;   // wrong: with its margins, as no profile takes them off
    Script::Document d = chapter(2);
    EXPECT_FALSE(misfitsOf(d, shape, {{"a", right}}).any()) << "drawn a page at a time";
    EXPECT_EQ(misfitsOf(d, shape, {{"a", right}, {"b", wrong}}).heights, QList<int>{1});
    d.pages += Script::Page{};   // as the script follows a strip with a page more
    Script::setValue(d.pages.last().meta, Script::k_pageId, QStringLiteral("c"), 0);
    EXPECT_EQ(misfitsOf(d, shape, {{"a", right}, {"b", right}, {"c", right}}).tooMany, 1);
    Script::Document begun = chapter(2);   // after two pages drawn without a storyboard
    begun.pages.prepend(drawnPage("z", 2.0));
    begun.pages.prepend(drawnPage("y", 2.0));
    EXPECT_FALSE(misfitsOf(begun, shape, {{"y", wrong}, {"z", wrong}, {"a", right}}).any());
    d.pages.last().texts.append(Script::Text{{}, QStringLiteral("drawn without a storyboard")});
    EXPECT_FALSE(misfitsOf(d, shape, {{"a", right}, {"b", right}, {"c", wrong}}).any());
    removeCuts(d);
    EXPECT_FALSE(misfitsOf(d, shape, {{"a", wrong}}).any()) << "not cut yet";
}
