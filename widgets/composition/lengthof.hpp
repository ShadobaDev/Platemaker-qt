/**
 * \file lengthof.hpp
 * \brief The length of a step, the same to the last bit on every system.
 *
 * What a balloon is drawn as is written to its file, so it must not depend on where it was made. std::hypot() does:
 * each system's own differs in the last digit, and QLineF::length() is std::hypot() inside. A square root and the four
 * operations are exact by the floating-point standard, so this is the same everywhere; it is also what std::hypot()
 * gives with MSVC. Use it wherever a length goes into a shape. (std::hypot()'s care for huge numbers is of no use to
 * pixels.)
 */

#ifndef LENGTHOF_HPP
#define LENGTHOF_HPP

#include <QPointF>
#include <QtGlobal>

#include <cmath>

namespace Geometry {

[[nodiscard]] inline qreal lengthOf(qreal x, qreal y) { return std::sqrt(x * x + y * y); }
[[nodiscard]] inline qreal lengthOf(const QPointF& step) { return lengthOf(step.x(), step.y()); }

} // namespace Geometry

#endif // LENGTHOF_HPP
