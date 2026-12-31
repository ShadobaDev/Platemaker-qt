#include "sceneview.hpp"

#include <glbsketch/drawing.hpp>

#include <QDir>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace Storyboard {

namespace {

using glbsketch::Lens;

constexpr double k_lineShare = 0.0011;    //!< The lines, of the picture's width: 1.8 px on one 1600 wide,
constexpr float  k_thinnest  = 1.0f;      //!< and never thinner than this, in pixels.
constexpr double k_mostPixels = 32e6;     //!< Drawn at once: a frame far from what its camera looks at gets a coarser picture.

constexpr double k_half = 3.14159265358979 / 180.0 / 2.0;   //!< Half of a degree, in radians.

constexpr double k_widestStraight = 170.0, k_widestBent = 360.0;   //!< The most glbsketch's lenses take in, in degrees.
constexpr double k_rounding       = 1e-6;                          //!< Of a proportion.

//! How much of a line's colour the shade and the grid get.
constexpr double k_shadeShare = 0.2, k_gridShare = 0.35, k_shutShare = 0.65;   //!< k_shutShare: where all is shut off, at full strength.
constexpr double k_mostLift = 60.0;   //!< Degrees: glbsketch looks no farther up or down with its verticals kept.

constexpr qsizetype k_mostCharacters = 255;   //!< glbsketch tells no more things apart.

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

//! How many times as large a picture widened() has an answer for.
double mostTimes(Lens lens, float width)
{
    switch (lens) {
    case Lens::Straight: return std::tan(k_widestStraight * k_half) / std::tan(width * k_half);
    case Lens::Panorama: return k_widestBent / width;
    case Lens::Fisheye: return 1.0 / std::sin(width * k_half / 2.0);
    }
    return 1.0;
}

//! So much (of 255) of the colour @p over laid on @p under, premultiplied.
QRgb laid(QRgb under, QRgb over, int share)
{
    const auto one = [share](int a, int b) { return (a * (255 - share) + b * share + 127) / 255; };
    return qRgba(one(qRed(under), qRed(over)), one(qGreen(under), qGreen(over)), one(qBlue(under), qBlue(over)), one(qAlpha(under), 255));
}

}  // namespace

QString scenePath(const QString& folder, const QString& name)
{
    const QString clean = QDir::cleanPath(name);
    if (folder.isEmpty() || clean.isEmpty() || QDir::isAbsolutePath(clean) || clean == QLatin1StringView("..") || clean.startsWith(QLatin1StringView("../")))
        return {};
    return QDir(folder).filePath(clean);
}

QStringList scenesOf(const Script::Document& script)
{
    QStringList files;
    for (const Script::Page& page : script.pages)
        for (const Script::Text& text : page.texts)
            if (const QString file = text.scene.file(); !file.isEmpty() && !files.contains(file))
                files << file;
    return files;
}

QString describe(const Script::Scene& scene)
{
    QStringList parts;
    for (const Script::Entry& e : scene.meta)
        if (e.key != Script::k_area)
            parts << e.key + u'=' + e.value;
    for (const Script::Scene::Version& v : scene.versions)
        parts << v.of + u'@' + v.version;
    for (const QString& thing : scene.hidden)
        parts << u'-' + thing;
    for (const QString& thing : scene.unlit)
        parts << u'!' + thing;
    return parts.join(u'\n');
}

