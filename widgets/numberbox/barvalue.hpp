#ifndef BARVALUE_HPP
#define BARVALUE_HPP

#include <algorithm>
#include <cmath>

/**
 * \brief A number box's bar as numbers: where a value sits on it, and the value at a place on it.
 *
 * No Qt, so a test can check both directions without a widget.
 */
namespace NumberBox {

//! How full the bar from @p low to @p high is at @p value: 0 empty, 1 full; beyond either end it stays there.
inline double barFraction(double value, double low, double high)
{
    return high > low ? std::clamp((value - low) / (high - low), 0.0, 1.0) : 0.0;
}

/**
 * \brief The value at @p fraction of the bar from @p low to @p high, on a whole number of @p step from @p low.
 *
 * A fraction outside 0–1 gives the nearer end. A step that does not divide the range never rounds past @p high.
 */
inline double barValue(double fraction, double low, double high, double step)
{
    const double raw = low + std::clamp(fraction, 0.0, 1.0) * (high - low);
    if (step <= 0.0)
        return raw;
    return std::min(low + std::round((raw - low) / step) * step, high);
}

}  // namespace NumberBox

#endif  // BARVALUE_HPP
