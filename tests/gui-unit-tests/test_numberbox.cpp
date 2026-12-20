// A number box's bar as numbers: the value at a place on it, and how full it is at a value.

#include <gtest/gtest.h>

#include "barvalue.hpp"

using NumberBox::barFraction;
using NumberBox::barValue;

namespace {
constexpr double k_tolerance = 1e-9;   // a value or fraction compared to what it should be
}

TEST(NumberBoxBar, TheEndsOfTheBarAreItsEnds)
{
    EXPECT_NEAR(barValue(0.0, 2.0, 40.0, 1.0), 2.0, k_tolerance);
    EXPECT_NEAR(barValue(1.0, 2.0, 40.0, 1.0), 40.0, k_tolerance);
}

TEST(NumberBoxBar, BeyondTheBarIsItsNearerEnd)
{
    EXPECT_NEAR(barValue(-0.5, 2.0, 40.0, 1.0), 2.0, k_tolerance);
    EXPECT_NEAR(barValue(1.7, 2.0, 40.0, 1.0), 40.0, k_tolerance);
    EXPECT_NEAR(barFraction(-10.0, 2.0, 40.0), 0.0, k_tolerance);
    EXPECT_NEAR(barFraction(400.0, 2.0, 40.0), 1.0, k_tolerance);
}

TEST(NumberBoxBar, AValueIsAWholeNumberOfStepsFromTheLowEnd)
{
    EXPECT_NEAR(barValue(0.26, 0.0, 10.0, 1.0), 3.0, k_tolerance);    // 2.6 → 3
    EXPECT_NEAR(barValue(0.5, 10.0, 400.0, 5.0), 205.0, k_tolerance);  // counted from 10, not from 0
    EXPECT_NEAR(barValue(0.33, 0.0, 1.0, 0.1), 0.3, k_tolerance);
}

TEST(NumberBoxBar, AStepThatDoesNotDivideTheRangeStopsAtTheHighEnd)
{
    EXPECT_NEAR(barValue(1.0, 0.0, 10.0, 4.0), 10.0, k_tolerance);    // 2.5 steps round to 12, past the end
    EXPECT_NEAR(barValue(0.99, 0.0, 10.0, 4.0), 8.0, k_tolerance);    // 2.475 steps round to 2
}

TEST(NumberBoxBar, TheValueAtAPlaceFillsTheBarToThatPlace)
{
    for (const double fraction : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const double value = barValue(fraction, -500.0, 1000.0, 1.0);
        EXPECT_NEAR(barFraction(value, -500.0, 1000.0), fraction, k_tolerance) << fraction;
    }
}

TEST(NumberBoxBar, AnEmptyRangeIsAnEmptyBar)
{
    EXPECT_NEAR(barFraction(5.0, 5.0, 5.0), 0.0, k_tolerance);
}
