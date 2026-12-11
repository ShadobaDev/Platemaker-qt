// Two sides of a diff scrolled together page by page.

#include <gtest/gtest.h>

#include "scrollsync.hpp"

using namespace Diff;

/**
 * \brief Pages level at their tops and at their ends; within a pair both sides move in proportion, the taller page
 *        faster, so neither side waits and neither jumps, whichever is scrolled; between and past pairs they move
 *        together; a pair out of order is left out. *Next* and *Previous* stop at each difference, either side's,
 *        where the left side stands for it.
 */
TEST(DiffView, TwoSidesScrollTogetherPageByPage)
{
    // A left page of 100 beside a right page of 300, then a left page of 400 beside a right page of 50.
    const QList<Anchor> anchors = anchorsOf({{0, 100, 0, 300}, {120, 400, 320, 50}});
    EXPECT_EQ(anchors, (QList<Anchor>{{0, 0}, {100, 300}, {120, 320}, {520, 370}}))
        << "level at the tops and at the ends, nothing between";

    EXPECT_EQ(levelWith(anchors, 50, true), 150) << "within a pair, in proportion: the taller right page faster";
    EXPECT_EQ(levelWith(anchors, 150, false), 50) << "and back: the shorter left page slower";
    EXPECT_EQ(levelWith(anchors, 110, true), 310) << "between pages: together";
    EXPECT_EQ(levelWith(anchors, 145, true), 323) << "within the second pair, the taller left page faster";
    EXPECT_EQ(levelWith(anchors, 345, false), 320) << "from the shorter side, the taller one goes on: no jump";
    EXPECT_EQ(levelWith(anchors, 370, false), 520) << "both ends level";
    EXPECT_EQ(levelWith(anchors, 600, true), 450) << "past the last pair: together";
    EXPECT_EQ(levelWith({}, 42, true), 42);
    EXPECT_EQ(anchorsOf({{0, 10, 100, 10}, {50, 10, 20, 10}}), (QList<Anchor>{{0, 100}, {10, 110}}))
        << "a pair that would scroll the right side backwards is left out";

    // Next and previous difference, on the left side's heights.
    const QList<int> stops = stopsOnLeft(anchors, {{true, 300}, {false, 345}, {false, 50}, {true, 50}});
    EXPECT_EQ(stops, (QList<int>{16, 50, 300, 320})) << "a right stop at the left height level with it; in order";
    EXPECT_EQ(nextStop(stops, 50, true), 300) << "below, not where it stands";
    EXPECT_EQ(nextStop(stops, 16, false), -1) << "nothing above";
    EXPECT_EQ(nextStop(stops, 200, false), 50);
    EXPECT_EQ(nextStop(stops, 320, true), -1) << "nothing below";
    EXPECT_EQ(stopsOnLeft(anchors, {{true, 50}, {true, 50}}), (QList<int>{50})) << "once each";
}

/**
 * \brief Boxes stacked down a page each stand level with what they stand for, unless that would overlap the box above,
 *        when they stand just below it, in their own order.
 */
TEST(DiffView, BoxesStandLevelWithWhatTheyStandFor)
{
    constexpr int start = 40;   // below a header
    constexpr int gap   = 6;
    // A box aimed above the start, one aimed far below, two side by side with it, one with no target.
    const QList<Level> boxes{{50, 10}, {50, 300}, {80, 320}, {60, 330}, {30, -1}};
    EXPECT_EQ(levelled(boxes, start, gap), (QList<int>{40, 300, 356, 442, 508}))
        << "no higher than the start; at its target; side by side, stacked below one another; with none, below";
    EXPECT_EQ(levelled({{10, 500}, {10, 100}}, 0, gap), (QList<int>{500, 516})) << "the order kept, never resorted";
    EXPECT_TRUE(levelled({}, start, gap).isEmpty());
}