glbsketch::Shot shotOf(const Script::Scene& scene, const glbsketch::Scene& model, double aspect)
{
    glbsketch::Shot shot;
    for (const Script::Scene::Version& v : scene.versions)
        shot.versions.push_back({v.of.toStdString(), v.version.toStdString()});
    for (const QString& thing : scene.hidden)
        shot.hidden.push_back(thing.toStdString());
    shot.light.sun = !says(scene, Script::k_sun, Script::k_no);
    for (const QString& thing : marked(model, Mark::Light))
        if (!scene.unlit.contains(thing))
            shot.light.sources.push_back(thing.toStdString());
    if (const auto sun = Script::sceneNumbersOf(Script::k_sun, Script::valueOf(scene.meta, Script::k_sun))) {
        shot.light.sunYaw    = float((*sun)[0]);
        shot.light.sunHeight = float((*sun)[1]);
    }

    if (const auto at = Script::sceneNumbersOf(Script::k_at, Script::valueOf(scene.meta, Script::k_at))) {
        shot.camera.at    = {float((*at)[0]), float((*at)[1]), float((*at)[2])};
        shot.camera.yaw   = float(number(scene, Script::k_yaw, 0.0));
        shot.camera.pitch = float(number(scene, Script::k_pitch, 0.0));
    } else {
        static_assert(int(glbsketch::Start::Whole) == 0 && int(glbsketch::Start::Above) == int(Script::k_starts.size()) - 1);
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

std::optional<glbsketch::Vec3> subjectOf(const glbsketch::Shot& shot, const glbsketch::Scene& model, const QString& picked)
{
    const QStringList         characters = marked(model, Mark::Character);
    const glbsketch::Camera&  camera     = shot.camera;
    const double              yaw = camera.yaw * 2.0 * k_half, pitch = camera.pitch * 2.0 * k_half;
    double                    nearest = std::cos(std::min(double(camera.width), k_widestStraight) * k_half);   // a cosine: at the picture's edge
    std::optional<glbsketch::Vec3> out;
    for (const std::size_t i : glbsketch::drawnObjects(model, shot)) {
        const auto&           thing = model.objects()[i];
        const glbsketch::Vec3 middle{(thing.box.low.x + thing.box.high.x) / 2, (thing.box.low.y + thing.box.high.y) / 2, (thing.box.low.z + thing.box.high.z) / 2};
        const QString         name = QString::fromStdString(thing.name);
        if (!picked.isEmpty() && name == picked)
            return middle;
        const double x = middle.x - camera.at.x, y = middle.y - camera.at.y, z = middle.z - camera.at.z;
        const double along = ((x * std::sin(yaw) + y * std::cos(yaw)) * std::cos(pitch) + z * std::sin(pitch)) / std::max(k_rounding, std::hypot(x, y, z));
        if (along > nearest && characters.contains(name)) {
            nearest = along;
            out     = middle;
        }
    }
    return out;
}

glbsketch::Camera widenedAbout(glbsketch::Camera camera, float width, const glbsketch::Vec3& subject)
{
    if (camera.lens == Lens::Straight) {
        // Towards the picture's middle, so far that all as deep as the subject is seen as large as before: nothing slides aside.
        const double yaw = camera.yaw * 2.0 * k_half, pitch = camera.pitch * 2.0 * k_half;
        const double level = camera.keepVerticals ? 1.0 : std::cos(pitch),
                     rise  = camera.keepVerticals ? std::tan(std::clamp(double(camera.pitch), -k_mostLift, k_mostLift) * 2.0 * k_half) : std::sin(pitch);
        const double x = std::sin(yaw) * level, y = std::cos(yaw) * level;
        const double deep = (subject.x - camera.at.x) * x + (subject.y - camera.at.y) * y + (camera.keepVerticals ? 0.0 : (subject.z - camera.at.z) * rise);
        const double by   = std::max(0.0, deep) * (1.0 - std::tan(camera.width * k_half) / std::tan(width * k_half));
        camera.at = {float(camera.at.x + x * by), float(camera.at.y + y * by), float(camera.at.z + rise * by)};
    }
    camera.width = width;
    return camera;
}

QStringList missingFrom(const Script::Scene& scene, const glbsketch::Scene& model)
{
    glbsketch::Shot shot = shotOf(scene, model, 1.0);
    for (const QString& thing : scene.unlit)
        shot.light.sources.push_back(thing.toStdString());
    QStringList out;
    for (const std::string& name : glbsketch::missingNames(model, shot))
        out << QString::fromStdString(name);
    return out;
}

void setShot(Script::Scene& scene, const glbsketch::Shot& shot, const glbsketch::Scene& model)
{
    // What was put out and is no light of this file, or none any more, stays said: the file may be another tomorrow.
    const QStringList lights = marked(model, Mark::Light);
    QStringList       unlit;
    for (const QString& thing : lights)
        if (std::ranges::find(shot.light.sources, thing.toStdString()) == shot.light.sources.end())
            unlit << thing;
    for (const QString& thing : std::as_const(scene.unlit))
        if (!lights.contains(thing))
            unlit << thing;
    const QString occlusion = Script::valueOf(scene.meta, Script::k_occlusion);
    const QString     file = scene.file(), area = Script::valueOf(scene.meta, Script::k_area), grid = Script::valueOf(scene.meta, Script::k_grid);
    const auto        say  = [&](QLatin1StringView key, const QString& value) { Script::setValue(scene.meta, key, value, scene.meta.size()); };
    const auto        one  = [&](QLatin1StringView key, float value, float usual) {
        const QString told = Script::sceneNumbers(key, {value});
        say(key, told == Script::sceneNumbers(key, {usual}) ? QString() : told);
    };
    const glbsketch::Shot    usual;
    const glbsketch::Camera& camera = shot.camera;
    scene                           = {};
    say(Script::k_file, file);
    say(Script::k_at, Script::sceneNumbers(Script::k_at, {camera.at.x, camera.at.y, camera.at.z}));
    one(Script::k_yaw, camera.yaw, 0);
    one(Script::k_pitch, camera.pitch, 0);
    one(Script::k_roll, camera.roll, 0);
    if (camera.lens != usual.camera.lens)
        say(Script::k_lens, Script::k_lenses[std::size_t(camera.lens)]);
    one(Script::k_takesIn, camera.width, usual.camera.width);
    if (camera.keepVerticals)
        say(Script::k_verticals, Script::k_yes);
    const auto sunOf = [](const glbsketch::Light& light) {
        return light.sun ? Script::sceneNumbers(Script::k_sun, {light.sunYaw, light.sunHeight}) : QString(Script::k_no);
    };
    if (sunOf(shot.light) != sunOf(usual.light))
        say(Script::k_sun, sunOf(shot.light));
    say(Script::k_occlusion, occlusion);
    say(Script::k_grid, grid);
    say(Script::k_area, area);
    for (const auto& [of, version] : shot.versions)
        scene.versions.append({QString::fromStdString(of), QString::fromStdString(version)});
    for (const std::string& thing : shot.hidden)
        scene.hidden.append(QString::fromStdString(thing));
    scene.unlit = unlit;
}

double gridOf(const Script::Scene& scene)
{
    return number(scene, Script::k_grid, 0.0);
}

void setGrid(Script::Scene& scene, double metres)
{
    // Before the area, as it is written.
    const bool laid = !Script::valueOf(scene.meta, Script::k_area).isEmpty();
    Script::setValue(scene.meta, Script::k_grid, metres > 0.0 ? Script::sceneNumbers(Script::k_grid, {metres}) : QString(), scene.meta.size() - (laid ? 1 : 0));
}

double occlusionOf(const Script::Scene& scene)
{
    return number(scene, Script::k_occlusion, 0.0) / Script::k_mostOcclusion;
}

void setOcclusion(Script::Scene& scene, double strength)
{
    // Before the grid and the area, as it is written.
    const auto after = [&](QLatin1StringView key) { return Script::valueOf(scene.meta, key).isEmpty() ? 0 : 1; };
    Script::setValue(scene.meta, Script::k_occlusion, strength > 0.0 ? Script::sceneNumbers(Script::k_occlusion, {strength * Script::k_mostOcclusion}) : QString(),
                     scene.meta.size() - after(Script::k_grid) - after(Script::k_area));
}

Behind behind(const glbsketch::Shot& shot, const QRectF& area, QSizeF frame)
{
    // The smallest picture about the area's middle that has the frame in it; a panorama's lies as the area does, for it is
    // bent along its longer side.
    const QPointF middle = area.center();
    double across = std::max(std::abs(middle.x()), std::abs(frame.width() - middle.x())),
           down   = std::max(std::abs(middle.y()), std::abs(frame.height() - middle.y()));
    if (shot.camera.lens == Lens::Panorama)
        (area.width() >= area.height() ? across : down) = std::max(across, down);
    const bool   fisheye = shot.camera.lens == Lens::Fisheye;
    const double had     = fisheye ? std::hypot(area.width(), area.height()) : std::max(area.width(), area.height());
    const double has     = 2.0 * (fisheye ? std::hypot(across, down) : std::max(across, down));
    Behind       out{shot, {2.0 * across, 2.0 * down}, {across - middle.x(), down - middle.y()}};
    out.shot.camera.width = widened(shot.camera.lens, shot.camera.width, has / had);
    out.fits              = has / had <= mostTimes(shot.camera.lens, shot.camera.width) * (1.0 + k_rounding);
    return out;
}

namespace {

//! A shot drawn, and where in it the frame's picture lies.
struct Sheet
{
    glbsketch::Drawing drawing;
    int                left = 0, top = 0;
    QSize              size;

    [[nodiscard]] std::size_t at(int x, int y) const { return std::size_t(top + y) * std::size_t(drawing.width) + std::size_t(left + x); }
};

//! @p shot drawn for pictureOf(), @p characters told from the rest; nothing when there is nothing to draw, or @p stop asked.
std::optional<Sheet> drawn(const glbsketch::Shot& shot, const glbsketch::Scene& model, const QRectF& area, QSizeF frame, int width, const SceneLook& look,
                           const QStringList& characters, std::stop_token stop)
{
    if (area.isEmpty() || frame.isEmpty() || width < 1)
        return std::nullopt;
    const Behind whole = behind(shot, area, frame);
    const double scale = std::min(width / frame.width(), std::sqrt(k_mostPixels / (whole.size.width() * whole.size.height())));   // pixels to the strip's width
    const auto   pixels = [scale](double measure) { return std::max(1, int(std::lround(measure * scale))); };
    glbsketch::DrawOptions options;
    options.width    = pixels(whole.size.width());
    options.height   = pixels(whole.size.height());
    options.fineness = look.fineness;
    options.shade    = look.shade;
    options.grid     = look.grid > 0.0;
    options.occlusion = look.occlusion > 0.0;
    if (options.grid)
        options.gridEvery = float(look.grid);
    options.line     = std::max(k_thinnest, float(look.line > 0.0 ? look.line : k_lineShare * frame.width() * scale));
    for (const QString& name : characters)
        options.subjects.push_back(name.toStdString());
    auto drawing = glbsketch::draw(model, whole.shot, options, std::move(stop));
    if (!drawing)
        return std::nullopt;
    const QSize size(std::min(pixels(frame.width()), options.width), std::min(pixels(frame.height()), options.height));
    return Sheet{std::move(*drawing), std::clamp(int(std::lround(whole.frame.x() * scale)), 0, options.width - size.width()),
                 std::clamp(int(std::lround(whole.frame.y() * scale)), 0, options.height - size.height()), size};
}

//! What a pixel is drawn with, by whose it is: 0 the place's, then the characters'.
struct Inks
{
    std::vector<QRgb>                line;
    std::vector<std::optional<QRgb>> fill;

    Inks(const Colours& colours, const QStringList& characters) : line{colours.place.rgb()}, fill{std::nullopt}
    {
        for (const QString& name : characters) {
            const Colours::Person person = colours.personOf(name);
            line.push_back(person.line.rgb());
            fill.push_back(person.fill.isValid() ? std::optional(person.fill.rgb()) : std::nullopt);
        }
    }
};

int shareOf(std::uint8_t part, double share) { return int(std::lround(part * share)); }

//! How much of a line's colour darkens the place @p at of @p d: its shadow, and over it how shut in it is.
int darkAt(const glbsketch::Drawing& d, std::size_t at, const SceneLook& look)
{
    const int shade = d.shade.empty() ? 0 : shareOf(d.shade[at], k_shadeShare),
              shut  = d.occlusion.empty() ? 0 : shareOf(d.occlusion[at], k_shutShare * look.occlusion);
    return shade + (255 - shade) * shut / 255;
}

QImage painted(const Sheet& sheet, const SceneLook& look, const Inks& inks)
{
    const glbsketch::Drawing& d = sheet.drawing;
    const QRgb ground = look.colours.background.isValid() ? look.colours.background.rgb() : look.clear ? qRgba(0, 0, 0, 0) : qRgb(255, 255, 255);
    QImage     image(sheet.size, qAlpha(ground) < 255 ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const std::size_t at   = sheet.at(x, y);
            const std::size_t seen = d.seen.empty() ? 0 : d.seen[at], lined = d.lined.empty() ? 0 : d.lined[at];
            QRgb              c    = inks.fill[seen].value_or(ground);
            c = laid(c, inks.line[seen], darkAt(d, at, look));
            if (!d.grid.empty() && seen == 0)
                c = laid(c, inks.line[0], shareOf(d.grid[at], k_gridShare));
            row[x] = laid(c, inks.line[lined], d.ink[at]);
        }
    }
    return image;
}

//! Of @p sheet what is not in @p place, the same without the characters: they, and the shadow they throw on it.
QImage cutOut(const Sheet& sheet, const Sheet& place, const SceneLook& look, const Inks& inks)
{
    const glbsketch::Drawing& d = sheet.drawing;
    QImage                    image(sheet.size, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < image.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const std::size_t at   = sheet.at(x, y);
            const std::size_t seen = d.seen[at], lined = d.lined[at];
            QRgb              c    = inks.fill[seen].value_or(qRgba(0, 0, 0, 0));
            // On the place only what its own shade under it lacks: laid on that, both make the whole.
            const int whole = darkAt(d, at, look), there = seen > 0 ? 0 : darkAt(place.drawing, at, look);
            c = laid(c, inks.line[seen], whole > there ? (whole - there) * 255 / (255 - there) : 0);
            row[x] = lined > 0 ? laid(c, inks.line[lined], d.ink[at]) : c;
        }
    }
    return image;
}

QStringList toldApart(const glbsketch::Scene& model) { return marked(model, Mark::Character).mid(0, k_mostCharacters); }

}  // namespace

