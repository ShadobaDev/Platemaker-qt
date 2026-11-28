#include "svg.hpp"

#include "composition.hpp"
#include "geometry.hpp"
#include "renderlist.hpp"
#include "styles.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainterPath>
#include <QRectF>
#include <QStringList>
#include <QPointF>
#include <QXmlStreamReader>

#include <cmath>

#include <platemaker/models/strip_overlay.hpp>   // k_maskCoverageClass: what a mask object's file covers

namespace Svg {

namespace {

//! Decimal places for a value the composition is read back from: Render::k_valueDecimals.
constexpr int k_valuePrecision = Render::k_valueDecimals;

QString num(qreal v, int precision = Render::k_coordinateDecimals)
{
    return Render::number(v, precision);
}

QString pt(const QPointF& p)
{
    return num(p.x()) + QLatin1Char(' ') + num(p.y());
}

/**
 * \brief A QPainterPath as SVG path data. Qt paths hold only moves, lines and cubics, so this is total.
 *
 * **Every subpath is closed with its own Z**, not just the last one. That matters for stroking rather
 * than filling: SVG fills an open subpath as if it were closed, but strokes it as an open line, so a
 * shape with more than one contour — a united silhouette with a hole, or any glyph with a counter —
 * would come out with a visible gap in its outline.
 */
QString pathData(const QPainterPath& path)
{
    QString d;
    d.reserve(path.elementCount() * 12);
    bool open = false;   // a subpath has been started and not yet closed

    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        switch (e.type) {
        case QPainterPath::MoveToElement:
            if (open)
                d += QLatin1String("Z ");
            d += QLatin1String("M") + pt(e);
            open = true;
            break;
        case QPainterPath::LineToElement:
            d += QLatin1String("L") + pt(e);
            break;
        case QPainterPath::CurveToElement:
            // A cubic is stored as the control point followed by two CurveToData elements; consume all
            // three here so the loop does not emit them as stray commands.
            d += QLatin1String("C") + pt(e);
            if (i + 2 < path.elementCount()) {
                d += QLatin1Char(' ') + pt(path.elementAt(i + 1))
                   + QLatin1Char(' ') + pt(path.elementAt(i + 2));
                i += 2;
            }
            break;
        case QPainterPath::CurveToDataElement:
            break;   // consumed above
        }
        d += QLatin1Char(' ');
    }
    if (open)
        d += QLatin1Char('Z');
    return d.trimmed();
}

//! SVG spells QPainterPath's two fill rules this way.
QString fillRule(const QPainterPath& p)
{
    return p.fillRule() == Qt::WindingFill ? QStringLiteral("nonzero") : QStringLiteral("evenodd");
}

QString esc(const QString& s)
{
    QString o = s;
    o.replace(QLatin1Char('&'),  QLatin1String("&amp;"));    // first, or it double-escapes the rest
    o.replace(QLatin1Char('<'),  QLatin1String("&lt;"));
    o.replace(QLatin1Char('>'),  QLatin1String("&gt;"));
    o.replace(QLatin1Char('"'),  QLatin1String("&quot;"));
    o.replace(QLatin1Char('\''), QLatin1String("&apos;"));
    // A literal newline inside an attribute is normalised to a space by every XML parser, which would
    // silently join a bubble's lines on reload. Encode it.
    o.replace(QLatin1Char('\n'), QLatin1String("&#10;"));
    o.replace(QLatin1Char('\r'), QString());
    return o;
}

//! `fill="#rrggbb"` plus an opacity attribute only when the colour is not fully opaque.
QString paint(const char* attr, const QColor& c)
{
    QString s = QLatin1String(attr) + QLatin1String("=\"") + c.name(QColor::HexRgb) + QLatin1Char('"');
    if (c.alpha() < 255)
        s += QLatin1Char(' ') + QLatin1String(attr) + QLatin1String("-opacity=\"")
           + num(c.alphaF()) + QLatin1Char('"');
    return s;
}

/**
 * \brief The `<defs>` block for @p p's pattern, or nothing for a solid Paint.
 *
 * In the user space of the whole drawing (`userSpaceOnUse`), which is the box's, so the grid is laid from
 * the box's corner as the painter's brush is (Painter::paintBrush()), from the same cell.
 */
QString patternDefs(const Paint& p, const QString& id)
{
    if (p.kind == Paint::Kind::Solid)
        return {};
    const Geometry::PatternCell cell = Geometry::patternCell(p);
    QString d;
    d += QStringLiteral("  <defs>\n");
    d += QStringLiteral("    <pattern id=\"%1\" patternUnits=\"userSpaceOnUse\" width=\"%2\" height=\"%2\" "
                        "patternTransform=\"rotate(%3)\">\n")
             .arg(id, num(cell.size), num(cell.angle));
    d += QStringLiteral("      <rect width=\"%1\" height=\"%1\" %2/>\n").arg(num(cell.size), paint("fill", p.colour));
    d += QStringLiteral("      <path d=\"%1\" fill-rule=\"nonzero\" %2/>\n")
             .arg(pathData(cell.marks), paint("fill", p.second));
    d += QStringLiteral("    </pattern>\n  </defs>\n");
    return d;
}

//! @p attr (`fill` or `stroke`) painted with @p p: its colour, or the pattern defined as @p id.
QString paintAttr(const char* attr, const Paint& p, const QString& id)
{
    if (p.kind == Paint::Kind::Solid)
        return paint(attr, p.colour);
    return QStringLiteral("%1=\"url(#%2)\"").arg(QLatin1String(attr), id);
}

} // namespace

