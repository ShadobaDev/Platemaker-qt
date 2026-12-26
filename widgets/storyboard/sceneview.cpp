#include "sceneview.hpp"

#include <glbsketch/drawing.hpp>

#include <QColor>

#include <algorithm>
#include <cmath>

namespace Storyboard {

namespace {

using glbsketch::Lens;

constexpr double k_lineShare = 0.0011;    //!< The lines, of the picture's width: 1.8 px on one 1600 wide,
constexpr float  k_thinnest  = 1.0f;      //!< and never thinner than this, in pixels.
constexpr double k_mostPixels = 32e6;     //!< Drawn at once: a frame far from what its camera looks at gets a coarser picture.

constexpr double k_half = 3.14159265358979 / 180.0 / 2.0;   //!< Half of a degree, in radians.

const QColor k_ink(0x2a, 0x2c, 0x36), k_shade(0xcf, 0xd1, 0xdf), k_ground(0xff, 0xff, 0xff);

double number(const Script::Scene& scene, QLatin1StringView key, double otherwise)
{
    const auto numbers = Script::sceneNumbersOf(key, Script::valueOf(scene.meta, key));
    return numbers ? numbers->first() : otherwise;
}

bool says(const Script::Scene& scene, QLatin1StringView key, QLatin1StringView word)
{
    return Script::valueOf(scene.meta, key).compare(word, Qt::CaseInsensitive) == 0;
}

template <std::size_t N>
int placeAmong(const std::array<QLatin1StringView, N>& words, const QString& word, int otherwise)
{
    const auto at = std::ranges::find_if(words, [&](QLatin1StringView w) { return word.compare(w, Qt::CaseInsensitive) == 0; });
    return at == words.end() ? otherwise : int(at - words.begin());
}

//! What a lens that takes in @p width takes in of a picture @p by times as large, all else in it staying as large as it was.
float widened(Lens lens, float width, double by)
{
    switch (lens) {
    case Lens::Straight: return float(std::atan(std::tan(width * k_half) * by) / k_half);
    case Lens::Panorama: return float(width * by);
    case Lens::Fisheye: return float(2.0 * std::asin(std::min(1.0, std::sin(width * k_half / 2.0) * by)) / k_half);
    }
    return width;
}

QRgb mixed(QRgb under, QRgb over, int share)
{
    const auto one = [share](int a, int b) { return a + (b - a) * share / 255; };
    return qRgb(one(qRed(under), qRed(over)), one(qGreen(under), qGreen(over)), one(qBlue(under), qBlue(over)));
}

}  // namespace

glbsketch::Shot shotOf(const Script::Scene& scene, const glbsketch::Scene& model, double aspect)
{
    glbsketch::Shot shot;
    for (const Script::Scene::Version& v : scene.versions)
        shot.versions.push_back({v.of.toStdString(), v.version.toStdString()});
    for (const QString& thing : scene.hidden)
        shot.hidden.push_back(thing.toStdString());
    shot.light.sun  = !says(scene, Script::k_sun, Script::k_no);
    shot.light.lamp = !says(scene, Script::k_lamp, Script::k_no);
    if (const auto sun = Script::sceneNumbersOf(Script::k_sun, Script::valueOf(scene.meta, Script::k_sun))) {
        shot.light.sunYaw    = float((*sun)[0]);
        shot.light.sunHeight = float((*sun)[1]);
    }

    if (const auto at = Script::sceneNumbersOf(Script::k_at, Script::valueOf(scene.meta, Script::k_at))) {
        shot.camera.at    = {float((*at)[0]), float((*at)[1]), float((*at)[2])};
        shot.camera.yaw   = float(number(scene, Script::k_yaw, 0.0));
        shot.camera.pitch = float(number(scene, Script::k_pitch, 0.0));
    } else {
        static_assert(int(glbsketch::Start::Whole) == 0 && int(glbsketch::Start::Close) == int(Script::k_starts.size()) - 1);
        const int start = placeAmong(Script::k_starts, Script::valueOf(scene.meta, Script::k_start), int(glbsketch::Start::EyeLevel));
        shot            = glbsketch::startingShot(model, glbsketch::Start(start), float(aspect), shot);
    }
    glbsketch::Camera& camera = shot.camera;
    static_assert(int(Lens::Straight) == 0 && int(Lens::Fisheye) == int(Script::k_lenses.size()) - 1);
    camera.lens          = Lens(placeAmong(Script::k_lenses, Script::valueOf(scene.meta, Script::k_lens), int(Lens::Straight)));
    camera.roll          = float(number(scene, Script::k_roll, 0.0));
    camera.width         = float(number(scene, Script::k_takesIn, camera.width));
    camera.keepVerticals = says(scene, Script::k_verticals, Script::k_yes);
    return shot;
}

QImage pictureOf(const Script::Scene& scene, const glbsketch::Scene& model, const QRectF& area, QSizeF frame, int width, int fineness, std::stop_token stop)
{
    if (area.isEmpty() || frame.isEmpty() || width < 1)
        return {};
    glbsketch::Shot shot = shotOf(scene, model, area.width() / area.height());

    // A camera looks at its picture's middle, so what is drawn is the smallest about the area's middle that has the frame in
    // it; a panorama's lies as the area does, for it is bent along its longer side.
    const QPointF middle = area.center();
    double across = std::max(std::abs(middle.x()), std::abs(frame.width() - middle.x())),
           down   = std::max(std::abs(middle.y()), std::abs(frame.height() - middle.y()));
    if (shot.camera.lens == Lens::Panorama)
        (area.width() >= area.height() ? across : down) = std::max(across, down);
    const bool   fisheye = shot.camera.lens == Lens::Fisheye;
    const double had     = fisheye ? std::hypot(area.width(), area.height()) : std::max(area.width(), area.height());
    const double has     = 2.0 * (fisheye ? std::hypot(across, down) : std::max(across, down));
    shot.camera.width    = widened(shot.camera.lens, shot.camera.width, has / had);

    double scale = width / frame.width();   // pixels to the strip's width
    scale        = std::min(scale, std::sqrt(k_mostPixels / (4.0 * across * down)));
    const auto pixels = [scale](double measure) { return std::max(1, int(std::lround(measure * scale))); };
    glbsketch::DrawOptions options;
    options.width    = pixels(2.0 * across);
    options.height   = pixels(2.0 * down);
    options.fineness = fineness;
    options.line     = std::max(k_thinnest, float(k_lineShare * frame.width() * scale));
    const auto drawing = glbsketch::draw(model, shot, options, std::move(stop));
    if (!drawing)
        return {};

    QImage     image(std::min(pixels(frame.width()), options.width), std::min(pixels(frame.height()), options.height), QImage::Format_RGB32);
    const int  left = std::clamp(int(std::lround((across - middle.x()) * scale)), 0, options.width - image.width()),
               top  = std::clamp(int(std::lround((down - middle.y()) * scale)), 0, options.height - image.height());
    const QRgb ground = k_ground.rgb(), shade = k_shade.rgb(), ink = k_ink.rgb();
    for (int y = 0; y < image.height(); ++y) {
        auto*             line = reinterpret_cast<QRgb*>(image.scanLine(y));
        const std::size_t from = std::size_t(top + y) * std::size_t(options.width) + std::size_t(left);
        for (int x = 0; x < image.width(); ++x)
            line[x] = mixed(mixed(ground, shade, drawing->shade[from + std::size_t(x)]), ink, drawing->ink[from + std::size_t(x)]);
    }
    return image;
}

}  // namespace Storyboard
