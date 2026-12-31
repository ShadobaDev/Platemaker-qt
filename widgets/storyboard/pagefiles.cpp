#include "pagefiles.hpp"

#include "panelpainter.hpp"

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <optional>

namespace Storyboard {

namespace {

//! A frame this many pixels from where it was is where it was: what rounding leaves.
constexpr int k_sameFramePx = 1;

constexpr double k_roundFrame = 0.5;           //!< So much of a frame's shorter side of its scene is drawn round it, on each side.
constexpr double k_sceneLine  = 3.0 / 1600;    //!< A scene's lines, of the strip's width: 3 px on one 1600 wide.

const QString k_canvasKey(QStringLiteral("canvas")), k_panelsKey(QStringLiteral("panels")), k_frameKey(QStringLiteral("frame")),
    k_borderKey(QStringLiteral("border")), k_showsKey(QStringLiteral("shows")),
    k_sceneKey(QStringLiteral("scene")), k_viewKey(QStringLiteral("view")), k_fileKey(QStringLiteral("file")), k_areaKey(QStringLiteral("area")),
    k_projectKey(QStringLiteral("project")), k_shaKey(QStringLiteral("sha256")), k_contentsKey(QStringLiteral("contents")),
    k_underKey(QStringLiteral("under")), k_coloursKey(QStringLiteral("colours")), k_guideKey(QStringLiteral("guide")), k_placeKey(QStringLiteral("place")),
    k_charactersKey(QStringLiteral("characters")), k_backgroundKey(QStringLiteral("background"));

//! A file's number, and the letter of one put in between.
struct Number
{
    int   number = 0;
    QChar letter;
};

//! The number in @p file's name; none in one named otherwise.
std::optional<Number> numberOf(const QString& file)
{
    static const QRegularExpression k_number(QStringLiteral("_(\\d+)([b-z]?)(?: \\(\\d+\\))?\\.psd$"),
                                             QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = k_number.match(file);
    if (!m.hasMatch())
        return std::nullopt;
    return Number{m.capturedView(1).toInt(), m.capturedLength(2) > 0 ? m.capturedView(2).at(0).toLower() : QChar()};
}

bool sameFrame(const QJsonArray& a, const QJsonArray& b)
{
    return a.size() == b.size() && std::equal(a.cbegin(), a.cend(), b.cbegin(), [](const QJsonValue& x, const QJsonValue& y) {
               return std::abs(x.toInt() - y.toInt()) <= k_sameFramePx;
           });
}

//! Whether two panels, or two scenes, are the same: the place @p key says within what rounding leaves, all else exactly.
bool sameBut(QJsonObject a, QJsonObject b, const QString& key)
{
    return sameFrame(a.take(key).toArray(), b.take(key).toArray()) && a == b;
}

}  // namespace

QStringList templatesFor(const Script::Document& script, const QString& stem)
{
    const QList<Page> pages = pagesOf(script);
    QStringList       files;
    QSet<QString>     taken;
    int               highest = 0;
    for (const Page& page : pages) {
        files << templateOf(script.pages[page.box]);
        taken.insert(files.last().toLower());
        if (const auto n = numberOf(files.last()))
            highest = std::max(highest, n->number);
    }
    int last = 0;
    for (int p = 0; p < files.size(); ++p) {
        if (files[p].isEmpty()) {
            std::optional<Number> next;
            for (int q = p + 1; q < files.size() && !next; ++q)
                next = numberOf(files[q]);
            const auto take = [&](int number, QChar letter) {
                const QString file = QStringLiteral("%1/%1_%2%3.psd").arg(stem).arg(number, 3, 10, QChar(u'0')).arg(letter.isNull() ? QString() : QString(letter));
                if (taken.contains(file.toLower()))
                    return false;
                taken.insert(file.toLower());
                files[p] = file;
                return true;
            };
            bool done = (!next || last + 1 < next->number) && take(last + 1, {});
            for (char16_t letter = u'b'; !done && letter <= u'z'; ++letter)
                done = take(last, letter);
            while (!done)
                done = take(++highest, {});
        }
        if (const auto n = numberOf(files[p])) {
            last    = n->number;
            highest = std::max(highest, last);
        }
    }
    return files;
}

QJsonObject contentsOf(const Script::Document& script, const Page& page, int width, const QString& canvas,
                       const std::function<QString(const QString&)>& bytesOf)
{
    const QList<Placed> placed = layOut(script);
    const double        top    = page.top.value_or(0.0);
    QJsonArray          panels;
    bool                staged = false;
    for (int p = page.first; p <= page.last; ++p) {
        const Script::Page& box  = script.pages[placed[p].page];
        const int           text = placed[p].text;
        const QRectF        r    = placed[p].rect;
        const auto          measured = [width](const QRectF& place) {
            QJsonArray out;
            for (const double v : {place.left(), place.top(), place.width(), place.height()})
                out.append(int(std::lround(v * width)));
            return out;
        };
        QJsonObject panel{{k_frameKey, measured(r.translated(0.0, -top))}, {k_borderKey, placed[p].frame.border}, {k_showsKey, box.texts[text].text}};
        if (const QColor background = coloursOf(script, &box.texts[text]).background; background.isValid())
            panel.insert(k_backgroundKey, background.name());
        const Script::Scene& scene = box.texts[text].scene;
        staged |= !scene.file().isEmpty();
        if (!scene.file().isEmpty())
            panel.insert(k_sceneKey, QJsonObject{{k_fileKey, scene.file()}, {k_viewKey, describe(scene)}, {k_areaKey, measured(areaOf(box.texts[text]))},
                                                 {k_shaKey, bytesOf ? bytesOf(scene.file()) : QString()}});
        QJsonArray under;   // those over it, by their places on the page
        for (const int other : over(placed, p))
            if (other >= page.first && other <= page.last)
                under.append(other - page.first);
        if (!under.isEmpty())
            panel.insert(k_underKey, under);
        panels.append(panel);
    }
    const Colours all = coloursOf(script);
    QJsonObject   colours{{k_guideKey, all.guide.name()}};
    if (staged) {
        // ponytail: every character's, whether these scenes have them or not: reading the scenes for it takes too long. Kept by the file's
        // hash, who is in it, when chapters of many characters are outdated for nothing.
        QJsonObject characters;
        for (const Colours::Person& p : all.people)
            characters.insert(p.name, p.line.name() + u' ' + (p.fill.isValid() ? p.fill.name() : QString(Script::k_no)));
        colours.insert(k_placeKey, all.place.name());
        colours.insert(k_charactersKey, characters);
    }
    return {{k_canvasKey, canvas}, {k_coloursKey, colours}, {k_panelsKey, panels}};
}

//! Whether @p a of @p before and @p b of @p after are as tall and show the same.
static bool samePage(const Script::Document& before, const Page& a, const Script::Document& after, const Page& b, int width)
{
    return a.height(width) == b.height(width) && !changesOf(contentsOf(before, a, width, {}), contentsOf(after, b, width, {})).any();
}

QList<int> pagesUnlike(const Script::Document& before, const Script::Document& after, int width)
{
    const QList<Page> had = pagesOf(before), has = pagesOf(after);
    QList<int>        out;
    for (int p = 0; p < had.size(); ++p)
        if (std::ranges::none_of(has, [&](const Page& page) { return page.first == had[p].first && samePage(before, had[p], after, page, width); }))
            out.append(p);
    return out;
}

QList<int> filesUnlike(const Script::Document& before, const Script::Document& after, int width)
{
    const QList<Page> had = pagesOf(before), has = pagesOf(after);
    QList<int>        out;
    for (int p = 0; p < had.size(); ++p) {
        const QString file = templateOf(before.pages[had[p].box]);
        if (file.isEmpty() || isDrawn(before.pages[had[p].box]))
            continue;
        const auto now = std::ranges::find_if(has, [&](const Page& page) { return templateOf(after.pages[page.box]) == file; });
        if (now == has.cend() || !samePage(before, had[p], after, *now, width))
            out.append(p);
    }
    return out;
}

Changes changesOf(const QJsonObject& was, const QJsonObject& now)
{
    const QJsonArray before = was.value(k_panelsKey).toArray(), after = now.value(k_panelsKey).toArray();
    Changes          out;
    out.canvas = was.value(k_canvasKey) != now.value(k_canvasKey);
    out.colours = was.value(k_coloursKey) != now.value(k_coloursKey);
    out.count  = before.size() != after.size();
    out.frames = out.count;
    for (int p = 0; !out.count && p < after.size(); ++p) {
        QJsonObject   a = before[p].toObject(), b = after[p].toObject();
        QJsonObject   had = a.take(k_sceneKey).toObject(), has = b.take(k_sceneKey).toObject();
        const QString file  = has.value(k_fileKey).toString();
        const bool    bytes = had.take(k_shaKey) == has.take(k_shaKey);
        out.frames |= !sameFrame(a.value(k_frameKey).toArray(), b.value(k_frameKey).toArray());
        if (!sameBut(a, b, k_frameKey))
            out.panels.append(p);
        else if (!sameBut(had, has, k_areaKey))
            out.views.append(p);
        else if (!bytes && !out.scenes.contains(file))
            out.scenes.append(file);
    }
    return out;
}

Records readRecords(const QString& folder)
{
    QFile   file(QDir(folder).filePath(k_records));
    Records out;
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonObject one = it.value().toObject();
        out.insert(it.key(), {one.value(k_projectKey).toString(), one.value(k_shaKey).toString(), one.value(k_contentsKey).toObject()});
    }
    return out;
}

bool writeRecords(const QString& folder, const Records& records)
{
    QJsonObject all;
    for (auto it = records.cbegin(); it != records.cend(); ++it)
        all.insert(it.key(), QJsonObject{{k_projectKey, it->project}, {k_shaKey, it->sha256}, {k_contentsKey, it->contents}});
    QSaveFile file(QDir(folder).filePath(k_records));
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(all).toJson()) >= 0 && file.commit();
}