// ---------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------

namespace {

//! The family a file records: the composition's own, or — for an empty one, "the default" — the default's name
//! on the machine that drew it. The outlines were set in that font, and a file that says so is one another
//! machine can recognise as missing it, rather than silently re-set in its own default.
QString fileFontFamily(const TextProperties& t)
{
    return t.family.isEmpty() ? Geometry::defaultFamily() : t.family;
}

/**
 * \brief The content's copy in the file, `<pm:content>` (its text the composition's content, contentOf()), with
 *        `pm:fontFallback` when the words were set in a stand-in.
 *
 * The family asked for is kept whatever happened; the fallback says what the outlines were actually set
 * in when that family was not installed, so the file can be re-set once it is (MainWindow's heal). It says
 * what this file's drawing is, not what the bubble is, so it is the file's, not the content's.
 */
QString contentElement(const Composition& c)
{
    QString out = QStringLiteral("  <pm:content");
    // One stand-in names the file as set in one: the machine's default, the same for every words that needed it.
    for (const Words& w : c.words)
        if (const QString fallback = Geometry::fontFallback(w); !fallback.isEmpty()) {
            out += QStringLiteral(" pm:fontFallback=\"") + esc(fallback) + QLatin1Char('"');
            break;
        }
    // Element text, not an attribute: only what would end it or start markup is escaped, so the JSON reads.
    // A mask object's Hued is the editor's view and nothing the render reads: kept out, so toggling it leaves the
    // file, and its hash, as they were.
    Composition written = c;
    if (written.mask)
        written.mask->hued = false;
    QString text = contentOf(written);
    text.replace(QLatin1Char('&'), QLatin1String("&amp;"));   // first, or it double-escapes the rest
    text.replace(QLatin1Char('<'), QLatin1String("&lt;"));
    text.replace(QLatin1Char('>'), QLatin1String("&gt;"));
    return out + QLatin1Char('>') + text + QStringLiteral("</pm:content>\n");
}

/**
 * \brief @p ink as the value of @p attr (`fill` or `stroke`): its pattern, or a colour.
 */
QString inkAttr(const char* attr, const Render::Ink& ink)
{
    return ink.patternId.isEmpty() ? paint(attr, ink.paint.colour) : paintAttr(attr, ink.paint, ink.patternId);
}

//! One filter primitive on its line, its children (a transfer function) inside it.
QString primitive(const Render::Primitive& p)
{
    QString s = QLatin1Char('<') + p.tag;
    for (const auto& [name, value] : p.attrs)
        s += QLatin1Char(' ') + name + QLatin1String("=\"") + value + QLatin1Char('"');
    if (p.children.isEmpty())
        return s + QLatin1String("/>");
    s += QLatin1Char('>');
    for (const Render::Primitive& c : p.children)
        s += primitive(c);
    return s + QLatin1String("</") + p.tag + QLatin1Char('>');
}

//! @p list's definitions, each a `<defs>` block of its own, in order.
QString defsOf(const Render::List& list)
{
    QString d;
    for (const Render::Def& def : list.defs) {
        if (def.pattern) {
            d += patternDefs(*def.pattern, def.id);
        } else if (def.filter) {
            d += QStringLiteral("  <defs>\n    <filter id=\"%1\" %2>\n").arg(def.id, def.filter->region);
            for (const Render::Primitive& p : def.filter->primitives)
                d += QLatin1String("      ") + primitive(p) + QLatin1Char('\n');
            d += QStringLiteral("    </filter>\n  </defs>\n");
        }
    }
    return d;
}

QString itemsOf(const QList<Render::Item>& items, const QString& indent);

//! One item at @p indent: a path (a clip it needs first), a group (a mask it needs first) or a picture.
QString itemOf(const Render::Item& i, const QString& indent)
{
    QString out;
    switch (i.kind) {
    case Render::Item::Kind::Image:
        return indent + QStringLiteral("<image x=\"0\" y=\"0\" width=\"%1\" height=\"%2\" "
                                       "xlink:href=\"data:%3;base64,%4\"/>\n")
                            .arg(num(i.size.width()), num(i.size.height()), i.mime,
                                 QString::fromLatin1(i.picture.toBase64()));
    case Render::Item::Kind::Group:
        if (!i.mask.isEmpty())
            out += indent + QStringLiteral("<mask id=\"%1\" x=\"-25%\" y=\"-25%\" width=\"150%\" height=\"150%\">"
                                           "<path d=\"%2\" fill-rule=\"%3\" fill=\"white\" filter=\"url(#%4)\"/></mask>\n")
                                .arg(i.maskId, pathData(i.mask), fillRule(i.mask), i.maskFilter);
        out += indent + QLatin1String("<g");
        if (i.opacity < 1.0)
            out += QStringLiteral(" opacity=\"%1\"").arg(num(i.opacity));
        if (!i.filter.isEmpty())
            out += QStringLiteral(" filter=\"url(#%1)\"").arg(i.filter);
        if (!i.mask.isEmpty())
            out += QStringLiteral(" mask=\"url(#%1)\"").arg(i.maskId);
        out += QLatin1String(">\n") + itemsOf(i.children, indent + QLatin1String("  ")) + indent
             + QLatin1String("</g>\n");
        return out;
    case Render::Item::Kind::Path:
        break;
    }
    if (!i.clip.isEmpty())
        out += indent + QStringLiteral("<clipPath id=\"%1\"><path d=\"%2\" clip-rule=\"%3\"/></clipPath>\n")
                            .arg(i.clipId, pathData(i.clip), fillRule(i.clip));
    out += indent + QStringLiteral("<path d=\"%1\"").arg(pathData(i.path));
    if (i.fill)
        out += QStringLiteral(" fill-rule=\"%1\" %2")
                   .arg(i.nonzero ? QStringLiteral("nonzero") : fillRule(i.path), inkAttr("fill", *i.fill));
    else
        out += QLatin1String(" fill=\"none\"");
    if (i.stroke)
        out += QStringLiteral(" %1 stroke-width=\"%2\" stroke-linejoin=\"round\"%3")
                   .arg(inkAttr("stroke", *i.stroke), num(i.strokeWidth),
                        i.roundCap ? QStringLiteral(" stroke-linecap=\"round\"") : QString());
    else if (i.bleed > 0.0 && i.fill)
        out += QStringLiteral(" %1 stroke-width=\"%2\" stroke-linejoin=\"round\"")
                   .arg(inkAttr("stroke", *i.fill), num(2.0 * i.bleed));
    if (!i.filter.isEmpty())
        out += QStringLiteral(" filter=\"url(#%1)\"").arg(i.filter);
    if (!i.clipId.isEmpty())
        out += QStringLiteral(" clip-path=\"url(#%1)\"").arg(i.clipId);
    return out + QLatin1String("/>\n");
}

QString itemsOf(const QList<Render::Item>& items, const QString& indent)
{
    QString out;
    for (const Render::Item& i : items)
        out += itemOf(i, indent);
    return out;
}

//! The ids of a mask's definitions.
const QString k_maskId        = QStringLiteral("pm-mask");
const QString k_maskFadeId    = QStringLiteral("pm-mask-fade");
const QString k_maskClipId    = QStringLiteral("pm-mask-clip");
const QString k_maskBlurId    = QStringLiteral("pm-mask-blur");

/**
 * \brief @p c's mask defined over @p area (the viewBox) as k_maskId, or nothing without one.
 *
 * A luminance mask: white keeps, black hides. Its region is black, or its shades (Geometry::maskShades(): its
 * line's gradient, or its cross's, quarter by quarter, linear and radial, or an Edge fade's bands, each a grey), or
 * with a pattern or a zigzag black where it hides and the pattern's marks white over it (Geometry::maskMarks()). Kept
 * inside (Mask::keepInside), black and white swap: the whole viewBox black, the region white. The mask covers the
 * whole viewBox in user space, so it is not cut at the region's box, as SVG's default regions (the element's box and
 * a tenth round it) would.
 */
QString maskDefs(const Composition& c, const QRectF& area)
{
    if (!c.mask)
        return {};
    const QPainterPath region = Geometry::maskOutline(*c.mask, c.seed);
    if (region.isEmpty())
        return {};
    const QString box = QStringLiteral("x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\"")
                            .arg(num(area.left()), num(area.top()), num(area.width()), num(area.height()));
    QString d = QStringLiteral("  <defs>\n");
    // What hides and what keeps: black and white, or the other way round to keep what is inside.
    const QString hide = c.mask->keepInside ? QStringLiteral("white") : QStringLiteral("black");
    const QString keep = c.mask->keepInside ? QStringLiteral("black") : QStringLiteral("white");
    // The fade: a pattern's marks over where it hides, or its shades (Geometry::maskShades()), each solid or a
    // gradient of its own, from how much it hides at the gradient's start to how much at its end.
    const auto colourOf = [&](qreal hidden) { return hidden >= 0.5 ? hide : keep; };
    QString shapes;
    const Geometry::MaskMarks marks = Geometry::maskMarks(*c.mask, c.seed);
    QString filter;
    if (const qreal sigma = Geometry::maskBlur(*c.mask); sigma > 0.0) {
        // A Smooth Edge: the region, blurred across its outline, not cut to it.
        d += QStringLiteral("    <filter id=\"%1\" filterUnits=\"userSpaceOnUse\" %2>"
                            "<feGaussianBlur stdDeviation=\"%3\"/></filter>\n")
                 .arg(k_maskBlurId, box, num(sigma));
        filter = QStringLiteral(" filter=\"url(#%1)\"").arg(k_maskBlurId);
        shapes = QStringLiteral("<path d=\"%1\" fill-rule=\"%2\" fill=\"%3\"/>")
                     .arg(pathData(region), fillRule(region), hide);
    } else if (!marks.hidden.isEmpty()) {
        shapes = QStringLiteral("<path d=\"%1\" fill-rule=\"%2\" fill=\"%3\"/>")
                     .arg(pathData(marks.hidden), fillRule(marks.hidden), hide);
        if (!marks.shown.isEmpty())   // a zigzag has none
            shapes += QStringLiteral("<path d=\"%1\" fill-rule=\"nonzero\" fill=\"%2\"/>").arg(pathData(marks.shown), keep);
    } else {
        int n = 0;
        for (const Geometry::MaskShade& s : Geometry::maskShades(*c.mask, c.seed)) {
            QString fill = colourOf(s.from);
            const QString id = QStringLiteral("%1-%2").arg(k_maskFadeId).arg(n++);
            if (s.kind == Geometry::MaskShade::Kind::Linear) {
                d += QStringLiteral("    <linearGradient id=\"%1\" gradientUnits=\"userSpaceOnUse\" "
                                    "x1=\"%2\" y1=\"%3\" x2=\"%4\" y2=\"%5\">"
                                    "<stop offset=\"0\" stop-color=\"%6\"/><stop offset=\"1\" stop-color=\"%7\"/>"
                                    "</linearGradient>\n")
                         .arg(id, num(s.line.x1()), num(s.line.y1()), num(s.line.x2()), num(s.line.y2()),
                              colourOf(s.from), colourOf(s.to));
                fill = QStringLiteral("url(#%1)").arg(id);
            } else if (s.kind == Geometry::MaskShade::Kind::Radial) {
                // A unit circle at the origin, scaled to the ends' ellipse and moved to its centre.
                d += QStringLiteral("    <radialGradient id=\"%1\" gradientUnits=\"userSpaceOnUse\" cx=\"0\" cy=\"0\" r=\"1\" "
                                    "gradientTransform=\"matrix(%2 0 0 %3 %4 %5)\">"
                                    "<stop offset=\"0\" stop-color=\"%6\"/><stop offset=\"%8\" stop-color=\"%6\"/>"
                                    "<stop offset=\"1\" stop-color=\"%7\"/></radialGradient>\n")
                         .arg(id, num(s.axes.width()), num(s.axes.height()), num(s.centre.x()), num(s.centre.y()),
                              colourOf(s.from), colourOf(s.to), num(s.start));
                fill = QStringLiteral("url(#%1)").arg(id);
            }
            // Unsmoothed: where two meet their tone is the same, and smoothed edges would leave a seam there.
            shapes += QStringLiteral("<path d=\"%1\" fill-rule=\"%2\" fill=\"%3\" shape-rendering=\"crispEdges\"/>")
                          .arg(pathData(s.area), fillRule(s.area), fill);
        }
        // ...and the whole cut to the region, smoothed.
        d += QStringLiteral("    <clipPath id=\"%1\"><path d=\"%2\" clip-rule=\"%3\"/></clipPath>\n")
                 .arg(k_maskClipId, pathData(region), fillRule(region));
        shapes = QStringLiteral("<g clip-path=\"url(#%1)\">%2</g>").arg(k_maskClipId, shapes);
    }
    const QString hidden = QStringLiteral("<g%1>%2</g>").arg(filter, shapes);
    d += QStringLiteral("    <mask id=\"%1\" maskUnits=\"userSpaceOnUse\" %2><rect %2 fill=\"%4\"/>%3</mask>\n")
             .arg(k_maskId, box, hidden, keep);
    return d + QStringLiteral("  </defs>\n");
}

//! The group everything is drawn in: masked by @p c's mask when it has one (maskDefs()).
QString contentGroup(const Composition& c)
{
    return c.mask ? QStringLiteral("  <g mask=\"url(#%1)\">\n").arg(k_maskId) : QStringLiteral("  <g>\n");
}

} // namespace

