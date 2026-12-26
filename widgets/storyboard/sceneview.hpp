/**
 * \file widgets/storyboard/sceneview.hpp
 * \brief The 3D scene in a panel's frame: the shot its script says, where it lies behind the frame, and its picture.
 *
 * Platemaker decides what is seen in a panel, never what is in the scene: the file is only read.
 */
#pragma once

#include "storyboard.hpp"

#include <glbsketch/scene.hpp>
#include <glbsketch/shot.hpp>

#include <QImage>
#include <QLatin1StringView>
#include <QPointF>
#include <QRectF>
#include <QSizeF>

#include <stop_token>

namespace Storyboard {

//! The scenes' folder, beside the workspace.
inline constexpr QLatin1StringView k_scenesFolder{"scenes"};

//! The shot @p scene says of @p model, for a picture of @p aspect (its width by its height): with no camera of its own, from
//! where its k_start has it.
[[nodiscard]] glbsketch::Shot shotOf(const Script::Scene& scene, const glbsketch::Scene& model, double aspect);

//! @p scene says @p shot, and no k_start any more; its file, its grid and where it lies behind the frame stay.
void setShot(Script::Scene& scene, const glbsketch::Shot& shot);

//! The perspective grid drawn on @p scene, metres to a square; 0: none.
[[nodiscard]] double gridOf(const Script::Scene& scene);
void                 setGrid(Script::Scene& scene, double metres);

//! The picture a frame is a part of: a camera looks at its picture's middle, and a frame need not lie there.
struct Behind
{
    glbsketch::Shot shot;    //!< Its camera takes in all of the picture.
    QSizeF          size;    //!< The picture's, in the strip's widths,
    QPointF         frame;   //!< and the frame's corner in it.
};
//! What to draw for a frame of @p frame when @p shot takes in @p area, from the frame's corner.
[[nodiscard]] Behind behind(const glbsketch::Shot& shot, const QRectF& area, QSizeF frame);

struct SceneLook
{
    int    fineness = 2;   //!< Rays across a pixel and down it.
    bool   shade    = true;
    double grid     = 0.0;  //!< gridOf().
};
//! What @p shot shows of @p model in a frame of @p frame, @p area behind it: @p width pixels wide, dark lines and pale
//! shade on the strip's paper. Null when @p stop asked.
[[nodiscard]] QImage pictureOf(const glbsketch::Shot& shot, const glbsketch::Scene& model, const QRectF& area, QSizeF frame, int width,
                               const SceneLook& look, std::stop_token stop = {});

}  // namespace Storyboard
