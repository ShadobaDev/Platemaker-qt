// A panel's 3D scene: where it lies behind the frame, whom it is taken from, the shot its script says, its picture.

#include <gtest/gtest.h>

#include "pagefiles.hpp"
#include "scenecolours.hpp"
#include "sceneview.hpp"

#include "glb_builder.hpp"

#include <QColor>
#include <QPainter>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <stdexcept>
#include <string>

using namespace Storyboard;

namespace {

constexpr double k_near = 1e-3;   //!< Of the strip's width, a metre, a degree: what the script is written to.

Script::Document script(const char* panels)
{
    return Script::read(QByteArray("<script><page>") + panels + "</page></script>").document;
}

const Script::Text& panel(const Script::Document& d, int n)
{
    const Placed p = layOut(d)[n];
    return d.pages[p.page].texts[p.text];
}

QString said(const Script::Document& d, int n, QLatin1StringView key)
{
    return Script::valueOf(panel(d, n).scene.meta, key);
}

void expectNear(const QRectF& a, const QRectF& b)
{
    EXPECT_NEAR(a.left(), b.left(), k_near);
    EXPECT_NEAR(a.top(), b.top(), k_near);
    EXPECT_NEAR(a.width(), b.width(), k_near);
    EXPECT_NEAR(a.height(), b.height(), k_near);
}

//! A block 4 m before a camera at the origin that looks along y, a metre to each side.
glbsketch::Scene block()
{
    GlbBuilder b;
    b.box("block", {-1, 4, -1}, {1, 5, 1});
    const Bytes bytes = b.write();
    return glbsketch::Scene::read(std::span(bytes));
}

//! Where the ink of @p image's row @p y is, its first and last pixel; {-1, -1} for none.
std::pair<int, int> inked(const QImage& image, int y)
{
    std::pair<int, int> out{-1, -1};
    for (int x = 0; x < image.width(); ++x)
        if (qGray(image.pixel(x, y)) < 100) {
            out.first  = out.first < 0 ? x : out.first;
            out.second = x;
        }
    return out;
}

}  // namespace

/**
 * \brief A frame resized by its edges uncovers its scene or covers it, which stays where it is on the strip; moved, it takes
 *        the scene along; and the scene that fits the frame says nothing of it.
 */
TEST(SceneView, TheSceneStaysWhereItIsWhenItsFrameIsResized)
{
    Script::Document d = script(R"(<panel gap="10%" height="60%"><scene file="a.glb"/></panel>)");
    expectNear(areaOf(panel(d, 0)), {0, 0, .9, .6});
    const auto onStrip = [&] { return areaOf(panel(d, 0)).translated(layOut(d)[0].rect.topLeft()); };
    const QRectF there = onStrip();
    resize(d, 0, Qt::BottomEdge, {0, .3}, false);
    expectNear(onStrip(), there);
    EXPECT_EQ(said(d, 0, Script::k_area), "0% 0% 90% 60%");
    resize(d, 0, Qt::LeftEdge | Qt::TopEdge, {.1, .2}, false);
    expectNear(onStrip(), there);

    const QRectF held = areaOf(panel(d, 0));
    move(d, 0, {.05, .3}, false);
    expectNear(areaOf(panel(d, 0)), held);
    Frame wider = layOut(d)[0].frame;
    wider.width += .05;
    setFrame(d, 0, wider);
    expectNear(areaOf(panel(d, 0)), held);

    Script::Text fitted = panel(d, 0);
    setArea(fitted, {0, 0, wider.width, wider.height});
    EXPECT_TRUE(Script::valueOf(fitted.scene.meta, Script::k_area).isEmpty());

    Script::Document none = script("<panel/>");
    resize(none, 0, Qt::BottomEdge, {0, .3}, false);
    EXPECT_EQ(panel(none, 0).scene, Script::Scene{}) << "no scene, nothing of one";
}

/**
 * \brief A panel given a scene sees it as the nearest panel above with the same one: its shot, light, versions and hidden
 *        things, but in its own frame; with none above it says the file alone. A start leaves the light and what is hidden.
 */