QByteArray write(const Composition& c, const QByteArray& picture, const QString& mime)
{
    if (frameOf(c).isEmpty())
        return {};

    // **A picture with words over it.** The geometry is the picture's own box — no tails to reach past
    // it — so the viewBox is the box, and the lettering is laid out in it exactly as a shapeless
    // object's is (textSafeArea() gives the whole box when there is no silhouette of ours).
    if (c.picture) {
        if (picture.isEmpty() || mime.isEmpty())
            return {};
        const QSize        size  = c.picture->size;
        const Render::List words = Render::lettering(c, Geometry::textOutlines(c), Geometry::textFillsOf(c));

        QString svg;
        svg += QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" "
                              "xmlns:xlink=\"http://www.w3.org/1999/xlink\" xmlns:pm=\"%1\"\n"
                              "     width=\"%2\" height=\"%3\" viewBox=\"0 0 %2 %3\">\n")
                   .arg(QLatin1String(k_pmNamespace))
                   .arg(num(size.width()), num(size.height()));
        svg += defsOf(words) + maskDefs(c, QRectF(QPointF(), QSizeF(size)));

        // The same content every file of ours carries, so an import can tell it is ours (see read).
        svg += contentElement(c);
        svg += contentGroup(c);

        Render::Item image;
        image.kind    = Render::Item::Kind::Image;
        image.picture = picture;
        image.mime    = mime;
        image.size    = QSizeF(size);
        svg += itemOf(image, QStringLiteral("    "));
        svg += itemsOf(words.items, QStringLiteral("    "));

        svg += QLatin1String("  </g>\n</svg>\n");
        return svg.toUtf8();
    }

    // The viewBox is the composition's *drawn* extent, not its balloon: a tail may reach above or left of
    // the balloon, and SVG takes a negative viewBox origin natively — so the file itself carries the
    // offset and the placement stays a plain top-left. width/height are that extent, so the library
    // rasterises it 1:1 at scale 1.0.
    const QRectF bounds = Geometry::bounds(c);
    if (bounds.isEmpty())
        return {};

    QString svg;
    svg += QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:pm=\"%1\"\n"
                          "     width=\"%2\" height=\"%3\" viewBox=\"%4 %5 %2 %3\">\n")
               .arg(QLatin1String(k_pmNamespace))
               .arg(num(bounds.width()), num(bounds.height()),
                    num(bounds.left()),  num(bounds.top()));

    // **A mask object** draws what it covers, black, as opaque as it hides: its own mask's definition with black and
    // white swapped (so its fade and its transition are the object mask's), laid on a black rect. Hidden
    // under the library's coverage class, so only a library that knows masks sees it; anything else, a transparent
    // image.
    if (isMaskObject(c)) {
        Composition covered      = c;
        covered.mask->keepInside = !c.mask->keepInside;
        svg += maskDefs(covered, bounds);
        svg += contentElement(c);
        svg += QStringLiteral("  <g class=\"%1\" opacity=\"0\">\n"
                              "    <rect x=\"%2\" y=\"%3\" width=\"%4\" height=\"%5\" fill=\"black\" mask=\"url(#%6)\"/>\n"
                              "  </g>\n</svg>\n")
                   .arg(QLatin1String(Platemaker::Models::k_maskCoverageClass), num(bounds.left()), num(bounds.top()),
                        num(bounds.width()), num(bounds.height()), k_maskId);
        return svg.toUtf8();
    }

    // **A censor that obscures** draws its body black, hidden under the library's coverage class, as a mask object
    // draws what it covers: only a library that knows censors sees it, and pixelates or blurs the strip there. A Solid
    // one is drawn as its balloon.
    const bool obscures = isCensor(c) && c.censor->effect != Censor::Effect::Solid;
    std::optional<Balloon> drawn = c.balloon;
    if (obscures) {
        drawn->style.fill.fill        = Paint{};
        drawn->style.fill.fill.colour = Qt::black;
    }

    // The balloon and the words, as the painter draws them (renderlist.hpp); their definitions first.
    const QPainterPath silhouette = drawn ? Geometry::silhouette(*drawn, c.seed) : QPainterPath();
    const Render::List balloon    = drawn ? Render::balloon(*drawn, c.seed, silhouette) : Render::List();
    const Render::List words      = Render::lettering(c, Geometry::textOutlines(c), Geometry::textFillsOf(c));
    svg += defsOf(balloon) + defsOf(words) + maskDefs(c, bounds);

    // A copy of the bubble's content, in a namespace no renderer looks at: what *Import* reads to make this
    // file a bubble again in another workspace. Losing it leaves a perfectly good drawing that simply cannot be
    // re-typed — the intended degradation.
    svg += contentElement(c);
    if (obscures)
        svg += QStringLiteral("  <g class=\"%1\" opacity=\"0\">\n").arg(QLatin1String(Platemaker::Models::k_maskCoverageClass));
    svg += contentGroup(c);

    // Two groups: the balloon, and the lettering. The texture's filter hangs on the balloon's: a displacement
    // on the lettering would drag the words about with the outline.
    svg += itemsOf(balloon.items, QStringLiteral("    "));
    if (!words.items.isEmpty())
        svg += QLatin1String("    <g>\n") + itemsOf(words.items, QStringLiteral("      ")) + QLatin1String("    </g>\n");

    svg += QLatin1String("  </g>\n");
    if (obscures)
        svg += QLatin1String("  </g>\n");
    svg += QLatin1String("</svg>\n");
    return svg.toUtf8();
}

