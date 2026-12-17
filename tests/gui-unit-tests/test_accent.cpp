// The system accent made to read on the dark chrome: each kind of accent, and the text it gets.

#include <gtest/gtest.h>

#include "accent.hpp"

namespace {

const QColor k_window(0x1e, 0x1e, 0x1e);   // the windows11 dark window, behind the accent's buttons
const QColor k_white(Qt::white);
const QColor k_black(Qt::black);

constexpr double k_tolerance = 1e-9;   // a ratio or luminance compared to its bound
constexpr int    k_hueTolerance = 2;   // degrees: HSL rounds to whole channels on the way back
constexpr double k_maxContrast  = 21.0;   // WCAG: white against black
constexpr double k_noContrast   = 1.0;    // WCAG: a colour against itself

} // namespace

TEST(Accent, AMediumAccentKeepsItsColourAndWhiteText)
{
    for (const QColor accent : {QColor(0xe8, 0x11, 0x23), QColor(0x00, 0x78, 0xd7)}) {   // red, the system blue
        EXPECT_EQ(Accent::readable(accent, k_window), accent) << accent.name().toStdString();
        EXPECT_EQ(Accent::textOn(accent), k_white) << accent.name().toStdString();
    }
}

TEST(Accent, ALightAccentKeepsItsColourAndGetsBlackText)
{
    const QColor cyan(0x00, 0xb7, 0xc3);
    EXPECT_EQ(Accent::readable(cyan, k_window), cyan);
    EXPECT_EQ(Accent::textOn(cyan), k_black);
}

TEST(Accent, ADarkAccentIsLiftedUntilItStandsOutAndKeepsItsHue)
{
    const QColor navy(0x00, 0x3e, 0x92);
    const QColor lifted = Accent::readable(navy, k_window);
    EXPECT_GE(Accent::contrast(lifted, k_window), Accent::kFillContrast - k_tolerance);
    EXPECT_NEAR(lifted.hslHue(), navy.hslHue(), k_hueTolerance);
    EXPECT_EQ(Accent::textOn(lifted), k_white);
}

TEST(Accent, AGlaringAccentIsDimmed)
{
    const QColor yellow(0xff, 0xb9, 0x00);
    const QColor dimmed = Accent::readable(yellow, k_window);
    EXPECT_LE(Accent::luminance(dimmed), Accent::kMaxLuminance + k_tolerance);
    EXPECT_GE(Accent::contrast(dimmed, k_window), Accent::kFillContrast - k_tolerance);
    EXPECT_EQ(Accent::textOn(dimmed), k_black);
}

TEST(Accent, ContrastIsWcags)
{
    EXPECT_NEAR(Accent::contrast(k_white, k_black), k_maxContrast, k_tolerance);
    EXPECT_NEAR(Accent::contrast(k_window, k_window), k_noContrast, k_tolerance);
}
