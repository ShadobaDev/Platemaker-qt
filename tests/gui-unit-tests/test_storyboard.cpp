// The chapter's storyboard: a frame on the strip for each panel of the script.

#include <gtest/gtest.h>

#include "storyboard.hpp"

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