QImage pictureOf(const glbsketch::Shot& shot, const glbsketch::Scene& model, const QRectF& area, QSizeF frame, int width, const SceneLook& look,
                 std::stop_token stop, bool* lit)
{
    const QStringList characters = toldApart(model);
    const auto        sheet      = drawn(shot, model, area, frame, width, look, characters, std::move(stop));
    if (sheet && lit)
        *lit = sheet->drawing.lit;
    return sheet ? painted(*sheet, look, Inks(look.colours, characters)) : QImage();
}

Parted partedPictureOf(glbsketch::Shot shot, const glbsketch::Scene& model, const QRectF& area, QSizeF frame, int width, const SceneLook& look)
{
    const QStringList characters = toldApart(model);
    const Inks        inks(look.colours, characters);
    const auto        all = drawn(shot, model, area, frame, width, look, characters, {});
    if (!all)
        return {};
    const auto there = [](const std::vector<std::uint8_t>& whose) { return std::ranges::any_of(whose, [](std::uint8_t one) { return one > 0; }); };
    if (!there(all->drawing.seen) && !there(all->drawing.lined))
        return {painted(*all, look, inks), {}};
    for (const QString& name : characters)
        shot.hidden.push_back(name.toStdString());
    const auto place = drawn(shot, model, area, frame, width, look, {}, {});
    return {painted(*place, look, inks), cutOut(*all, *place, look, inks)};
}

}  // namespace Storyboard