// ---------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------

Composition read(const QByteArray& svg, bool* ok)
{
    if (ok)
        *ok = false;

    QXmlStreamReader xml(svg);
    const QString    ns = QLatin1String(k_pmNamespace);

    while (!xml.atEnd()) {
        // The content's copy (contentElement()).
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.namespaceUri() == ns
            && xml.name() == QLatin1String("content"))
            return fromContent(xml.readElementText().toStdString(), ok);
    }
    return {};   // no content of ours — a hand-drawn or externally edited asset (ok stays false)
}

Composition::Map readOverlays(const std::vector<Platemaker::Models::StripOverlay>& overlays)
{
    Composition::Map map;
    for (const auto& o : overlays) {
        if (bool ok = false; !o.content.empty()) {
            const Composition a = fromContent(o.content, &ok);
            if (ok) {
                map.insert(QString::fromStdString(o.uid), a);
                continue;
            }
        }
        // No content: an overlay saved before it was kept with the overlay, read from its own file once.
        if (o.assetPath.empty())
            continue;
        QFile f(QString::fromStdString(o.assetPath));
        if (!f.open(QIODevice::ReadOnly))
            continue;   // missing asset: the overlay stays in the project and shows as unavailable

        bool              ok = false;
        const Composition a  = read(f.readAll(), &ok);
        if (ok)
            map.insert(QString::fromStdString(o.uid), a);
        // else: a flat asset (hand-drawn, or edited outside Platemaker). Deliberately left out of the
        // map — the caller draws it from the file and does not offer to re-type it.
    }
    return map;
}

