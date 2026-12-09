// Two sides of a diff scrolled together page by page.

#include <gtest/gtest.h>

#include "scrollsync.hpp"

using namespace Diff;

/**
 * \brief Pages level at their tops; within a pair both sides move together until the shorter page ends, then it
 *        waits; between and past pairs they move together; a pair out of order is left out. *Next* and *Previous*
 *        stop at each difference, either side's, where the left side stands for it.
 */
TEST(DiffView, TwoSidesScrollTogetherPageByPage)
{
    // A left page of 100 beside a right page of 300, then a left page of 400 beside a right page of 50.
    const QList<Anchor> anchors = anchorsOf({{0, 100, 0, 300}, {120, 400, 320, 50}});
    EXPECT_EQ(anchors, (QList<Anchor>{{0, 0}, {100, 100}, {100, 300}, {120, 320}, {170, 370}, {520, 370}}))
        << "level at the tops, together to the shorter page's end, then level at both ends";

    EXPECT_EQ(levelWith(anchors, 50, true), 50) << "within a pair, both have height left: together";
    EXPECT_EQ(levelWith(anchors, 150, false), 100) << "the left page ended: it waits at its end";
    EXPECT_EQ(levelWith(anchors, 100, true), 100) << "from the side that waits: where its wait begins";
    EXPECT_EQ(levelWith(anchors, 110, true), 310) << "between pages: together";
    EXPECT_EQ(levelWith(anchors, 145, true), 345) << "within the second pair, both have height left: together";
    EXPECT_EQ(levelWith(anchors, 300, true), 370) << "the right page ended: it waits";
    EXPECT_EQ(levelWith(anchors, 370, false), 170) << "from the side that waits: where its wait begins";
    EXPECT_EQ(levelWith(anchors, 600, true), 450) << "past the last pair: together";
    EXPECT_EQ(levelWith({}, 42, true), 42);

    EXPECT_EQ(anchorsOf({{0, 10, 100, 10}, {50, 10, 20, 10}}), (QList<Anchor>{{0, 100}, {10, 110}}))
        << "a pair that would scroll the right side backwards is left out";

    // Next and previous difference, on the left side's heights.
    const QList<int> stops = stopsOnLeft(anchors, {{true, 300}, {false, 345}, {false, 50}, {true, 50}});
    EXPECT_EQ(stops, (QList<int>{50, 145, 300})) << "a right stop at the left height level with it; once, in order";
    EXPECT_EQ(nextStop(stops, 50, true), 145) << "below, not where it stands";
    EXPECT_EQ(nextStop(stops, 50, false), -1) << "nothing above";
    EXPECT_EQ(nextStop(stops, 200, false), 145);
    EXPECT_EQ(nextStop(stops, 300, true), -1) << "nothing below";
}
