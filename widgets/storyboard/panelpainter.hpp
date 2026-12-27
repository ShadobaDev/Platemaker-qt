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
    QColor line   = QColor(0x20, 0x20, 0x20);   //!< Its border, its number, the balloons.
    QColor muted  = QColor(0x77, 0x7c, 0x85);   //!< What it shows, told.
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
 *        its number and what the panel shows; on the strip its words too, as balloons.
 *
 * The words are of about the size the Balloon tool letters in, so a frame with too little room for them is seen.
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
    void drawWords(const Placed& placed) const;   //!< Over every frame: a balloon may reach out of its own.

private:
    [[nodiscard]] QRectF shown(const QRectF& onStrip) const { return {origin + onStrip.topLeft() * scale, onStrip.size() * scale}; }
};

}  // namespace Storyboard
