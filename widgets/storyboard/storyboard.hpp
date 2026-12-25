#pragma once

#include "scriptfile.hpp"

#include <QList>
#include <QPointF>
#include <QRectF>
#include <Qt>

/**
 * \brief The chapter's storyboard, laid out before it is drawn: a frame on a strip for each panel of the script, in its order.
 *
 * Pure. The storyboard has no document of its own: a frame is kept with its panel (Script::Text::meta), so what the script
 * goes through (undo, an import, a package) it goes through too, and there is never a frame without its panel.
 * Every measure is a fraction of the strip's width.
 */
namespace Storyboard {

/**
 * \brief Where a panel is on the strip: what of it is seen there.
 *
 * It has no place of its own down the strip, only its gap to what is above it, so a panel added, moved or made taller
 * moves everything below it.
 */
struct Frame
{
    double gap    = 0.30;    //!< Its top below the lowest edge of the frames before it; below zero, beside or over them.
    double left   = 0.05;
    double width  = 0.90;
    double height = 1.30;    //!< With the gap, three to a page 4.8 widths tall (1600 x 7680).
    bool   border = true;    //!< A line is drawn round it.
};

//! The shortest a frame's side may be made by hand.
inline constexpr double k_minSide = 0.05;

//! @p panel's frame: what it says of it, the default for what it does not.
[[nodiscard]] Frame frameOf(const Script::Text& panel);
//! @p panel says it has @p frame.
void setFrame(Script::Text& panel, const Frame& frame);

//! A panel on the strip.
struct Placed
{
    int    page = -1;   //!< Its page-box in the script,
    int    text = -1;   //!< and its place there.
    Frame  frame;
    QRectF rect;
};

//! Every panel of @p script on the strip, in order: the panels' numbers are their places here, from 0.
[[nodiscard]] QList<Placed> layOut(const Script::Document& script);
//! How long the strip is: to the lowest edge of @p panels.
[[nodiscard]] double lengthOf(const QList<Placed>& panels);
//! The panel text-box @p text of page-box @p page belongs to (itself, when it is one), or -1.
[[nodiscard]] int panelAt(const QList<Placed>& panels, int page, int text);

/**
 * \brief Moves panel @p panel's frame by @p by. What is below moves with it, or (@p alone) stays where it is. It never goes
 *        above the strip's top, nor out of its sides altogether.
 */
void move(Script::Document& script, int panel, QPointF by, bool alone);
/**
 * \brief Moves the @p edges of panel @p panel's frame by @p by, no nearer the opposite ones than k_minSide. The top edge
 *        leaves the bottom one, and so everything below, in place; the bottom edge moves what is below, unless @p alone.
 */
void resize(Script::Document& script, int panel, Qt::Edges edges, QPointF by, bool alone);
//! Gives panel @p panel's frame the measures of @p frame, what is below following.
void setFrame(Script::Document& script, int panel, const Frame& frame);

//! A new panel after panel @p panel and its texts, or at the script's end (-1), on a page-box of its own in a script with
//! none. @return Its place in the script (page-box, text-box).
std::pair<int, int> addPanel(Script::Document& script, int panel);

}  // namespace Storyboard