// ---------------------------------------------------------------------------------------------------
// Writing an overlay file (moved from Project so a workspace can be repaired with no project open)
// ---------------------------------------------------------------------------------------------------

/**
 * \brief The media type of @p file, from its suffix — what a data URI has to declare.
 * \param file The file to determine the media type for.
 * \return The media type as a string.
 */
QString pictureMime(const QString& file)
{
    const QString ext = QFileInfo(file).suffix().toLower();
    if (ext == QLatin1String("png"))  return QStringLiteral("image/png");
    if (ext == QLatin1String("webp")) return QStringLiteral("image/webp");
    if (ext == QLatin1String("svg"))  return QStringLiteral("image/svg+xml");
    if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg"))
        return QStringLiteral("image/jpeg");
    return {};
}

/**
 * \brief Writes \p a into the workspace's overlays/ directory as an SVG.
 *
 * The file the library composites **is** the composition: the artwork every renderer can draw,
 * plus the editor's parameters in a namespace renderers ignore. There is no separate sidecar and no
 * intermediate raster.
 *
 * \param reusePath The file this overlay already owns, overwritten in place. Empty for a new overlay,
 *                  which is then named by content hash — that name is also what makes two identical
 *                  bubbles share one file, the same dedup the library's inventory performs.
 *
 * A bubble keeps **one** file for its lifetime. Naming every revision by its content instead would
 * leave one file per settled edit — a dozen in a single lettering session — and the reason to do that
 * has gone: the undo snapshot carries the full composition, so a previous rendering is regenerated
 * from it (see Project::rewriteOverlayAssets()) rather than recovered from a file kept alive for it.
 *
 * \return The asset's absolute path, or empty when it could not be written.
 */