TEST(SceneView, APanelBeginsAsTheOneAboveWithTheSameScene)
{
    Script::Document d = script(R"(<panel><scene file="a.glb" at="1 2 3" yaw="10" takes-in="40" sun="no" area="0% 0% 50% 50%"><hidden>wall</hidden></scene></panel>
                                   <panel><scene file="b.glb"/></panel><panel/><panel/>)");
    EXPECT_EQ(sceneAbove(d, 2), 1);
    EXPECT_EQ(sceneAbove(d, 2, "a.glb"), 0);
    EXPECT_EQ(sceneAbove(d, 0), -1);
    setScene(d, 2, "a.glb");
    EXPECT_EQ(said(d, 2, Script::k_at), "1 2 3");
    EXPECT_EQ(said(d, 2, Script::k_area), "");
    EXPECT_EQ(panel(d, 2).scene.hidden, QStringList{"wall"});
    setScene(d, 3, "c.glb");
    EXPECT_EQ(panel(d, 3).scene.meta.size(), 1);
    takeScene(d, 3, 1);
    EXPECT_EQ(panel(d, 3).scene.file(), "b.glb");
    startScene(d, 2, QLatin1StringView("low"));
    EXPECT_EQ(panel(d, 2).scene.meta, (Script::Entries{{Script::Entry::Kind::Pair, "file", "a.glb"}, {Script::Entry::Kind::Pair, "start", "low"},
                                                       {Script::Entry::Kind::Pair, "sun", "no"}}));
    EXPECT_EQ(panel(d, 2).scene.hidden, QStringList{"wall"});
    EXPECT_EQ(Script::read(Script::write(d)).document, d) << "as it is read back";
    setScene(d, 2, {});
    EXPECT_EQ(panel(d, 2).scene, Script::Scene{});
}

//! The script's words of a shot are the library's, in its units; a scene that says only its file is seen at eye level.
TEST(SceneView, TheShotIsWhatTheScriptSays)
{
    const glbsketch::Scene model = block();
    const Script::Document d = script(R"(<panel><scene file="a.glb" at="1 -2 1.5" yaw="20" pitch="-5" roll="3" lens="fisheye" takes-in="140" verticals="yes" sun="30 60" occlusion="60">
                                           <version of="door">open</version><hidden>block</hidden><unlit>candle</unlit></scene></panel>
                                         <panel><scene file="a.glb"/></panel><panel><scene file="a.glb" start="whole" takes-in="33"/></panel>)");
    const glbsketch::Shot shot = shotOf(panel(d, 0).scene, model, 1.5);
    EXPECT_FLOAT_EQ(shot.camera.at.y, -2);
    EXPECT_FLOAT_EQ(shot.camera.yaw, 20);
    EXPECT_FLOAT_EQ(shot.camera.pitch, -5);
    EXPECT_FLOAT_EQ(shot.camera.roll, 3);
    EXPECT_EQ(shot.camera.lens, glbsketch::Lens::Fisheye);
    EXPECT_FLOAT_EQ(shot.camera.width, 140);
    EXPECT_TRUE(shot.camera.keepVerticals && shot.light.sun && shot.light.sources.empty());
    EXPECT_DOUBLE_EQ(occlusionOf(panel(d, 0).scene), .6);
    EXPECT_DOUBLE_EQ(occlusionOf(panel(d, 1).scene), 0);
    EXPECT_FLOAT_EQ(shot.light.sunHeight, 60);
    EXPECT_EQ(shot.versions.at(0).version, "open");
    EXPECT_EQ(shot.hidden, std::vector<std::string>{"block"});

    const auto eye = glbsketch::startingShot(model, glbsketch::Start::EyeLevel, 1.5f), whole = glbsketch::startingShot(model, glbsketch::Start::Whole, 1.5f);
    EXPECT_FLOAT_EQ(shotOf(panel(d, 1).scene, model, 1.5).camera.at.y, eye.camera.at.y);
    EXPECT_FLOAT_EQ(shotOf(panel(d, 2).scene, model, 1.5).camera.at.y, whole.camera.at.y);
    EXPECT_FLOAT_EQ(shotOf(panel(d, 2).scene, model, 1.5).camera.width, 33);
}

/**
 * \brief What lies behind a frame is the same however much of it the frame shows: a thing keeps its place on the strip and
 *        its size, with each lens, in a frame larger than the camera's area, smaller, or beside its middle.
 */
TEST(SceneView, AFrameShowsWhatLiesBehindIt)
{
    const glbsketch::Scene model = block();
    constexpr int          k_scale = 1000;   // pixels to the strip's width
    constexpr int          k_off   = 3;      // of them, for the lines' width and rounding
    for (const char* lens : {"straight", "panorama", "fisheye"}) {
        const Script::Document d = script((QByteArray("<panel><scene file='a.glb' at='0 0 0' takes-in='60' lens='") + lens + "'/></panel>").constData());
        const Script::Scene&   scene = panel(d, 0).scene;
        // The block's upper half is crossed 50 pixels above the area's middle.
        const auto sides = [&](QRectF frame) {   // of the block on the strip; the area is 0.6 x 0.4 there, its corner at 0, 0
            const QImage image = pictureOf(shotOf(scene, model, 1.5), model, QRectF(-frame.topLeft(), QSizeF(.6, .4)), frame.size(),
                                           int(std::lround(frame.width() * k_scale)), {.fineness = 1});
            const auto [first, last] = inked(image, int(std::lround((.15 - frame.top()) * k_scale)));
            return std::pair{int(std::lround(frame.left() * k_scale)) + first, int(std::lround(frame.left() * k_scale)) + last};
        };
        const auto [left, right] = sides({0, 0, .6, .4});
        EXPECT_GT(right - left, 150) << lens;
        for (const QRectF& frame : {QRectF(-.2, -.1, .9, .7), QRectF(.05, .05, .5, .3), QRectF(0, -.3, .6, 1.0)}) {
            const auto [l, r] = sides(frame);
            EXPECT_NEAR(l, left, k_off) << lens << frame.left();
            EXPECT_NEAR(r, right, k_off) << lens << frame.left();
        }
        const auto [l, r] = sides({.3, 0, .3, .4});   // cut through its middle
        EXPECT_NEAR(r, right, k_off) << lens;
    }
    EXPECT_TRUE(pictureOf({}, model, {}, {1, 1}, 100, {}).isNull());
}

