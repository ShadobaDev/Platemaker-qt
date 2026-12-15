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

    // The difference gone to, shown as its owner says.
    int              shown = -1;
    const QList<Stop> said{{true, 300, [&shown] { shown = 0; }},
                           {false, 345, [&shown] { shown = 1; }},
                           {true, 320, [&shown] { shown = 2; }}};
    const Stop* at = stopAt(anchors, said, 320);
    ASSERT_NE(at, nullptr);
    at->reached();
    EXPECT_EQ(shown, 1) << "a right stop, at the left height level with it; of two level, the first";
    EXPECT_EQ(stopAt(anchors, said, 300), &said[0]);
    EXPECT_EQ(stopAt(anchors, said, 301), nullptr) << "no stop there";

    // Only a difference out of view is scrolled to: a view 400 tall at 100, 8 inside its top, its bottom quarter out.
    constexpr int    top = 100, height = 400, margin = 8;
    constexpr double low = 0.25;
    EXPECT_TRUE(inView(108, top, height, margin, low)) << "just inside the top";
    EXPECT_FALSE(inView(107, top, height, margin, low)) << "at the very edge";
    EXPECT_TRUE(inView(400, top, height, margin, low)) << "the last height above the bottom quarter";
    EXPECT_FALSE(inView(401, top, height, margin, low)) << "in the bottom quarter: cut off";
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

/**
 * \brief The difference map shows the taller side whole and the other at the same scale; a press on it goes back to
 *        the height it shows.
 */
TEST(DiffView, TheMapShowsBothSidesAtOneScale)
{
    constexpr int tallest = 4000, length = 400;   // a side ten times the map
    EXPECT_EQ(toMap(0, tallest, length), 0);
    EXPECT_EQ(toMap(tallest, tallest, length), length) << "the taller side whole";
    EXPECT_EQ(toMap(2000, tallest, length), 200) << "the shorter side, half as tall, ends halfway";
    EXPECT_EQ(fromMap(toMap(1230, tallest, length), tallest, length), 1230) << "back where it was";
    EXPECT_EQ(toMap(100, 0, length), 0) << "nothing laid out yet";
    EXPECT_EQ(fromMap(100, tallest, 0), 0) << "a map not laid out yet";
}

TEST(DiffView, ADragNearAnEdgeScrollsFasterTheNearer)
{
    constexpr int height = 500, edge = 50, fastest = 20;
    EXPECT_EQ(edgeScroll(250, height, edge, fastest), 0) << "in the middle, still";
    EXPECT_EQ(edgeScroll(edge, height, edge, fastest), 0) << "the zone's own border, still";
    EXPECT_EQ(edgeScroll(25, height, edge, fastest), -10) << "halfway into the top zone, half speed up";
    EXPECT_EQ(edgeScroll(0, height, edge, fastest), -fastest);
    EXPECT_EQ(edgeScroll(-30, height, edge, fastest), -fastest) << "past the edge, no faster";
    EXPECT_EQ(edgeScroll(475, height, edge, fastest), 10) << "halfway into the bottom zone, half speed down";
    EXPECT_EQ(edgeScroll(height + 30, height, edge, fastest), fastest);
    EXPECT_EQ(edgeScroll(10, height, 0, fastest), 0) << "no zone";
}