QString freeBeside(const QString& folder, const QString& path)
{
    const QString kind = QFileInfo(path).suffix(), stem = path.chopped(kind.size() + 1);
    QString       at   = path;
    for (int n = 2; QFileInfo::exists(QDir(folder).filePath(at)); ++n)
        at = QStringLiteral("%1 (%2).%3").arg(stem).arg(n).arg(kind);
    return at;
}

//! The canvas of @p page, in pixels.
static QSize canvasOf(const Page& page, const Shape& shape)
{
    return {shape.width + shape.across(), page.height(shape.width).value_or(0) + shape.down()};
}

//! Where the strip's top left is on the canvas of @p page, in pixels.
static QPointF originOf(const Page& page, const Shape& shape)
{
    return {double(shape.left), shape.top - page.top.value_or(0.0) * shape.width};
}

//! The frame of @p placed on the canvas of @p page, in pixels.
static QRectF frameOn(const Page& page, const Shape& shape, const Placed& placed)
{
    return {originOf(page, shape) + placed.rect.topLeft() * shape.width, placed.rect.size() * shape.width};
}

QImage guideOf(const Script::Document& script, const Page& page, const Shape& shape, const QFont& font, const QStringList& unread)
{
    QImage image(canvasOf(page, shape), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QImage nothing(1, 1, QImage::Format_ARGB32_Premultiplied);   // of a scene: it is under the guide, on a layer of its own
    nothing.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto          sceneOf = [&](const Script::Text& panel, double) { return unread.contains(panel.scene.file()) ? ScenePicture{} : ScenePicture{nothing, {}, {}}; };
        const QColor        guide = coloursOf(script).guide;
        const PanelPainter  panels{painter, script, font, originOf(page, shape), double(shape.width), {Qt::NoBrush, guide, guide}, sceneOf};
        const QList<Placed> placed = layOut(script);
        for (const int p : stackOf(placed)) {
            if (p < page.first || p > page.last)
                continue;
            painter.setCompositionMode(QPainter::CompositionMode_Clear);   // what it covers
            painter.fillRect(frameOn(page, shape, placed[p]), Qt::black);
            painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
            panels.drawPanel(placed[p], p + 1);
        }
    }
    image.convertTo(QImage::Format_RGBA8888);
    return image;
}

