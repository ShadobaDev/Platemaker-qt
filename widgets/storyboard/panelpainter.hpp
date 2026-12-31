#pragma once

#include "storyboard.hpp"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <functional>

class QPainter;

namespace Storyboard {

inline const QColor k_paper(0xff, 0xff, 0xff);

//! The colours panels are drawn in.
struct PanelLook
{
    QBrush ground = QColor(0xec, 0xee, 0xf1);   //!< Inside a frame; Qt::NoBrush: what is under it.
    QColor line   = QColor(Qt::black);          //!< Its border and its number: Colours::guide.
    QColor muted  = QColor(0x77, 0x7c, 0x85);   //!< What it shows, told.
    bool   bare   = false;                      //!< The border and the number alone, over a page that is drawn.
};

//! A panel's 3D scene as it can be drawn now: its picture, or without one what is said in its place.
struct ScenePicture
{
    QImage  image;
    QRectF  part;   //!< Where it lies on the strip, from the frame's corner; what reaches out of the frame is not drawn.
    QString says;
};

/**
 * \brief Draws the storyboard's panels, on the Storyboard page's strip and on a page's guide layer alike: a frame with
 *        its number and what the panel shows. Not its words: they are lettered on the finished art.
 */
struct PanelPainter
{
    QPainter&               painter;
    const Script::Document& script;
    QFont                   font;     //!< Its family; the sizes are the strip's.
    QPointF                 origin;   //!< The strip's top left.
    double                  scale;    //!< The strip's width.
    PanelLook               look;
    //! The picture of a panel that has a scene, in a frame so many pixels wide; without it scenes are not drawn.
    std::function<ScenePicture(const Script::Text& panel, double width)> sceneOf = {};

    void drawPanel(const Placed& placed, int number) const;

private:
    [[nodiscard]] QRectF shown(const QRectF& onStrip) const { return {origin + onStrip.topLeft() * scale, onStrip.size() * scale}; }
};

//! The strip from panel @p first to @p last (both of layOut(@p script)), on paper, cut to their frames: its longer side
//! @p longest pixels. The members are PanelPainter's.
[[nodiscard]] QImage pictureOf(const Script::Document& script, int first, int last, int longest, const QFont& font,
                               const std::function<ScenePicture(const Script::Text& panel, double width)>& sceneOf,
                               const std::function<QImage(const Script::Page& page, double width)>& pageOf = {});

}  // namespace Storyboard
