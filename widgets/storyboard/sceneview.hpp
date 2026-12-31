/**
 * \file widgets/storyboard/sceneview.hpp
 * \brief The 3D scene in a panel's frame: the shot its script says, where it lies behind the frame, and its picture.
 *
 * Platemaker decides what is seen in a panel, never what is in the scene: the file is only read.
 */
#pragma once

#include "scenecolours.hpp"
#include "storyboard.hpp"

#include <glbsketch/scene.hpp>
#include <glbsketch/shot.hpp>

#include <QImage>
#include <QLatin1StringView>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>

#include <optional>
#include <stop_token>

namespace Storyboard {

//! The scenes' folder, beside the workspace.
inline constexpr QLatin1StringView k_scenesFolder{"scenes"};

//! The file of the scene @p name in the scenes' @p folder; empty for a name that leads out of it: a script may come from anybody.
[[nodiscard]] QString scenePath(const QString& folder, const QString& name);

//! The scenes the panels of @p script name, each once.
[[nodiscard]] QStringList scenesOf(const Script::Document& script);

//! All that decides what @p scene shows, but its file's bytes and where it lies behind the frame.
[[nodiscard]] QString describe(const Script::Scene& scene);

//! The shot @p scene says of @p model, for a picture of @p aspect (its width by its height): with no camera of its own, from
//! where its k_start has it.
[[nodiscard]] glbsketch::Shot shotOf(const Script::Scene& scene, const glbsketch::Scene& model, double aspect);

//! The middle of what @p shot is about: of the thing @p picked, when it is shown, else of the character nearest to where the camera
//! looks; nothing when there is neither in view.
[[nodiscard]] std::optional<glbsketch::Vec3> subjectOf(const glbsketch::Shot& shot, const glbsketch::Scene& model, const QString& picked);

//! @p camera taking in @p width, moved so that what is as far off as @p subject stays as large and where it is in the picture: only
//! the perspective is another. The straight lens only; what is behind the camera moves it nowhere.
[[nodiscard]] glbsketch::Camera widenedAbout(glbsketch::Camera camera, float width, const glbsketch::Vec3& subject);

//! What @p scene says of things @p model does not have, as `door@ajar`.
[[nodiscard]] QStringList missingFrom(const Script::Scene& scene, const glbsketch::Scene& model);

//! @p scene says @p shot of @p model, and no k_start any more; its file, its grid, its occlusion and where it lies behind the frame stay.
void setShot(Script::Scene& scene, const glbsketch::Shot& shot, const glbsketch::Scene& model);

//! The perspective grid drawn on @p scene, metres to a square; 0: none.
[[nodiscard]] double gridOf(const Script::Scene& scene);
void                 setGrid(Script::Scene& scene, double metres);

//! How strongly what is shut in is darkened in @p scene, 0 to 1.
[[nodiscard]] double occlusionOf(const Script::Scene& scene);
void                 setOcclusion(Script::Scene& scene, double strength);

//! The picture a frame is a part of: a camera looks at its picture's middle, and a frame need not lie there.
struct Behind
{
    glbsketch::Shot shot;    //!< Its camera takes in all of the picture.
    QSizeF          size;    //!< The picture's, in the strip's widths,
    QPointF         frame;   //!< and the frame's corner in it.
    bool            fits = true;   //!< Its lens can take in so much; else the picture is not on the area's scale.
};
//! What to draw for a frame of @p frame when @p shot takes in @p area, from the frame's corner.
[[nodiscard]] Behind behind(const glbsketch::Shot& shot, const QRectF& area, QSizeF frame);

struct SceneLook
{
    int    fineness = 2;   //!< Rays across a pixel and down it.
    bool   shade    = true;
    double grid     = 0.0;  //!< gridOf().
    double occlusion = 0.0; //!< occlusionOf(). With any, a picture takes some three times as long.
    double line     = 0.0;  //!< The lines' width in pixels; 0: by the picture's.
    Colours colours = {};
    bool   clear    = false; //!< On nothing, to be drawn over, but for the panel's background; else on paper.
};
//! What @p shot shows of @p model in a frame of @p frame, @p area behind it: @p width pixels wide, or fewer when it would be
//! too much to draw at once. Null when @p stop asked. @p lit is told whether any light reaches what is seen: with none, there is no shadow.
[[nodiscard]] QImage pictureOf(const glbsketch::Shot& shot, const glbsketch::Scene& model, const QRectF& area, QSizeF frame, int width,
                               const SceneLook& look, std::stop_token stop = {}, bool* lit = nullptr);

//! A picture in two, to be laid one on the other.
struct Parted
{
    QImage place;        //!< As it is with nobody there, whole, on the panel's background.
    QImage characters;   //!< What is seen of them, and the shadow they throw, on nothing. Null when there is nobody to see.
};
//! pictureOf() with the characters apart. A character that is not filled has the place's lines through it.
[[nodiscard]] Parted partedPictureOf(glbsketch::Shot shot, const glbsketch::Scene& model, const QRectF& area, QSizeF frame, int width,
                                     const SceneLook& look);

}  // namespace Storyboard