/**
 * \brief A shot written is the shot read, what is as usual left out; the file and its place behind the frame stay, and where it
 *        began from goes: the camera is its own now.
 */
TEST(SceneView, AShotIsWrittenAsItIsRead)
{
    const glbsketch::Scene model = block();
    const Script::Document d = script(R"(<panel><scene file="a.glb" at="1 -2 1.5" yaw="20" pitch="-5" roll="3" lens="fisheye" takes-in="140" verticals="yes" sun="30 60" occlusion="60" grid="0.25" area="1% 2% 30% 40%">
                                           <version of="door">open</version><hidden>block</hidden><unlit>candle</unlit></scene></panel>
                                         <panel><scene file="a.glb" start="whole" area="1% 2% 30% 40%"/></panel>)");
    Script::Scene scene = panel(d, 0).scene;
    setShot(scene, shotOf(scene, model, 1.5), model);
    EXPECT_EQ(scene, panel(d, 0).scene);

    Script::Scene begun = panel(d, 1).scene;
    const auto    whole = shotOf(begun, model, 1.5);
    setShot(begun, whole, model);
    EXPECT_EQ(begun.file(), "a.glb");
    EXPECT_TRUE(Script::valueOf(begun.meta, Script::k_start).isEmpty() && Script::valueOf(begun.meta, Script::k_sun).isEmpty());
    EXPECT_EQ(Script::valueOf(begun.meta, Script::k_area), "1% 2% 30% 40%");
    const auto again = shotOf(begun, model, 1.5);
    EXPECT_NEAR(again.camera.at.y, whole.camera.at.y, k_near);
    EXPECT_NEAR(again.camera.pitch, whole.camera.pitch, 0.01);
    EXPECT_NEAR(again.camera.width, whole.camera.width, 0.01);
    EXPECT_EQ(again.hidden, whole.hidden) << "the wall a start leaves out stays out";

    EXPECT_DOUBLE_EQ(gridOf(scene), 0.25);
    EXPECT_DOUBLE_EQ(gridOf(begun), 0.0);
    setGrid(begun, 1.5);
    EXPECT_EQ(Script::valueOf(begun.meta, Script::k_grid), "1.5");
    EXPECT_EQ(begun.meta.last().key, Script::k_area) << "in the order it is read back in";
    setOcclusion(begun, .4);
    EXPECT_EQ(begun.meta[begun.meta.size() - 3], (Script::Entry{Script::Entry::Kind::Pair, "occlusion", "40"})) << "before the grid and the area";
    setOcclusion(begun, 0.0);
    EXPECT_DOUBLE_EQ(occlusionOf(begun), 0.0);
    setGrid(begun, 0.0);
    EXPECT_TRUE(Script::valueOf(begun.meta, Script::k_grid).isEmpty());
}

/**
 * \brief What the scene's file says shines does so in every panel, but where the panel puts it out; what is put out and no thing
 *        of the file is told, and stays said.
 */
