#pragma once

#include "scriptfile.hpp"

#include <QList>
#include <QPointF>
#include <QRectF>
#include <Qt>

#include <optional>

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
    int    stack  = 0;       //!< Of two frames that overlap, the one with more is over; of two the same, the later one.
};

//! The shortest a frame's side may be made by hand.
inline constexpr double k_minSide = 0.05;

//! @p panel's frame: what it says of it, the default for what it does not.
[[nodiscard]] Frame frameOf(const Script::Text& panel);
//! @p panel says it has @p frame. Another gap is the author's own (Script::k_ownGap goes).
void setFrame(Script::Text& panel, const Frame& frame);

//! What the camera of @p panel's scene takes in, on the strip, from its frame's corner: the frame, unless the scene says
//! otherwise. The frame shows what of it is behind it; where it reaches farther, so does the scene.
[[nodiscard]] QRectF areaOf(const Script::Text& panel);
void                 setArea(Script::Text& panel, const QRectF& area);

//! A panel on the strip.
struct Placed
{
    int    page = -1;   //!< Its page-box in the script,
    int    text = -1;   //!< and its place there.
    Frame  frame;
    QRectF rect;
    double base = 0.0;       //!< What its gap is counted from.
    bool   fixed = false;    //!< On a page shown as its picture: it stands as it was drawn, and is not moved.
};

//! Every panel of @p script on the strip, in order: the panels' numbers are their places here, from 0.
[[nodiscard]] QList<Placed> layOut(const Script::Document& script);
/**
 * \brief A page of the storyboard: a page-box with panels, or one that is drawn and shown as its picture (Script::Page::drawn).
 *
 * One drawn is as tall as its picture, whatever its panels add up to, and what follows it begins at its end.
 */
struct Page
{
    int                   box    = -1;    //!< In the script.
    int                   first  = -1;    //!< Its panels, the numbers of the first and the last: with none, the last is before the first.
    int                   last   = -1;
    bool                  picture = false;   //!< Its picture is shown.
    double                lowest = 0.0;   //!< What the next panel's gap is counted from: the lowest edge of its panels and those before, in widths of the strip.
    std::optional<double> top;            //!< Where it begins: the page before's end, none while that is not cut, but for one shown as its picture.
    std::optional<double> bottom;         //!< Where it ends; none while it is not cut.

    //! How tall it is on a strip @p width pixels wide; none while either end is not cut.
    [[nodiscard]] std::optional<int> height(int width) const;
    [[nodiscard]] bool               hasPanels() const { return first <= last; }
};

//! The script's pages, on the strip.
[[nodiscard]] QList<Page> pagesOf(const Script::Document& script);

//! How long the strip is: to the lowest edge of @p panels.
[[nodiscard]] double lengthOf(const QList<Placed>& panels);
//! The numbers of @p panels as they are drawn, the lowest first.
[[nodiscard]] QList<int> stackOf(const QList<Placed>& panels);
//! The panels that cover some of panel @p panel, the lowest first.
[[nodiscard]] QList<int> over(const QList<Placed>& panels, int panel);
//! The panel text-box @p text of page-box @p page belongs to (itself, when it is one), or -1.
[[nodiscard]] int panelAt(const QList<Placed>& panels, int page, int text);

/**
 * \brief Moves panel @p panel's frame by @p by. What is below moves with it, or (@p alone) stays where it is. It never goes
 *        above the strip's top, nor over the picture of a page before it, nor out of its sides altogether.
 */
void move(Script::Document& script, int panel, QPointF by, bool alone);
/**
 * \brief Moves the @p edges of panel @p panel's frame by @p by, no nearer the opposite ones than k_minSide. The top edge
 *        leaves the bottom one, and so everything below, in place; the bottom edge moves what is below, unless @p alone.
 */
//! The scene behind the frame stays where it is on the strip: a larger frame shows more of it.
void resize(Script::Document& script, int panel, Qt::Edges edges, QPointF by, bool alone);
//! The nearest panel above panel @p panel with a scene (@p file: with that one), or -1.
[[nodiscard]] int sceneAbove(const Script::Document& script, int panel, const QString& file = {});
//! Gives panel @p panel the scene @p file, seen as the nearest panel above that has it sees it, else as at first; empty takes
//! its scene away.
void setScene(Script::Document& script, int panel, const QString& file);
//! Panel @p panel's scene is seen as panel @p other's: the same file, shot, versions and hidden things, in its own frame.
void takeScene(Script::Document& script, int panel, int other);
//! Panel @p panel's scene is seen from @p start, a word of Script::k_starts, filling its frame; its light, and what it shows
//! and hides, stay.
void startScene(Script::Document& script, int panel, QLatin1StringView start);
//! Gives panel @p panel's frame the measures of @p frame, what is below following.
void setFrame(Script::Document& script, int panel, const Frame& frame);

//! Brings panel @p panel over the next one that covers some of it, or (@p up false) sends it under the next one it covers;
//! with @p all, over or under every one it overlaps. Its number stays, and so does how the others lie on each other.
void restack(Script::Document& script, int panel, bool up, bool all);

//! A new panel after panel @p panel and its texts, or at the script's end (-1), on a page-box of its own in a script with
//! none. Never on a page that is drawn: after it, on the next page planned, or on a new one. @return Its place in the script (page-box, text-box).
std::pair<int, int> addPanel(Script::Document& script, int panel);

}  // namespace Storyboard
