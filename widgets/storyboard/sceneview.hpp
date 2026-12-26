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
#include <QRectF>
#include <QSizeF>

#include <stop_token>

namespace Storyboard {

//! The scenes' folder, beside the workspace.
inline constexpr QLatin1StringView k_scenesFolder{"scenes"};

//! The shot @p scene says of @p model, for a picture of @p aspect (its width by its height): with no camera of its own, from
//! where its k_start has it.
[[nodiscard]] glbsketch::Shot shotOf(const Script::Scene& scene, const glbsketch::Scene& model, double aspect);

//! What @p scene shows of @p model in a frame of @p frame, @p area behind it: @p width pixels wide, dark lines and pale
//! shade on the strip's paper, @p fineness rays across a pixel and down it. Null when @p stop asked.
[[nodiscard]] QImage pictureOf(const Script::Scene& scene, const glbsketch::Scene& model, const QRectF& area, QSizeF frame, int width,
                               int fineness, std::stop_token stop = {});

}  // namespace Storyboard