TEST(SceneView, TheThingsThatShineLightThePanel)
{
    GlbBuilder b;   // a shut room, the camera and a lamp in it
    const auto wall = [&](const char* name, const std::array<float, 3>& low, const std::array<float, 3>& high) { b.box(name, low, high); };
    wall("floor", {-3, -3, -2.1f}, {3, 9, -2});
    wall("ceiling", {-3, -3, 2}, {3, 9, 2.1f});
    wall("front", {-3, -3.1f, -2}, {3, -3, 2});
    wall("back", {-3, 9, -2}, {3, 9.1f, 2});
    wall("left", {-3.1f, -3, -2}, {-3, 9, 2});
    wall("right", {3, -3, -2}, {3.1f, 9, 2});
    wall("block", {-1, 4, -1}, {1, 5, 1});
    wall("lamp", {-.1f, 2, 1.6f}, {.1f, 2.2f, 1.8f});
    const Bytes      bytes = b.write();
    const QByteArray plain(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
    const auto       read  = [](const QByteArray& glb) { return glbsketch::Scene::read(std::as_bytes(std::span(glb.constData(), std::size_t(glb.size())))); };
    const auto       model = read(withMark(plain, "lamp", Mark::Light, true));

    Script::Document d = script(R"(<panel><scene file="a.glb" at="0 0 0"/></panel><panel><scene file="a.glb" at="0 0 0"><unlit>lamp</unlit><unlit>candle</unlit></scene></panel>)");
    const Script::Scene on = panel(d, 0).scene, off = panel(d, 1).scene;
    EXPECT_EQ(shotOf(on, model, 1.0).light.sources, std::vector<std::string>{"lamp"});
    EXPECT_TRUE(shotOf(off, model, 1.0).light.sources.empty());
    EXPECT_NE(describe(on), describe(off));
    EXPECT_EQ(missingFrom(off, model), QStringList{"candle"});
    EXPECT_EQ(Script::read(Script::write(d)).document, d);

    Script::Scene again = off;
    setShot(again, shotOf(off, model, 1.0), model);
    EXPECT_EQ(again.unlit, (QStringList{"lamp", "candle"}));
    auto shot = shotOf(off, model, 1.0);
    shot.light.sources = {"lamp"};
    setShot(again, shot, model);
    EXPECT_EQ(again.unlit, QStringList{"candle"});

    const auto drawn = [&](const Script::Scene& scene, double occlusion, bool& lit) {
        return pictureOf(shotOf(scene, model, 1.0), model, {0, 0, 1, 1}, {1, 1}, 200, {.fineness = 1, .occlusion = occlusion}, {}, &lit);
    };
    bool         lit = false, unlit = true;
    const QImage shaded = drawn(on, 0, lit), bare = drawn(off, 0, unlit), shut = drawn(off, 1, unlit), faint = drawn(off, .3, unlit);
    EXPECT_TRUE(lit);
    EXPECT_FALSE(unlit);
    const QPoint corner(46, 100), open(100, 100);   // on the back wall, 0.2 m from the left one; the block's front
    EXPECT_EQ(qGray(bare.pixel(corner)), 255) << "lines only";
    EXPECT_NE(shaded, bare);
    EXPECT_LT(qGray(shut.pixel(corner)), qGray(faint.pixel(corner)));
    EXPECT_LT(qGray(faint.pixel(corner)), 255);
    EXPECT_EQ(qGray(shut.pixel(open)), 255);
}

/**
 * \brief With the subject kept as large, a wider field of view brings the camera nearer to it and a narrower one farther: its
 *        front stays where it is in the picture, also beside the middle, looking down, and with the verticals kept.
 */
TEST(SceneView, TheSubjectKeepsItsSizeAsTheFieldOfViewChanges)
{
    const glbsketch::Scene model = block();
    constexpr int          k_off = 2;   // pixels
    for (const bool verticals : {false, true}) {
        glbsketch::Shot shot;
        shot.camera.at            = {0.6f, 0, verticals ? 1.f : 0.f};
        shot.camera.pitch         = verticals ? -12.f : 0.f;
        shot.camera.keepVerticals = verticals;
        const auto sides = [&](float width) {
            glbsketch::Shot seen = shot;
            seen.camera          = widenedAbout(shot.camera, width, {0, 4, 0});
            EXPECT_FLOAT_EQ(seen.camera.width, width);
            return inked(pictureOf(seen, model, {0, 0, 1, 1}, {1, 1}, 400, {.fineness = 1, .shade = false}), 200);
        };
        const auto [left, right] = sides(60);
        EXPECT_GT(right - left, 100);
        for (const float width : {35.f, 90.f}) {
            const auto [l, r] = sides(width);
            EXPECT_NEAR(l, left, k_off) << width << verticals;
            EXPECT_NEAR(r, right, k_off) << width << verticals;
        }
        EXPECT_GT(widenedAbout(shot.camera, 90, {0, 4, 0}).at.y, .5f);
        EXPECT_LT(widenedAbout(shot.camera, 35, {0, 4, 0}).at.y, -1.f);
    }
    glbsketch::Camera bent;
    bent.lens = glbsketch::Lens::Fisheye;
    EXPECT_FLOAT_EQ(widenedAbout(bent, 90, {0, 4, 0}).at.y, 0);
    EXPECT_FLOAT_EQ(widenedAbout({}, 90, {0, -4, 0}).at.y, 0) << "it is behind the camera";
}

//! A shot is about what is picked, else about the character it looks at most, one shown and in view; a wall in the middle is not it.
TEST(SceneView, AShotIsAboutAPerson)
{
    GlbBuilder b;
    b.box("wall", {-9, 9, -9}, {9, 10, 9});
    b.box("Mara@sits", {.5f, 4, -1}, {1.5f, 5, 1});
    b.box("Mara@stands", {-9, 4, -1}, {-8, 5, 1});
    b.box("Tom", {-2.5f, 4, -1}, {-1.5f, 5, 1});
    b.box("Ann", {-.5f, -5, -1}, {.5f, -4, 1});
    const Bytes bytes = b.write();
    QByteArray  file(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
    const auto  read = [](const QByteArray& glb) { return glbsketch::Scene::read(std::as_bytes(std::span(glb.constData(), std::size_t(glb.size())))); };
    glbsketch::Shot shot;
    EXPECT_FALSE(subjectOf(shot, read(file), {})) << "nobody is a character";
    for (const char* name : {"Mara", "Tom", "Ann"})
        file = withMark(file, name, Mark::Character, true);
    const auto model = read(file);
    EXPECT_FLOAT_EQ(subjectOf(shot, model, {})->x, 1) << "Mara, as she is shown";
    EXPECT_FLOAT_EQ(subjectOf(shot, model, "wall")->y, 9.5f);
    shot.hidden = {"Mara"};
    EXPECT_FLOAT_EQ(subjectOf(shot, model, "Mara")->x, -2) << "picked, but hidden";
    shot.hidden = {"Mara", "Tom"};
    EXPECT_FALSE(subjectOf(shot, model, {})) << "Ann is behind the camera";
}

//! The grid is in the picture when the scene says so, in squares of its size, paler than the ink.
TEST(SceneView, TheGridIsPartOfThePicture)
{
    const glbsketch::Scene model = block();
    glbsketch::Shot        shot;
    const auto             pale = [&](double grid) {
        const QImage image = pictureOf(shot, model, {0, 0, 1, 1}, {1, 1}, 200, {.fineness = 1, .shade = false, .grid = grid});
        int          count = 0;
        for (int x = 0; x < image.width(); ++x)
            count += qGray(image.pixel(x, 95)) > 100 && qGray(image.pixel(x, 95)) < 240;
        return count;
    };
    EXPECT_EQ(pale(0.0), 0);
    EXPECT_GT(pale(0.5), 0);
    EXPECT_GT(pale(0.2), pale(0.5));
}

//! A script names files of the scenes' folder, each told once, and none outside of it.
TEST(SceneView, AScriptNamesScenesOfTheFolderOnly)
{
    const Script::Document d = script(R"(<panel><scene file="a.glb"/></panel><panel/><panel><scene file="b.glb"/></panel><panel><scene file="a.glb"/></panel>)");
    EXPECT_EQ(scenesOf(d), (QStringList{"a.glb", "b.glb"}));
    EXPECT_EQ(scenePath("C:/w/scenes", "a.glb"), "C:/w/scenes/a.glb");
    EXPECT_EQ(scenePath("C:/w/scenes", "rooms/a.glb"), "C:/w/scenes/rooms/a.glb");
    for (const char* out : {"", "..", "../a.glb", "rooms/../../a.glb", "/a.glb"})
        EXPECT_TRUE(scenePath("C:/w/scenes", QString::fromLatin1(out)).isEmpty()) << out;
    EXPECT_TRUE(scenePath({}, "a.glb").isEmpty()) << "a workspace not saved has none";
}

/**
 * \brief The author says who is a character, and it is kept in the scene's file, in each version, beside what the file keeps
 *        already; taken back, the file is as it was. A name alone makes nobody one.
 */
TEST(SceneColours, ACharacterIsOneBecauseItsFileSaysSo)
{
    GlbBuilder b;
    const int  mesh = b.box({0, 0, 0}, {1, 1, 1});
    for (const char* name : {"wall", "Mara@sits", "Mara@stands", "character"})
        b.node(std::string("\"name\":\"") + name + "\",\"mesh\":" + std::to_string(mesh) + (name[5] == 's' ? ",\"extras\":{\"pose\":{\"head\":20.5}}" : ""));
    b.node("\"name\":\"odd\",\"mesh\":" + std::to_string(mesh) + ",\"extras\":[1]");
    const Bytes      bytes = b.write();
    const QByteArray file(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
    const auto       read = [](const QByteArray& glb) { return glbsketch::Scene::read(std::as_bytes(std::span(glb.constData(), std::size_t(glb.size())))); };
    EXPECT_TRUE(marked(read(file), Mark::Character).isEmpty());

    const QByteArray said = withMark(withMark(file, "Mara", Mark::Character, true), "wall", Mark::Character, true);
    EXPECT_EQ(marked(read(said), Mark::Character), (QStringList{"wall", "Mara"}));
    EXPECT_NE(read(said).objects()[1].extras.find("20.5"), std::string::npos) << "what was there stays";
    EXPECT_NE(read(said).objects()[2].extras.find("character"), std::string::npos) << "every version says it";
    EXPECT_EQ(withMark(withMark(said, "wall", Mark::Character, false), "Mara", Mark::Character, false), file);
    EXPECT_EQ(withMark(file, "nobody", Mark::Character, true), file);

    // What shines is said beside it, so that one thing may be both.
    const QByteArray lit = withMark(said, "Mara", Mark::Light, true);
    EXPECT_EQ(marked(read(lit), Mark::Light), QStringList{"Mara"});
    EXPECT_EQ(marked(read(lit), Mark::Character), (QStringList{"wall", "Mara"}));
    EXPECT_EQ(withMark(lit, "Mara", Mark::Light, false), said);
    EXPECT_THROW((void)withMark(file, "odd", Mark::Character, true), std::exception) << "what it keeps would be lost";
    EXPECT_THROW((void)withMark("glTF", "Mara", Mark::Character, true), std::exception);
}

/**
 * \brief A character has its own line and fill, the place its own, wherever they are; what stands before a character keeps the
 *        place's. Unfilled, the panel's background shows through, and with none the paper, or nothing on a page's file.
 */
TEST(SceneColours, EachIsDrawnInItsOwn)
{
    GlbBuilder b;   // from the camera: a low table, a person behind it, a wall
    b.box("table", {-2, 3, -2}, {2, 3.2f, -.3f});
    b.box("Mara", {-.5f, 4, -2}, {.5f, 4.4f, 1});
    b.box("wall", {-9, 8, -9}, {9, 9, 9});
    const Bytes      bytes = b.write();
    const QByteArray file  = withMark({reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())}, "Mara", Mark::Character, true);
    const auto       model = glbsketch::Scene::read(std::as_bytes(std::span(file.constData(), std::size_t(file.size()))));

    Script::Document d = script(R"(<panel><scene file="a.glb" at="0 0 0" sun="no"/></panel>)");
    setGuideColours(d, Qt::black, "#0000ff");
    setPerson(d, {"Mara", "#ff0000", "#00ff00"});
    EXPECT_EQ(Script::read(Script::write(d)).document, d);
    const auto picture = [&](bool clear) {
        return pictureOf(shotOf(panel(d, 0).scene, model, 1.0), model, {0, 0, 1, 1}, {1, 1}, 400,
                         {.shade = false, .colours = coloursOf(d, &panel(d, 0)), .clear = clear});
    };
    const auto has = [](const QImage& image, const QRect& in, QRgb colour) {
        for (int y = in.top(); y <= in.bottom(); ++y)
            for (int x = in.left(); x <= in.right(); ++x)
                if (image.pixel(x, y) == colour)
                    return true;
        return false;
    };
    // 60 degrees across 400 pixels: at 4 m her sides are 43 pixels from the middle, and the table's edge, at 3 m, 35 below it.
    const QRgb  red = qRgb(255, 0, 0), green = qRgb(0, 255, 0), blue = qRgb(0, 0, 255), white = qRgb(255, 255, 255);
    const QRect side(150, 170, 16, 20), edge(190, 230, 20, 10);
    QImage      image = picture(false);
    EXPECT_TRUE(has(image, side, red) && !has(image, side, blue)) << "her side";
    EXPECT_TRUE(has(image, edge, blue) && !has(image, edge, red)) << "the table's edge before her";
    EXPECT_EQ(image.pixel(200, 200), green);
    EXPECT_EQ(image.pixel(200, 260), white) << "the table";
    EXPECT_EQ(qAlpha(picture(true).pixel(200, 260)), 0);
    EXPECT_EQ(picture(true).pixel(200, 200), green);

    setPerson(d, {"Mara", "#ff0000", QColor()});
    EXPECT_EQ(picture(false).pixel(200, 200), white);
    EXPECT_EQ(qAlpha(picture(true).pixel(200, 200)), 0);
    const QString before = describe(coloursOf(d, &panel(d, 0)));
    setBackground(d.pages[0].texts[0], "#dfe8f0");
    EXPECT_NE(describe(coloursOf(d, &panel(d, 0))), before);
    EXPECT_EQ(picture(true).pixel(200, 200), qRgb(0xdf, 0xe8, 0xf0));

    // The usual colours are not written; a scene that cannot be read, or none, leaves the background on the page's file.
    setPerson(d, {"Mara"});
    setGuideColours(d, Qt::black, Qt::black);
    EXPECT_TRUE(d.characters.isEmpty() && d.chapter.isEmpty());
    Script::setValue(d.pages[0].meta, Script::k_cut, QStringLiteral("30%"), 0);
    const SceneLayer layer = sceneLayerOf(d, layOut(d)[0], pagesOf(d)[0], {}, nullptr, true);
    EXPECT_EQ(layer.image.size(), layer.place.size());
    EXPECT_EQ(layer.image.pixel(5, 5), qRgb(0xdf, 0xe8, 0xf0));
    EXPECT_EQ(std::ranges::count(layer.mask, 255), qsizetype(layer.mask.size()));
    setBackground(d.pages[0].texts[0], {});
    EXPECT_TRUE(Script::valueOf(d.pages[0].texts[0].meta, Script::k_background).isEmpty());
}

/**
 * \brief The characters apart, laid on the place, are the whole picture, their shadow on the place with them; the place alone is as
 *        if nobody were there. With nobody to see there is one picture.
 */
TEST(SceneColours, TheCharactersComeApart)
{
    GlbBuilder b;   // from a little above: a person on a floor, behind a low table
    b.box("floor", {-9, 0, -2.1f}, {9, 20, -2});
    b.box("table", {-2, 3, -2}, {2, 3.2f, -1.2f});
    b.box("Mara", {-.5f, 5, -2}, {.5f, 5.4f, 0});
    const Bytes      bytes = b.write();
    const QByteArray plain(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())), marked = withMark(plain, "Mara", Mark::Character, true);
    const auto       read  = [](const QByteArray& glb) { return glbsketch::Scene::read(std::as_bytes(std::span(glb.constData(), std::size_t(glb.size())))); };
    const auto       model = read(marked);
    glbsketch::Shot  shot;
    shot.camera.pitch = -20;
    shot.light.sunYaw = 120;
    SceneLook look{.grid = .5, .occlusion = .6, .colours = {.place = "#0000ff", .people = {{"Mara", "#ff0000", "#00ff00"}}}, .clear = true};
    const auto picture = [&](const glbsketch::Shot& seen) { return pictureOf(seen, model, {0, 0, 1, 1}, {1, 1}, 400, look); };
    const auto parted  = [&](const glbsketch::Shot& seen) { return partedPictureOf(seen, model, {0, 0, 1, 1}, {1, 1}, 400, look); };
    glbsketch::Shot nobody = shot;
    nobody.hidden          = {"Mara"};

    const Parted both = parted(shot);
    ASSERT_EQ(both.characters.size(), both.place.size());
    EXPECT_EQ(both.place, picture(nobody));
    look.clear = false;
    QImage laid = parted(shot).place.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    {
        QPainter painter(&laid);
        painter.drawImage(0, 0, both.characters);
    }
    const QImage  whole    = picture(shot), bare = picture(nobody);
    constexpr int k_shades = 3;   // rounding, twice
    int           unlike = 0, hers = 0, shadow = 0;
    for (int y = 0; y < whole.height(); ++y)
        for (int x = 0; x < whole.width(); ++x) {
            const QRgb a = laid.pixel(x, y), c = whole.pixel(x, y);
            unlike += std::max({std::abs(qRed(a) - qRed(c)), std::abs(qGreen(a) - qGreen(c)), std::abs(qBlue(a) - qBlue(c))}) > k_shades;
            const QRgb own = both.characters.pixel(x, y);
            hers += qAlpha(own) == 255 && qGreen(own) > 0;
            shadow += qAlpha(own) > 0 && qAlpha(own) < 128 && qBlue(own) > 0 && qRed(own) == 0 && bare.pixel(x, y) != c;
        }
    EXPECT_LT(unlike, whole.width() * whole.height() / 1000) << "only where her line crosses one of the place";
    EXPECT_GT(hers, 500);
    EXPECT_GT(shadow, 200) << "on the floor, in the place's colour";
    EXPECT_EQ(qAlpha(both.characters.pixel(200, 380)), 0) << "the table and the floor before her are the place's";

    look.clear = true;
    EXPECT_TRUE(parted(nobody).characters.isNull());
    EXPECT_EQ(parted(nobody).place, picture(nobody));
    const auto one = read(plain);
    EXPECT_TRUE(partedPictureOf(shot, one, {0, 0, 1, 1}, {1, 1}, 400, look).characters.isNull());
    EXPECT_TRUE(partedPictureOf(shot, one, {}, {1, 1}, 400, look).place.isNull());
}

/**
 * \brief On a page's file a panel's scene goes on round the frame, on the canvas, in the place's colour alone: in the frame it
 *        is what the panel shows, and the mask leaves that of it. A lens that cannot take in more gives less round it. The
 *        guide over it is clear in the frame, unless the scene could not be read.
 */
TEST(PageFiles, ASceneGoesOnRoundItsFrame)
{
    const glbsketch::Scene model = block();
    const Shape            shape;   // 1600 wide, 300 round it
    const QColor           k_blue(0x1f, 0x6f, 0xc4);
    constexpr int          k_off = 4;   // pixels, for the lines' width and rounding
    // The frame ends in the block's right half: its right side is on the page, beside the frame.
    const auto chapter = [&](const char* lens, const char* takesIn) {
        Script::Document d = script((QByteArray("<panel gap='20%' left='10%' width='50%' height='50%'>Told<scene file='a.glb' at='0 0 0' yaw='-12' takes-in='")
                                     + takesIn + "' lens='" + lens + "'/></panel>").constData());
        Script::setValue(d.pages[0].meta, Script::k_cut, QStringLiteral("30%"), 0);
        setGuideColours(d, Qt::black, k_blue);
        return d;
    };
    const Script::Document d     = chapter("straight", "40");
    const Page             page  = pagesOf(d)[0];
    const SceneLayer       layer = sceneLayerOf(d, layOut(d)[0], page, shape, &model, false);
    const QRect            frame(300 + 160, 300 + 320, 800, 800);   // 10 % and 20 % of 1600, inside the margins
    EXPECT_EQ(layer.place, frame.adjusted(-400, -400, 400, 400)) << "half of the frame's side, all round";
    ASSERT_EQ(layer.image.size(), layer.place.size());
    ASSERT_EQ(layer.image.format(), QImage::Format_RGBA8888);

    const auto seen = [&](int x, int y) { return layer.mask[std::size_t(y - layer.place.top()) * std::size_t(layer.place.width()) + std::size_t(x - layer.place.left())]; };
    EXPECT_EQ(layer.mask.size(), std::size_t(layer.place.width()) * std::size_t(layer.place.height()));
    EXPECT_EQ(std::ranges::count(layer.mask, 255), qsizetype(frame.width()) * frame.height());
    EXPECT_TRUE(seen(frame.left(), frame.top()) == 255 && seen(frame.right(), frame.bottom()) == 255);
    EXPECT_TRUE(seen(frame.left() - 1, frame.top()) == 0 && seen(frame.right(), frame.bottom() + 1) == 0);

    // A row through the block: its lines in the frame are where the panel's own picture has them.
    const int  row   = frame.center().y() + 40;
    const auto lines = [&](int from, int to) {
        std::pair<int, int> out{-1, -1};
        for (int x = from; x <= to; ++x)
            if (qAlpha(layer.image.pixel(x - layer.place.left(), row - layer.place.top())) > 200) {
                out.first  = out.first < 0 ? x : out.first;
                out.second = x;
            }
        return out;
    };
    const Script::Text& text = panel(d, 0);
    const QImage        own  = pictureOf(shotOf(text.scene, model, 1.0), model, areaOf(text), {.5, .5}, frame.width(), {.line = 3.0});
    const auto          in   = inked(own, row - frame.top());
    ASSERT_GE(in.first, 0);
    EXPECT_NEAR(lines(frame.left(), frame.right()).first, frame.left() + in.first, k_off);
    EXPECT_GT(lines(layer.place.left(), layer.place.right()).second, frame.right()) << "the block's other side, beside the frame";
    EXPECT_EQ(k_blue.rgb(), layer.image.pixel(lines(frame.left(), frame.right()).first - layer.place.left() + 1, row - layer.place.top()) | 0xff000000u);

    Script::Document covered = d;   // a frame over its lower half
    Script::Text&    other   = covered.pages[0].texts.emplace_back(Script::Text{{}, {}, true});
    setFrame(other, {.gap = -0.25, .left = 0.0, .width = 1.0, .height = 0.5});
    const auto shownRows = [&] { return std::ranges::count(sceneLayerOf(covered, layOut(covered)[0], pagesOf(covered)[0], shape, &model, false).mask, 255) / frame.width(); };
    EXPECT_EQ(shownRows(), frame.height() / 2);
    restack(covered, 0, true, true);
    EXPECT_EQ(shownRows(), frame.height());

    const Script::Document round = chapter("fisheye", "330");
    const QRect            less  = sceneLayerOf(round, layOut(round)[0], page, shape, &model, false).place;
    EXPECT_TRUE(less.contains(frame) && less.width() < layer.place.width());

    const auto told = [&](const QStringList& unread) {   // what is drawn low in the frame, where its description is
        const QImage guide = guideOf(d, page, shape, QFont(), unread);
        int          count = 0;
        for (int y = frame.bottom() - 150; y < frame.bottom() - 20; ++y)
            for (int x = frame.left() + 50; x < frame.right() - 50; ++x)
                count += qAlpha(guide.pixel(x, y)) > 0;
        return count;
    };
    EXPECT_EQ(told({}), 0);
    EXPECT_GT(told({"a.glb"}), 0);
}
