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

//! The guide's blue: told from ink at a glance, as a draughtsman's blue pencil is.
const QColor k_guide(0x1f, 0x6f, 0xc4);

const QString k_canvasKey(QStringLiteral("canvas")), k_panelsKey(QStringLiteral("panels")), k_frameKey(QStringLiteral("frame")),
    k_borderKey(QStringLiteral("border")), k_showsKey(QStringLiteral("shows")), k_wordsKey(QStringLiteral("words")),
    k_projectKey(QStringLiteral("project")), k_shaKey(QStringLiteral("sha256")), k_contentsKey(QStringLiteral("contents"));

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

bool samePanel(QJsonObject a, QJsonObject b)
{
    return sameFrame(a.take(k_frameKey).toArray(), b.take(k_frameKey).toArray()) && a == b;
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

QJsonObject contentsOf(const Script::Document& script, const Page& page, int width, const QString& canvas)
{
    const QList<Placed> placed = layOut(script);
    const double        top    = page.top.value_or(0.0);
    QJsonArray          panels;
    for (int p = page.first; p <= page.last; ++p) {
        const Script::Page& box  = script.pages[placed[p].page];
        const int           text = placed[p].text;
        const QRectF        r    = placed[p].rect;
        QJsonArray          frame, words;
        for (const double v : {r.left(), r.top() - top, r.width(), r.height()})
            frame.append(int(std::lround(v * width)));
        for (int t = text + 1; t < text + Script::panelSize(box, text); ++t)
            if (Script::valueOf(box.texts[t].meta, Script::k_keptOut) != Script::k_yes && !box.texts[t].text.isEmpty())
                words.append(Script::valueOf(box.texts[t].meta, Script::k_speaker) + u'\n' + box.texts[t].text);
        panels.append(QJsonObject{{k_frameKey, frame}, {k_borderKey, placed[p].frame.border}, {k_showsKey, box.texts[text].text}, {k_wordsKey, words}});
    }
    return {{k_canvasKey, canvas}, {k_panelsKey, panels}};
}

Changes changesOf(const QJsonObject& was, const QJsonObject& now)
{
    const QJsonArray before = was.value(k_panelsKey).toArray(), after = now.value(k_panelsKey).toArray();
    Changes          out;
    out.canvas = was.value(k_canvasKey) != now.value(k_canvasKey);
    out.count  = before.size() != after.size();
    for (int p = 0; !out.count && p < after.size(); ++p)
        if (!samePanel(before[p].toObject(), after[p].toObject()))
            out.panels.append(p);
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

QImage guideOf(const Script::Document& script, const Page& page, const Shape& shape, const QFont& font)
{
    QImage image(shape.width + shape.across(), page.height(shape.width).value_or(0) + shape.down(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        const QPointF       origin(shape.left, shape.top - page.top.value_or(0.0) * shape.width);
        const PanelPainter  panels{painter, script, font, origin, double(shape.width), {Qt::NoBrush, k_guide, k_guide}};
        const QList<Placed> placed = layOut(script);
        for (int p = page.first; p <= page.last; ++p)
            panels.drawPanel(placed[p], p + 1);
        for (int p = page.first; p <= page.last; ++p)
            panels.drawWords(placed[p]);
    }
    image.convertTo(QImage::Format_RGBA8888);
    return image;
}

Misfits misfitsOf(const Script::Document& script, const Shape& shape, const QList<std::pair<QString, QSize>>& strip)
{
    const QList<Page> pages = pagesOf(script);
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
        if (!boxes.contains(b) && !script.pages[b].texts.isEmpty())   // an empty one may be there for a page just added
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