QString writeFile(const QString& overlaysDir, const Composition& c, const QString& reusePath)
{
    // **A picture with nothing written on it is its own file.** There is nothing of ours to draw, so
    // generating one would be drawing our geometry over somebody's artwork — the mistake that once
    // stored a default balloon over an imported picture, in the one place that could still make it.
    // Its overlay points straight at the imported picture.
    if (c.picture) {
        const QString picture = overlaysDir + QLatin1Char('/') + c.picture->file;
        if (!lettered(c))
            return picture;

        // Lettered, so there *is* something of ours: a wrapper that embeds the picture and draws the
        // words over it. Written to a file of its own and **never over the picture** — `reusePath` is
        // deliberately ignored here, because for an artwork overlay that path may be the picture
        // itself, and the picture is the one thing in the workspace we did not make.
        QFile in(picture);
        if (!in.open(QIODevice::ReadOnly))
            return {};
        const QByteArray bytes = in.readAll();
        const QByteArray svg   = write(c, bytes, pictureMime(c.picture->file));
        if (svg.isEmpty())
            return {};

        const QString sha = QString::fromLatin1(
            QCryptographicHash::hash(svg, QCryptographicHash::Sha256).toHex()).left(16);
        const QString path = overlaysDir + QStringLiteral("/ovl-") + sha + QStringLiteral(".svg");
        if (QFile::exists(path))
            return path;
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return {};
        out.write(svg);
        return out.error() == QFile::NoError ? path : QString{};
    }

    const QByteArray svg = write(c);
    if (svg.isEmpty() || overlaysDir.isEmpty())
        return {};

    QString path = reusePath;
    if (path.isEmpty()) {
        // Hashed from the bytes about to be written, so the name matches what the library will hash
        // when it inventories the file — no scratch file needed, unlike the raster path's encode-then-hash.
        const QString sha = QString::fromLatin1(
            QCryptographicHash::hash(svg, QCryptographicHash::Sha256).toHex()).left(16);
        path = overlaysDir + QStringLiteral("/ovl-") + sha + QStringLiteral(".svg");
        if (QFile::exists(path))
            return path;               // same content, already stored
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return {};
    f.write(svg);
    return f.error() == QFile::NoError ? path : QString{};
}

QString bakedFontFallback(const QByteArray& svg)
{
    QXmlStreamReader xml(svg);
    const QString    ns = QLatin1String(k_pmNamespace);
    while (!xml.atEnd()) {
        // The content's element: the only place it goes.
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.namespaceUri() == ns
            && xml.name() == QLatin1String("content"))
            return xml.attributes().value(ns, QStringLiteral("fontFallback")).toString();
    }
    return {};
}

QString contentOf(const Composition& c)
{
    Composition stored = c;
    for (Words& w : stored.words)
        w.text.family = fileFontFamily(w.text);
    return QString::fromUtf8(QJsonDocument(toJson(stored)).toJson(QJsonDocument::Compact));
}

Composition fromContent(const std::string& content, bool* ok)
{
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(content));
    // A composition always says what words it has (toJson()); an object that does not is no content of ours.
    const bool ours = doc.isObject() && doc.object().contains(QStringLiteral("words"));
    if (ok)
        *ok = ours;
    return ours ? compositionFromJson(doc.object()) : Composition();
}

} // namespace Svg