SceneLayer sceneLayerOf(const Script::Document& script, const Placed& placed, const Page& page, const Shape& shape, const glbsketch::Scene* model,
                        bool apart)
{
    const Script::Text& panel  = script.pages[placed.page].texts[placed.text];
    const QRectF        area   = areaOf(panel);
    const QRect         canvas(QPoint(), canvasOf(page, shape));
    const QRect         frame  = frameOn(page, shape, placed).toRect() & canvas;
    const Colours       colours = coloursOf(script, &panel);
    SceneLayer          out;
    if (model) {   // as much round the frame as there is room for on the canvas, and as its lens can take in
        const auto shot = shotOf(panel.scene, *model, area.width() / area.height());
        QRectF     behindIt;
        QSizeF     size;
        for (int round = int(std::min(frame.width(), frame.height()) * k_roundFrame);; round /= 2) {
            out.place = frame.adjusted(-round, -round, round, round) & canvas;
            behindIt  = area.translated(QPointF(frame.topLeft() - out.place.topLeft()) / shape.width);
            size      = QSizeF(out.place.size()) / shape.width;
            if (round == 0 || behind(shot, behindIt, size).fits)
                break;
        }
        const SceneLook look{.grid = gridOf(panel.scene), .occlusion = occlusionOf(panel.scene), .line = k_sceneLine * shape.width, .colours = colours, .clear = true};
        Parted          parted;
        if (apart)
            parted = partedPictureOf(shot, *model, behindIt, size, out.place.width(), look);
        else
            parted.place = pictureOf(shot, *model, behindIt, size, out.place.width(), look);
        for (const auto& [from, to] : {std::pair{&parted.place, &out.image}, {&parted.characters, &out.characters}}) {
            if (from->isNull())
                continue;
            *to = from->size() == out.place.size() ? *from   // else it was too large to be drawn at once
                                                   : from->scaled(out.place.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            to->convertTo(QImage::Format_RGBA8888);
        }
    } else {
        out.place = frame;
        out.image = QImage(frame.size(), QImage::Format_RGBA8888);
        out.image.fill(colours.background.isValid() ? colours.background : QColor(Qt::transparent));
    }

    out.mask.assign(std::size_t(out.place.width()) * std::size_t(out.place.height()), 0);
    const auto fill = [&out](const QRect& onCanvas, uchar value) {
        const QRect r = (onCanvas & out.place).translated(-out.place.topLeft());
        for (int y = r.top(); y <= r.bottom(); ++y)
            std::fill_n(out.mask.begin() + qsizetype(y) * out.place.width() + r.left(), r.width(), value);
    };
    fill(frame, 255);
    const QList<Placed> panels = layOut(script);
    for (const int p : over(panels, panelAt(panels, placed.page, placed.text)))
        fill(frameOn(page, shape, panels[p]).toRect(), 0);
    return out;
}

bool isLeftOver(const Shape& canvas, const QList<Chapter>& chapters, const QList<QSize>& strip)
{
    bool drawnOn = false;
    for (const Chapter& chapter : chapters) {
        Shape like  = chapter.page;   // whatever its height and resolution
        like.height = canvas.height;
        like.dpi    = canvas.dpi;
        if (!(like == canvas))
            continue;
        if (canvas.height == chapter.page.height || chapter.heights.contains(canvas.height))
            return false;
        drawnOn = true;
    }
    return drawnOn && !strip.contains(QSize(canvas.width + canvas.across(), canvas.height + canvas.down()));
}

Misfits misfitsOf(const Script::Document& script, const Shape& shape, const QList<std::pair<QString, QSize>>& strip)
{
    QList<Page> pages = pagesOf(script);
    pages.removeIf([](const Page& page) { return !page.hasPanels(); });
    QList<QSize>      canvases;
    QSet<int>         boxes;
    for (const Page& page : pages) {
        const std::optional<int> height = page.height(shape.width);
        if (!height)
            return {};
        canvases.append({shape.width + shape.across(), *height + shape.down()});
        boxes.insert(page.box);
    }
    if (pages.isEmpty())
        return {};
    QSet<QString> apart;   // the strip's pages the storyboard never had
    for (int b = 0; b < script.pages.size(); ++b)
        // Those before its first page were drawn before it was begun; an empty one further on may be there for a page just added.
        if (!boxes.contains(b) && (b < pages.first().box || !script.pages[b].texts.isEmpty()))
            apart.insert(Script::valueOf(script.pages[b].meta, Script::k_pageId).toLower());
    Misfits out;
    int     compared = 0;
    for (int i = 0; i < strip.size(); ++i) {
        const auto& [id, size] = strip[i];
        if (apart.contains(id.toLower()))
            continue;
        ++compared;
        if (size.isValid() && !canvases.contains(size))
            out.sizes.append(i);
    }
    out.tooMany = std::max(0, compared - int(pages.size()));
    return out;
}

}  // namespace Storyboard
