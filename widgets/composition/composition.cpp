#include "composition.hpp"
#include "names.hpp"
#include "shapes.hpp"
#include "styles.hpp"

#include <QJsonArray>
#include <QObject>
#include <QRandomGenerator>

#include <algorithm>
#include <type_traits>

namespace {

// ---------------------------------------------------------------------------
// A field's value in the JSON, and back — one overload per type a group holds (fields.hpp). Reading
// falls back to the value already there, which for a fresh element is the struct's own default.
// ---------------------------------------------------------------------------

QJsonValue toJsonValue(int v) { return v; }
QJsonValue toJsonValue(bool v) { return v; }
QJsonValue toJsonValue(qreal v) { return v; }
QJsonValue toJsonValue(const QString& v) { return v; }
QJsonValue toJsonValue(const QColor& v) { return v.name(QColor::HexArgb); }
QJsonValue toJsonValue(ShapeProperties::Kind v) { return QLatin1String(shapeName(v)); }
QJsonValue toJsonValue(ShapeProperties::Edge v) { return QLatin1String(edgeName(v)); }
QJsonValue toJsonValue(Paint::Kind v) { return QLatin1String(patternName(v)); }
QJsonValue toJsonValue(StyleProperties::Line v) { return QLatin1String(lineName(v)); }
QJsonValue toJsonValue(TextureProperties::Kind v) { return QLatin1String(textureName(v)); }
QJsonValue toJsonValue(TailLook::Style v) { return QLatin1String(Geometry::tailStyleInfo(v).name); }
QJsonValue toJsonValue(TailLook::Tip v) { return QLatin1String(Geometry::tailTipInfo(v).name); }
//! Nodes as [x, y], or [x, y, type, inX, inY, outX, outY] for a Curve's node with handles, at full
//! precision: an undo step restores exactly what was there.
QJsonValue toJsonValue(const QList<ShapeNode>& v)
{
    QJsonArray arr;
    for (const ShapeNode& n : v) {
        QJsonArray node{n.at.x(), n.at.y()};
        if (!n.plain())
            for (const QJsonValue& f : {QJsonValue(QLatin1String(ShapeNode::typeName(n.type))), QJsonValue(n.in.x()),
                                        QJsonValue(n.in.y()), QJsonValue(n.out.x()), QJsonValue(n.out.y())})
                node.append(f);
        arr.append(node);
    }
    return arr;
}

void fromJsonValue(const QJsonValue& j, int& v) { v = j.toInt(v); }
void fromJsonValue(const QJsonValue& j, bool& v) { v = j.toBool(v); }
void fromJsonValue(const QJsonValue& j, qreal& v) { v = j.toDouble(v); }
void fromJsonValue(const QJsonValue& j, QString& v) { v = j.toString(v); }
void fromJsonValue(const QJsonValue& j, QColor& v)
{
    const QColor c(j.toString());
    if (c.isValid())
        v = c;
}
// An unknown or missing name reads as the reader's own fallback (Box, Clean, None).
void fromJsonValue(const QJsonValue& j, ShapeProperties::Kind& v) { v = shapeFromName(j.toString()); }
void fromJsonValue(const QJsonValue& j, ShapeProperties::Edge& v) { v = edgeFromName(j.toString()); }
void fromJsonValue(const QJsonValue& j, Paint::Kind& v) { v = patternFromName(j.toString()); }
void fromJsonValue(const QJsonValue& j, StyleProperties::Line& v) { v = lineFromName(j.toString()); }
void fromJsonValue(const QJsonValue& j, TextureProperties::Kind& v) { v = textureFromName(j.toString()); }
// A tail's style and tip: an unknown or missing name leaves the value as it is.
void fromJsonValue(const QJsonValue& j, TailLook::Style& v)
{
    for (int i = 0; i <= int(TailLook::k_lastStyle); ++i)
        if (j.toString() == QLatin1String(Geometry::tailStyleInfo(TailLook::Style(i)).name))
            v = TailLook::Style(i);
}
void fromJsonValue(const QJsonValue& j, TailLook::Tip& v)
{
    for (int i = 0; i <= int(TailLook::k_lastTip); ++i)
        if (j.toString() == QLatin1String(Geometry::tailTipInfo(TailLook::Tip(i)).name))
            v = TailLook::Tip(i);
}
void fromJsonValue(const QJsonValue& j, QList<ShapeNode>& v)
{
    if (!j.isArray())
        return;   // missing: the list already there stays
    v.clear();
    for (const QJsonValue& p : j.toArray()) {
        const QJsonArray f = p.toArray();
        if (f.size() == 2)
            v.append(ShapeNode(f[0].toDouble(), f[1].toDouble()));
        else if (f.size() == 7)
            v.append(ShapeNode({f[0].toDouble(), f[1].toDouble()}, {f[3].toDouble(), f[4].toDouble()},
                               {f[5].toDouble(), f[6].toDouble()}, ShapeNode::typeFromName(f[2].toString())));
    }
}

//! The sub-group a Nested field is in, for a field of a section (fields.hpp); void for any other field.
template <class M>
struct SectionOf
{
    using type = void;
};
template <class Group, class Sub, class T>
struct SectionOf<Fields::Nested<Group, Sub, T>>
{
    template <class S, class = void>
    struct Described : std::false_type {};
    template <class S>
    struct Described<S, std::void_t<decltype(S::section())>> : std::true_type {};
    //! A sub-group described by a section() (FlashParams…), not a Paint, whose fields stay the group's own.
    using type = std::conditional_t<Described<Sub>::value, Sub, void>;
};

/**
 * \brief Every field of \p g into \p j: a section's under the section's name, as an object of its own, leaving out
 *        those equal to the section's defaults (a reader takes the default for a key it does not find); every
 *        other field under its key, whatever its value.
 */
template <class Group>
QJsonObject groupToJson(const Group& g)
{
    QJsonObject j;
    Group::fields([&](const char* key, auto member) {
        using Sub = typename SectionOf<decltype(member)>::type;
        if constexpr (std::is_void_v<Sub>) {
            j.insert(QLatin1String(key), toJsonValue(Fields::at(g, member)));
        } else {
            static const Sub defaults{};
            const auto&      value = Fields::at(g, member);
            if (Fields::same(value, defaults.*member.inner))
                return;
            const QString name    = QLatin1String(Sub::section().name);
            QJsonObject   section = j.value(name).toObject();
            section.insert(QLatin1String(key), toJsonValue(value));
            j.insert(name, section);
        }
    });
    return j;
}

//! Every field of \p g out of \p j, groupToJson()'s way; a key \p j does not have leaves its field as it is.
template <class Group>
void groupFromJson(Group& g, const QJsonObject& j)
{
    Group::fields([&](const char* key, auto member) {
        using Sub = typename SectionOf<decltype(member)>::type;
        if constexpr (std::is_void_v<Sub>)
            fromJsonValue(j.value(QLatin1String(key)), Fields::at(g, member));
        else
            fromJsonValue(j.value(QLatin1String(Sub::section().name)).toObject().value(QLatin1String(key)),
                          Fields::at(g, member));
    });
}

//! A point as [x, y], and back; a value that is not one leaves @p v as it is.
QJsonArray pointToJson(const QPointF& p) { return {p.x(), p.y()}; }
void       pointFromJson(const QJsonValue& j, QPointF& v)
{
    const QJsonArray a = j.toArray();
    if (a.size() == 2)
        v = QPointF(a[0].toDouble(v.x()), a[1].toDouble(v.y()));
}

//! A tail; its anchor only when it is not the middle.
QJsonObject tailToJson(const Tail& t)
{
    QJsonObject j{
        {QStringLiteral("tip"),   pointToJson(t.tip)},
        {QStringLiteral("width"), t.baseWidth},
        {QStringLiteral("bend"),  t.bend},
        {QStringLiteral("look"),  groupToJson(t.look)},
    };
    if (t.anchor != Tail::k_centre)
        j.insert(QStringLiteral("anchor"), pointToJson(t.anchor));
    return j;
}

Tail tailFromJson(const QJsonObject& o)
{
    Tail t;
    pointFromJson(o.value(QStringLiteral("tip")), t.tip);
    t.baseWidth = o.value(QStringLiteral("width")).toDouble(t.baseWidth);
    t.bend      = o.value(QStringLiteral("bend")).toDouble(t.bend);
    groupFromJson(t.look, o.value(QStringLiteral("look")).toObject());
    pointFromJson(o.value(QStringLiteral("anchor")), t.anchor);
    return t;
}

//! A size as [width, height], and back; a value that is not one leaves @p v as it is.
QJsonArray sizeToJson(const QSize& s) { return {s.width(), s.height()}; }
void       sizeFromJson(const QJsonValue& j, QSize& v)
{
    const QJsonArray a = j.toArray();
    if (a.size() == 2)
        // Whole pixels: a fraction is rounded, not taken for no number.
        v = QSize(qRound(a[0].toDouble(v.width())), qRound(a[1].toDouble(v.height())));
}

//! A place: its position, and its rotation and scale only when they are not their defaults.
QJsonObject placeToJson(const Place& p)
{
    QJsonObject j{{QStringLiteral("pos"), pointToJson(p.pos)}};
    const Place defaults;
    if (!qFuzzyCompare(1.0 + p.rotation, 1.0 + defaults.rotation))
        j.insert(QStringLiteral("rotation"), p.rotation);
    if (!qFuzzyCompare(p.scale, defaults.scale))
        j.insert(QStringLiteral("scale"), p.scale);
    return j;
}

Place placeFromJson(const QJsonObject& j)
{
    Place p;
    pointFromJson(j.value(QStringLiteral("pos")), p.pos);
    p.rotation = j.value(QStringLiteral("rotation")).toDouble(p.rotation);
    p.scale    = j.value(QStringLiteral("scale")).toDouble(p.scale);
    return p;
}

} // namespace

const Body* seatOf(const Composition& c, const Words& w)
{
    if (!c.balloon || w.seat.isNull())
        return nullptr;
    for (const Body& b : c.balloon->bodies)
        if (b.id == w.seat)
            return &b;
    return nullptr;
}

bool seated(const Composition& c, const Words& w)
{
    return seatOf(c, w) || (c.picture && !w.seat.isNull() && w.seat == c.picture->id);
}

bool lettered(const Composition& c)
{
    return std::any_of(c.words.cbegin(), c.words.cend(), [](const Words& w) { return !w.text.body.isEmpty(); });
}

const Words* wordsOf(const Composition& c)
{
    return c.words.isEmpty() ? nullptr : &c.words.first();
}

Words* wordsOf(Composition& c)
{
    return c.words.isEmpty() ? nullptr : &c.words.first();
}

const Body* bodyOf(const Composition& c)
{
    return c.balloon && !c.balloon->bodies.isEmpty() ? &c.balloon->bodies.first() : nullptr;
}

Body* bodyOf(Composition& c)
{
    return c.balloon && !c.balloon->bodies.isEmpty() ? &c.balloon->bodies.first() : nullptr;
}

bool isMaskObject(const Composition& c)
{
    return c.mask && !c.balloon && !c.picture && c.words.isEmpty();
}

bool isCensor(const Composition& c)
{
    return c.censor && c.balloon && c.words.isEmpty();
}

bool isObscuring(const Composition& c)
{
    return isCensor(c) && c.censor->effect != Censor::Effect::Solid;
}

QPointF sizedCorner(const Composition& c)
{
    if (isMaskObject(c))
        return frameOf(c).topLeft();
    if (const Body* b = bodyOf(c))
        return b->place.pos;
    if (c.picture)
        return c.picture->place.pos;
    const Words* w = wordsOf(c);
    return w ? w->place.pos : QPointF();
}

QSize sizeOf(const Composition& c)
{
    if (isMaskObject(c))
        return frameOf(c).size().toSize();
    if (const Body* b = bodyOf(c))
        return b->size;
    if (c.picture)
        return c.picture->size;
    const Words* w = wordsOf(c);
    return w ? w->box : QSize();
}

namespace {

//! @p mask's regions and holes scaled as a box at @p corner goes from @p was to @p now, from that corner.
void scaleMask(Mask& mask, const QPointF& corner, const QSize& was, const QSize& now)
{
    if (was.isEmpty())
        return;
    const qreal sx = qreal(now.width()) / was.width();
    const qreal sy = qreal(now.height()) / was.height();
    for (QList<Body>* list : {&mask.regions, &mask.holes}) {
        for (Body& r : *list) {
            const QPointF off = r.place.pos - corner;
            r.place.pos       = corner + QPointF(off.x() * sx, off.y() * sy);
            r.size            = QSize(qRound(r.size.width() * sx), qRound(r.size.height() * sy));
        }
    }
}

}  // namespace

void resizeMask(Mask& mask, const QRectF& to)
{
    const QRectF was = Geometry::maskBox(mask);
    scaleMask(mask, was.topLeft(), was.size().toSize(), to.size().toSize());
    for (QList<Body>* list : {&mask.regions, &mask.holes})
        for (Body& r : *list)
            r.place.pos += to.topLeft() - was.topLeft();
}

void resize(Composition& c, const QSize& size)
{
    if (isMaskObject(c)) {   // its regions are the object
        resizeMask(*c.mask, QRectF(sizedCorner(c), QSizeF(size)));
        return;
    }
    if (c.mask)
        scaleMask(*c.mask, sizedCorner(c), sizeOf(c), size);
    if (Body* b = bodyOf(c)) {
        b->size = size;
        return;
    }
    if (c.picture)
        c.picture->size = size;
    for (Words& w : c.words)
        if (!seated(c, w))
            w.box = size;
}

Composition textObject(const QSize& size)
{
    Composition c;
    Words       w;
    w.id  = ElementId::mint();
    w.box = size;
    c.words.append(w);
    return c;
}

Composition maskObject(const QSize& size)
{
    Composition c;
    Mask        m;
    m.id = ElementId::mint();
    m.regions.append(rectRegion(ElementId::mint(), QRectF(QPointF(), size)));
    c.mask = m;
    return c;
}

Composition censorObject(const QSize& size, const Censor& censor)
{
    Composition c;
    Balloon     b;
    b.id                     = ElementId::mint();
    b.style.line.strokeWidth = 0;   // its area only
    b.style.fill.fill.colour = Qt::black;
    Body body;
    body.id                  = ElementId::mint();
    body.size                = size;
    body.shape.kind          = ShapeProperties::Kind::Box;
    body.shape.corner.radius = 0.0;
    b.bodies.append(body);
    c.balloon = b;
    c.censor  = censor;
    return c;
}

Body rectRegion(ElementId id, const QRectF& rect)
{
    Body r;
    r.id                  = id;
    r.place               = Place{rect.topLeft()};
    r.size                = rect.size().toSize();
    r.shape.kind          = ShapeProperties::Kind::Curve;
    r.shape.corner.radius = 0.0;
    r.shape.nodes         = {ShapeNode(0.0, 0.0), ShapeNode(1.0, 0.0), ShapeNode(1.0, 1.0), ShapeNode(0.0, 1.0)};
    return r;
}

Composition pictureObject(const QString& file, const QSize& size)
{
    Composition c;
    Picture     p;
    p.id      = ElementId::mint();
    p.file    = file;
    p.size    = size;
    c.picture = p;
    Words w;
    w.id   = ElementId::mint();
    w.seat = p.id;
    c.words.append(w);
    return c;
}

Composition withBalloon(Composition c, const BalloonLook& look)
{
    if (c.balloon || c.picture)
        return c;
    Balloon b;
    b.id    = ElementId::mint();
    b.style = look.style;
    Body body;
    body.id    = ElementId::mint();
    body.shape = look.shape;
    if (Words* w = wordsOf(c)) {
        body.place = w->place;
        body.size  = w->box;
        w->seat    = body.id;
        w->place   = {};   // read only with no seat
        w->box     = {};
    } else {
        body.size = k_defaultObjectSize;
    }
    b.bodies.append(body);
    c.balloon = b;
    return c;
}

Composition withoutBalloon(Composition c)
{
    if (!c.balloon)
        return c;
    for (Words& w : c.words)
        if (const Body* seat = seatOf(c, w)) {
            w.place = seat->place;
            w.box   = seat->size;
            w.seat  = {};
        }
    c.balloon.reset();
    return c;
}

bool usesSeed(const Composition& c)
{
    // A torn edge is dealt whatever its irregularity; another edge only when it is irregular.
    const auto dealtEdge = [](const QList<Body>& bodies) {
        return std::any_of(bodies.cbegin(), bodies.cend(), [](const Body& body) {
            return body.shape.edge == ShapeProperties::Edge::Torn
                || (body.shape.edge != ShapeProperties::Edge::None && body.shape.teeth.irregularity > 0);
        });
    };
    if (c.mask && (c.mask->transition == Mask::Transition::Torn || dealtEdge(c.mask->regions)
                   || dealtEdge(c.mask->holes)))
        return true;
    if (!bodyOf(c))
        return false;
    const BalloonStyle& s = c.balloon->style;
    return s.line.line != StyleProperties::Line::Clean || s.texture.kind != TextureProperties::Kind::None
        || dealtEdge(c.balloon->bodies);
}

void topUpStyleSeed(Composition& c)
{
    // An object authored before styles existed carries seed 0, and so would every other one — style a page of
    // them and they would all wear the same wobble. Give it one the first time it is styled.
    if (usesSeed(c) && c.seed == 0)
        c.seed = QRandomGenerator::global()->generate();
}

QString censorEffectTitle(Censor::Effect e)
{
    switch (e) {
    case Censor::Effect::Solid:    return QObject::tr("Solid");
    case Censor::Effect::Pixelate: return QObject::tr("Pixelate");
    case Censor::Effect::Blur:     return QObject::tr("Blur");
    }
    return {};
}

QString wordsLabel(const Words& w)
{
    const QString first = w.text.body.section(QLatin1Char('\n'), 0, 0).trimmed();
    return first.length() > k_labelChars ? first.left(k_labelChars - 1) + QStringLiteral("…") : first;
}

QString objectLabel(const Composition& c)
{
    const Words*  w     = wordsOf(c);
    const QString first = w ? wordsLabel(*w) : QString();
    if (!first.isEmpty())
        return first;
    // No words: what it is instead — its template's title, or its kind's when it matches none, so none is
    // listed as "(overlay)".
    if (isMaskObject(c))
        return QObject::tr("(mask)");
    if (isCensor(c))   // its effect too: two censors' rows are told apart, and the stack is read by eye
        return QObject::tr("(censor · %1)").arg(censorEffectTitle(c.censor->effect).toLower());
    const Body* body = bodyOf(c);
    if (!body)
        return QObject::tr("(text)");
    const Geometry::ShapeTemplate* t     = Geometry::templateOf(body->shape);
    const QString                  title = t ? QObject::tr(t->title) : shapeTitle(body->shape.kind);
    return QStringLiteral("(%1)").arg(title.toLower());
}

QRectF frameOf(const Composition& c)
{
    if (isMaskObject(c))
        return Geometry::maskBox(*c.mask);
    QRectF r;
    const auto add = [&r](const Place& p, const QSize& s) {
        const QRectF one(p.pos, QSizeF(s));
        r = r.isNull() ? one : r.united(one);
    };
    if (c.balloon)
        for (const Body& b : c.balloon->bodies)
            add(b.place, b.size);
    if (c.picture)
        add(c.picture->place, c.picture->size);
    for (const Words& w : c.words)
        if (!seated(c, w))
            add(w.place, w.box);
    return r;
}

QJsonObject toJson(const BalloonStyle& s)
{
    return {
        {QStringLiteral("line"),     groupToJson(s.line)},
        {QStringLiteral("fill"),     groupToJson(s.fill)},
        {QStringLiteral("texture"),  groupToJson(s.texture)},
        {QStringLiteral("effects"),  groupToJson(s.effects)},
        {QStringLiteral("nextTail"), groupToJson(s.nextLook)},
    };
}

BalloonStyle balloonStyleFromJson(const QJsonObject& j)
{
    BalloonStyle s;
    groupFromJson(s.line, j.value(QStringLiteral("line")).toObject());
    groupFromJson(s.fill, j.value(QStringLiteral("fill")).toObject());
    groupFromJson(s.texture, j.value(QStringLiteral("texture")).toObject());
    groupFromJson(s.effects, j.value(QStringLiteral("effects")).toObject());
    groupFromJson(s.nextLook, j.value(QStringLiteral("nextTail")).toObject());
    return s;
}

QJsonObject toJson(const ShapeProperties& s)
{
    return groupToJson(s);
}

ShapeProperties shapeFromJson(const QJsonObject& j)
{
    ShapeProperties s;
    groupFromJson(s, j);
    return s;
}

namespace {

// A run's keys are the lettering's own; its fill, a Paint, is an object of the Paint's own keys.
const QLatin1String k_runs("runs");
const QLatin1String k_runFrom("from");
const QLatin1String k_runLength("length");
const QLatin1String k_runFamily("fontFamily");
const QLatin1String k_runSize("fontSize");
const QLatin1String k_runBold("bold");
const QLatin1String k_runItalic("italic");
const QLatin1String k_runFill("fill");
const QLatin1String k_runLetterSpacing("letterSpacing");

QJsonObject runToJson(const TextRun& r)
{
    QJsonObject o{{k_runFrom, r.from}, {k_runLength, r.length}};
    if (r.family)
        o.insert(k_runFamily, *r.family);
    if (r.pixelSize)
        o.insert(k_runSize, *r.pixelSize);
    if (r.bold)
        o.insert(k_runBold, *r.bold);
    if (r.italic)
        o.insert(k_runItalic, *r.italic);
    if (r.fill)
        o.insert(k_runFill, groupToJson(*r.fill));
    if (r.letterSpacing)
        o.insert(k_runLetterSpacing, *r.letterSpacing);
    return o;
}

TextRun runFromJson(const QJsonObject& o)
{
    TextRun r;
    r.from   = o.value(k_runFrom).toInt();
    r.length = o.value(k_runLength).toInt();
    if (o.contains(k_runFamily))
        r.family = o.value(k_runFamily).toString();
    if (o.contains(k_runSize))
        r.pixelSize = o.value(k_runSize).toInt();
    if (o.contains(k_runBold))
        r.bold = o.value(k_runBold).toBool();
    if (o.contains(k_runItalic))
        r.italic = o.value(k_runItalic).toBool();
    if (o.contains(k_runFill)) {
        Paint fill;
        groupFromJson(fill, o.value(k_runFill).toObject());
        r.fill = fill;
    }
    if (o.contains(k_runLetterSpacing))
        r.letterSpacing = o.value(k_runLetterSpacing).toInt();
    return r;
}

} // namespace

QJsonObject toJson(const TextProperties& t)
{
    QJsonObject j = groupToJson(t);
    // Written only when set, so a lettering with neither is the file it always was.
    if (!t.italic)
        j.remove(k_runItalic);
    if (!t.runs.isEmpty()) {
        QJsonArray runs;
        for (const TextRun& r : t.runs)
            runs.append(runToJson(r));
        j.insert(k_runs, runs);
    }
    return j;
}

TextProperties textFromJson(const QJsonObject& j)
{
    TextProperties t;
    groupFromJson(t, j);
    for (const QJsonValue& v : j.value(k_runs).toArray())
        t.runs.append(runFromJson(v.toObject()));
    tidyRuns(t);
    return t;
}

void tidyRuns(TextProperties& t)
{
    const int      size = int(t.body.size());
    QList<TextRun> out;
    for (TextRun r : std::as_const(t.runs)) {
        // Within the body, after the one before (an overlap goes to the earlier run).
        const int start = qMax(r.from, out.isEmpty() ? 0 : out.last().from + out.last().length);
        const int end   = qMin(r.from + r.length, size);
        if (end <= start)
            continue;
        r.from   = start;
        r.length = end - start;
        // An override the words have already is none.
        if (r.family == t.family)
            r.family.reset();
        if (r.pixelSize == t.pixelSize)
            r.pixelSize.reset();
        if (r.bold == t.bold)
            r.bold.reset();
        if (r.italic == t.italic)
            r.italic.reset();
        if (r.fill == t.fill)
            r.fill.reset();
        if (r.letterSpacing == t.letterSpacing)
            r.letterSpacing.reset();
        if (!r.overrides())
            continue;
        if (!out.isEmpty() && out.last().from + out.last().length == r.from && out.last().sameLettering(r))
            out.last().length += r.length;
        else
            out.append(r);
    }
    // One run over the whole text is the words' own lettering: the same thing said one way.
    if (out.size() == 1 && out.first().from == 0 && out.first().length == size) {
        const TextRun& r = out.first();
        t.family         = r.family.value_or(t.family);
        t.pixelSize      = r.pixelSize.value_or(t.pixelSize);
        t.bold           = r.bold.value_or(t.bold);
        t.italic         = r.italic.value_or(t.italic);
        t.fill           = r.fill.value_or(t.fill);
        t.letterSpacing  = r.letterSpacing.value_or(t.letterSpacing);
        out.clear();
    }
    t.runs = out;
}

namespace {

//! A mask's transition in a file, by name; Smooth for a name it does not know.
const std::pair<Mask::Transition, const char*> k_maskTransitionNames[] = {
    {Mask::Transition::Smooth, "smooth"}, {Mask::Transition::Halftone, "halftone"}, {Mask::Transition::Hatch, "hatch"},
    {Mask::Transition::CrossHatch, "crossHatch"}, {Mask::Transition::Zigzag, "zigzag"},
    {Mask::Transition::Torn, "torn"}};

Mask::Transition maskTransitionFromName(QStringView name)
{
    for (const auto& [transition, n] : k_maskTransitionNames)
        if (name == QLatin1String(n))
            return transition;
    return Mask::Transition::Smooth;
}

const char* maskTransitionName(Mask::Transition t)
{
    for (const auto& [transition, name] : k_maskTransitionNames)
        if (transition == t)
            return name;
    return "smooth";
}

//! A mask's fade shape in a file, by name; None for a name it does not know.
const std::pair<Mask::Fade, const char*> k_maskFadeNames[] = {
    {Mask::Fade::None, "none"}, {Mask::Fade::Linear, "linear"}, {Mask::Fade::Rectangle, "rectangle"},
    {Mask::Fade::Ellipse, "ellipse"}, {Mask::Fade::Edge, "edge"}};

const char* maskFadeName(Mask::Fade f)
{
    for (const auto& [fade, name] : k_maskFadeNames)
        if (fade == f)
            return name;
    return "none";
}

Mask::Fade maskFadeFromName(QStringView name)
{
    for (const auto& [fade, n] : k_maskFadeNames)
        if (name == QLatin1String(n))
            return fade;
    return Mask::Fade::None;
}

//! A censor's effect in a file, by name; Pixelate for a name it does not know.
const std::pair<Censor::Effect, const char*> k_censorEffectNames[] = {
    {Censor::Effect::Solid, "solid"}, {Censor::Effect::Pixelate, "pixelate"}, {Censor::Effect::Blur, "blur"}};

const char* censorEffectName(Censor::Effect e)
{
    for (const auto& [effect, name] : k_censorEffectNames)
        if (effect == e)
            return name;
    return "pixelate";
}

Censor::Effect censorEffectFromName(QStringView name)
{
    for (const auto& [effect, n] : k_censorEffectNames)
        if (name == QLatin1String(n))
            return effect;
    return Censor::Effect::Pixelate;
}

} // namespace

QJsonObject toJson(const Composition& c)
{
    QJsonObject j{{QStringLiteral("seed"), double(c.seed)}};
    if (c.balloon) {
        const Balloon& b = *c.balloon;
        QJsonArray     bodies;
        for (const Body& body : b.bodies)
            bodies.append(QJsonObject{
                {QStringLiteral("id"),    body.id.value()},
                {QStringLiteral("place"), placeToJson(body.place)},
                {QStringLiteral("size"),  sizeToJson(body.size)},
                {QStringLiteral("shape"), toJson(body.shape)},
            });
        QJsonArray tails;
        for (const BalloonTail& t : b.tails) {
            QJsonObject o = tailToJson(t.tail);
            o.insert(QStringLiteral("id"), t.id.value());
            o.insert(QStringLiteral("root"), t.root.value());
            o.insert(QStringLiteral("stream"), qint64(t.stream));
            if (t.isBridge())
                o.insert(QStringLiteral("to"), t.to.value());
            if (t.isBridge() && t.toAnchor != Tail::k_centre)
                o.insert(QStringLiteral("toAnchor"), pointToJson(t.toAnchor));
            tails.append(o);
        }
        j.insert(QStringLiteral("balloon"), QJsonObject{
            {QStringLiteral("id"),     b.id.value()},
            {QStringLiteral("style"),  toJson(b.style)},
            {QStringLiteral("bodies"), bodies},
            {QStringLiteral("tails"),  tails},
        });
    }
    if (c.picture)
        j.insert(QStringLiteral("picture"), QJsonObject{
            {QStringLiteral("id"),    c.picture->id.value()},
            {QStringLiteral("file"),  c.picture->file},
            {QStringLiteral("place"), placeToJson(c.picture->place)},
            {QStringLiteral("size"),  sizeToJson(c.picture->size)},
        });
    QJsonArray words;
    for (const Words& w : c.words) {
        QJsonObject o{{QStringLiteral("id"), w.id.value()}, {QStringLiteral("text"), toJson(w.text)}};
        if (!w.seat.isNull()) {
            o.insert(QStringLiteral("seat"), w.seat.value());
            QJsonObject frame;
            for (const auto& [name, edge] : {std::pair{"left", w.frame.left}, std::pair{"top", w.frame.top},
                                             std::pair{"right", w.frame.right}, std::pair{"bottom", w.frame.bottom}})
                if (edge)
                    frame.insert(QLatin1String(name), *edge);
            if (!frame.isEmpty())
                o.insert(QStringLiteral("frame"), frame);
        } else {   // their own box, read only then
            o.insert(QStringLiteral("place"), placeToJson(w.place));
            o.insert(QStringLiteral("box"), sizeToJson(w.box));
        }
        words.append(o);
    }
    j.insert(QStringLiteral("words"), words);
    if (c.mask) {
        const Mask& m = *c.mask;
        const auto bodies = [](const QList<Body>& list) {
            QJsonArray out;
            for (const Body& r : list)
                out.append(QJsonObject{
                    {QStringLiteral("id"),    r.id.value()},
                    {QStringLiteral("place"), placeToJson(r.place)},
                    {QStringLiteral("size"),  sizeToJson(r.size)},
                    {QStringLiteral("shape"), toJson(r.shape)},
                });
            return out;
        };
        QJsonObject o{{QStringLiteral("id"), m.id.value()}, {QStringLiteral("regions"), bodies(m.regions)}};
        if (!m.holes.isEmpty())
            o.insert(QStringLiteral("holes"), bodies(m.holes));
        if (m.fade)
            o.insert(QStringLiteral("fade"), QJsonArray{m.fade->x1(), m.fade->y1(), m.fade->x2(), m.fade->y2()});
        if (m.shape != Mask::Fade::None)
            o.insert(QStringLiteral("fadeShape"), QString::fromLatin1(maskFadeName(m.shape)));
        if (m.edgeWidth != Mask::k_defaultEdgeWidth)   // kept while another shape is picked, as the line is
            o.insert(QStringLiteral("edgeWidth"), m.edgeWidth);
        if (m.transition != Mask::Transition::Smooth)
            o.insert(QStringLiteral("transition"), QString::fromLatin1(maskTransitionName(m.transition)));
        if (const Paint& t = m.tone; t != Paint{})   // its cross kept while another shape is picked
            o.insert(QStringLiteral("tone"),
                     QJsonObject{{QStringLiteral("spacing"), t.spacing},
                                 {QStringLiteral("angle"), t.angle},
                                 {QStringLiteral("cross"), QJsonArray{t.fadeLeftFrom, t.fadeLeftTo, t.fadeRightFrom,
                                                                      t.fadeRightTo, t.fadeTopFrom, t.fadeTopTo,
                                                                      t.fadeBottomFrom, t.fadeBottomTo, t.fadeCentreX,
                                                                      t.fadeCentreY}},
                                 {QStringLiteral("reversed"), t.fadeReversed}});
        if (m.keepInside)
            o.insert(QStringLiteral("keepInside"), true);
        if (m.hued)
            o.insert(QStringLiteral("hued"), true);
        j.insert(QStringLiteral("mask"), o);
    }
    if (c.censor)
        j.insert(QStringLiteral("censor"),
                 QJsonObject{{QStringLiteral("effect"), QString::fromLatin1(censorEffectName(c.censor->effect))},
                             {QStringLiteral("size"), c.censor->size}});
    if (!c.preset.isEmpty())
        j.insert(QStringLiteral("preset"), QJsonObject{{QStringLiteral("uid"), c.preset.uid},
                                                       {QStringLiteral("name"), c.preset.name}});
    return j;
}

Composition compositionFromJson(const QJsonObject& j)
{
    // Every field is read with the struct's own default as the fallback: a key left out is its default.
    Composition c;
    c.seed = quint32(j.value(QStringLiteral("seed")).toDouble(0));
    // A number in the workspace's file, hex text from an AI assistant (ElementId::toHex()).
    const auto idOf = [](const QJsonValue& v) {
        return v.isString() ? ElementId::fromHex(v.toString()) : ElementId(v.toInteger());
    };
    const auto id   = [&idOf](const QJsonObject& o) { return idOf(o.value(QStringLiteral("id"))); };

    if (const QJsonObject o = j.value(QStringLiteral("balloon")).toObject(); !o.isEmpty()) {
        Balloon b;
        b.id = id(o);
        b.style = balloonStyleFromJson(o.value(QStringLiteral("style")).toObject());
        for (const QJsonValue& v : o.value(QStringLiteral("bodies")).toArray()) {
            const QJsonObject bo = v.toObject();
            Body body;
            body.id    = id(bo);
            body.place = placeFromJson(bo.value(QStringLiteral("place")).toObject());
            sizeFromJson(bo.value(QStringLiteral("size")), body.size);
            body.shape = shapeFromJson(bo.value(QStringLiteral("shape")).toObject());
            b.bodies.append(body);
        }
        for (const QJsonValue& v : o.value(QStringLiteral("tails")).toArray()) {
            const QJsonObject to = v.toObject();
            BalloonTail t{id(to), idOf(to.value(QStringLiteral("root"))), tailFromJson(to),
                          idOf(to.value(QStringLiteral("to")))};
            pointFromJson(to.value(QStringLiteral("toAnchor")), t.toAnchor);
            // A file from before a tail kept its stream dealt the edge from the tail's id, a small number then.
            t.stream = quint32(to.value(QStringLiteral("stream")).toInteger(t.id.value()));
            b.tails.append(t);
        }
        if (!b.bodies.isEmpty())   // a balloon is its bodies: one without any is not one
            c.balloon = b;
    }
    // One background at most: a picture beside a balloon is not read.
    if (const QJsonObject o = j.value(QStringLiteral("picture")).toObject(); !o.isEmpty() && !c.balloon) {
        Picture p;
        p.id    = id(o);
        p.file  = o.value(QStringLiteral("file")).toString();
        p.place = placeFromJson(o.value(QStringLiteral("place")).toObject());
        sizeFromJson(o.value(QStringLiteral("size")), p.size);
        c.picture = p;
    }
    for (const QJsonValue& v : j.value(QStringLiteral("words")).toArray()) {
        const QJsonObject o = v.toObject();
        Words w;
        w.id    = id(o);
        w.seat  = idOf(o.value(QStringLiteral("seat")));
        w.place = placeFromJson(o.value(QStringLiteral("place")).toObject());
        sizeFromJson(o.value(QStringLiteral("box")), w.box);
        w.text  = textFromJson(o.value(QStringLiteral("text")).toObject());
        const QJsonObject frame = o.value(QStringLiteral("frame")).toObject();
        for (const auto& [name, edge] : {std::pair{"left", &w.frame.left}, std::pair{"top", &w.frame.top},
                                         std::pair{"right", &w.frame.right}, std::pair{"bottom", &w.frame.bottom}})
            if (const QJsonValue v = frame.value(QLatin1String(name)); v.isDouble())
                *edge = v.toDouble();
        c.words.append(w);
    }
    if (const QJsonObject o = j.value(QStringLiteral("mask")).toObject(); !o.isEmpty()) {
        Mask m;
        m.id = id(o);
        for (const auto& [key, list] : {std::pair{"regions", &m.regions}, std::pair{"holes", &m.holes}})
            for (const QJsonValue v : o.value(QLatin1String(key)).toArray()) {
                const QJsonObject r = v.toObject();
                Body              b;
                b.id    = id(r);
                b.place = placeFromJson(r.value(QStringLiteral("place")).toObject());
                sizeFromJson(r.value(QStringLiteral("size")), b.size);
                b.shape = shapeFromJson(r.value(QStringLiteral("shape")).toObject());
                list->append(b);
            }
        m.edgeWidth = o.value(QStringLiteral("edgeWidth")).toDouble(Mask::k_defaultEdgeWidth);
        if (const QJsonArray f = o.value(QStringLiteral("fade")).toArray(); f.size() == 4)
            m.fade = QLineF(f.at(0).toDouble(), f.at(1).toDouble(), f.at(2).toDouble(), f.at(3).toDouble());
        if (const QJsonObject t = o.value(QStringLiteral("tone")).toObject(); !t.isEmpty()) {
            Paint& p     = m.tone;
            p.spacing    = t.value(QStringLiteral("spacing")).toDouble(p.spacing);
            p.angle      = t.value(QStringLiteral("angle")).toInt(p.angle);
            p.fadeReversed = t.value(QStringLiteral("reversed")).toBool(p.fadeReversed);
            const QJsonArray cross = t.value(QStringLiteral("cross")).toArray();
            qreal* const fields[] = {&p.fadeLeftFrom, &p.fadeLeftTo, &p.fadeRightFrom, &p.fadeRightTo, &p.fadeTopFrom,
                                     &p.fadeTopTo, &p.fadeBottomFrom, &p.fadeBottomTo, &p.fadeCentreX, &p.fadeCentreY};
            for (qsizetype i = 0; i < cross.size() && i < qsizetype(std::size(fields)); ++i)
                *fields[i] = cross.at(i).toDouble(*fields[i]);
        }
        m.keepInside = o.value(QStringLiteral("keepInside")).toBool(false);
        m.hued       = o.value(QStringLiteral("hued")).toBool(false);
        m.transition = maskTransitionFromName(o.value(QStringLiteral("transition")).toString());
        m.shape      = maskFadeFromName(o.value(QStringLiteral("fadeShape")).toString());
        if (!m.regions.isEmpty())   // a mask with nowhere to hide is none
            c.mask = m;
    }
    if (const QJsonObject o = j.value(QStringLiteral("censor")).toObject(); !o.isEmpty() && c.balloon)
        c.censor = Censor{censorEffectFromName(o.value(QStringLiteral("effect")).toString()),
                          o.value(QStringLiteral("size")).toDouble()};
    const QJsonObject preset = j.value(QStringLiteral("preset")).toObject();
    c.preset = {preset.value(QStringLiteral("uid")).toString(), preset.value(QStringLiteral("name")).toString()};
    return c;
}

BalloonTail newTail(ElementId root, const Tail& tail)
{
    BalloonTail t;
    t.id     = ElementId::mint();
    t.root   = root;
    t.tail   = tail;
    t.stream = mintStream();
    return t;
}

namespace {

//! Calls @p f with every element id @p c holds (not what refers to one), in one fixed order: the order reissueIds()
//! decides which of two alike keeps its id by.
template <class C, class F>
void forEachOwnId(C& c, F&& f)
{
    if (c.balloon) {
        f(c.balloon->id);
        for (auto& b : c.balloon->bodies)
            f(b.id);
        for (auto& t : c.balloon->tails)
            f(t.id);
    }
    if (c.picture)
        f(c.picture->id);
    for (auto& w : c.words)
        f(w.id);
    if (c.mask) {
        f(c.mask->id);
        for (auto* list : {&c.mask->regions, &c.mask->holes})
            for (auto& r : *list)
                f(r.id);
    }
}

}  // namespace

QSet<ElementId> idsOf(const Composition& c)
{
    QSet<ElementId> ids;
    forEachOwnId(c, [&ids](ElementId id) {
        if (!id.isNull())
            ids.insert(id);
    });
    return ids;
}

bool reissueIds(Composition& c, QSet<ElementId>& taken)
{
    QSet<ElementId>             own;     // given to an element of c already: a second holder gets another
    QHash<ElementId, ElementId> moved;   // an id another composition holds → the one it is given here
    bool                        changed = false;
    forEachOwnId(c, [&](ElementId& id) {
        if (!id.isNull() && !taken.contains(id)) {
            taken.insert(id);
            own.insert(id);
            return;
        }
        ElementId fresh = ElementId::mint();
        while (taken.contains(fresh))
            fresh = ElementId::mint();
        // What refers to an id follows it only when another composition held it: one held twice in c already is
        // the first holder's, which kept it.
        if (!id.isNull() && !own.contains(id) && !moved.contains(id))
            moved.insert(id, fresh);
        id = fresh;
        taken.insert(fresh);
        own.insert(fresh);
        changed = true;
    });
    const auto follow = [&moved](ElementId& ref) { ref = moved.value(ref, ref); };
    if (c.balloon)
        for (BalloonTail& t : c.balloon->tails) {
            follow(t.root);
            follow(t.to);
        }
    for (Words& w : c.words)
        follow(w.seat);
    return changed;
}

QSet<ElementId> idsOf(const Composition::Map& compositions)
{
    QSet<ElementId> ids;
    for (const Composition& c : compositions)
        ids.unite(idsOf(c));
    return ids;
}

QStringList reissueIds(Composition::Map& compositions, const QStringList& order)
{
    QSet<ElementId> taken;
    QStringList     changed;
    for (const QString& key : order)
        if (const auto it = compositions.find(key); it != compositions.end() && reissueIds(*it, taken))
            changed << key;
    return changed;
}

// ---------------------------------------------------------------------------
// The property groups on a composition: the balloon's style, the first body, the first words
// ---------------------------------------------------------------------------

namespace {

//! What @p c's balloon has of a style group, or the group's default with none.
template <class Group>
Group styleGroup(const Composition& c, Group BalloonStyle::* member)
{
    return c.balloon ? c.balloon->style.*member : Group{};
}

template <class Group>
void setStyleGroup(Composition& c, Group BalloonStyle::* member, const Group& value)
{
    if (c.balloon)
        c.balloon->style.*member = value;
}

} // namespace

namespace {

template <class C>
auto* bodyById(C& c, ElementId id)
{
    decltype(&c.balloon->bodies.first()) found = nullptr;
    if (c.balloon)
        for (auto& body : c.balloon->bodies)
            if (!found && (id.isNull() || body.id == id))
                found = &body;
    return found;
}

} // namespace

const Body* bodyOf(const Composition& c, ElementId id) { return bodyById(c, id); }
Body*       bodyOf(Composition& c, ElementId id) { return bodyById(c, id); }

namespace {

template <class C>
auto regionById(C& c, ElementId id) -> decltype(&c.mask->regions.first())
{
    if (!c.mask || id.isNull())
        return nullptr;
    if (id == c.mask->id)
        return c.mask->regions.size() == 1 ? &c.mask->regions.first() : nullptr;
    for (auto* list : {&c.mask->regions, &c.mask->holes})
        for (auto& r : *list)
            if (r.id == id)
                return &r;
    return nullptr;
}

} // namespace

const Body* maskRegion(const Composition& c, ElementId id) { return regionById(c, id); }
Body*       maskRegion(Composition& c, ElementId id) { return regionById(c, id); }

ShapeProperties ShapeProperties::from(const Composition& c, ElementId body)
{
    if (const Body* r = maskRegion(c, body))
        return r->shape;
    if (const Body* b = bodyById(c, body))
        return b->shape;
    ShapeProperties none;
    none.kind = Kind::None;
    return none;
}

void ShapeProperties::applyTo(Composition& c, ElementId body) const
{
    if (Body* r = maskRegion(c, body))
        r->shape = *this;
    else if (Body* b = bodyById(c, body))
        b->shape = *this;
}

SkinProperties SkinProperties::from(const Composition& c) { return styleGroup(c, &BalloonStyle::fill); }
void           SkinProperties::applyTo(Composition& c) const { setStyleGroup(c, &BalloonStyle::fill, *this); }

StyleProperties StyleProperties::from(const Composition& c) { return styleGroup(c, &BalloonStyle::line); }
void            StyleProperties::applyTo(Composition& c) const { setStyleGroup(c, &BalloonStyle::line, *this); }

TextureProperties TextureProperties::from(const Composition& c) { return styleGroup(c, &BalloonStyle::texture); }
void              TextureProperties::applyTo(Composition& c) const { setStyleGroup(c, &BalloonStyle::texture, *this); }

EffectProperties EffectProperties::from(const Composition& c) { return styleGroup(c, &BalloonStyle::effects); }
void             EffectProperties::applyTo(Composition& c) const { setStyleGroup(c, &BalloonStyle::effects, *this); }

TextProperties TextProperties::from(const Composition& c)
{
    return c.words.isEmpty() ? TextProperties{} : c.words.first().text;
}

void TextProperties::applyTo(Composition& c) const
{
    if (!c.words.isEmpty())
        c.words.first().text = *this;
}

namespace {

//! Where in @p b's tails the group of body @p body lies (TailsProperties): its tails, never a bridge.
QList<qsizetype> tailPlaces(const Balloon& b, ElementId body)
{
    QList<qsizetype> out;
    for (qsizetype i = 0; i < b.tails.size(); ++i)
        if (!b.tails[i].isBridge() && (body.isNull() || b.tails[i].root == body))
            out.append(i);
    return out;
}

} // namespace

TailsProperties TailsProperties::from(const Composition& c, ElementId body)
{
    TailsProperties p;
    if (!c.balloon)
        return p;
    p.nextLook = c.balloon->style.nextLook;
    for (const qsizetype i : tailPlaces(*c.balloon, body))
        p.items.append(c.balloon->tails[i].tail);
    return p;
}

void TailsProperties::applyTo(Composition& c, ElementId body) const
{
    if (!c.balloon || c.balloon->bodies.isEmpty())
        return;
    Balloon& b      = *c.balloon;
    b.style.nextLook = nextLook;
    // A tail is kept by its place in the group, its id and its root with it; one past the end is new, leaving
    // the body (the first for 0); the ones the group no longer has go. Bridges and other bodies' tails stay.
    const QList<qsizetype> places = tailPlaces(b, body);
    const ElementId        root   = !body.isNull() ? body : b.bodies.first().id;
    for (qsizetype i = 0; i < items.size() && i < places.size(); ++i)
        b.tails[places[i]].tail = items.at(i);
    for (qsizetype i = places.size(); i < items.size(); ++i)
        b.tails.append(newTail(root, items.at(i)));
    for (qsizetype i = places.size() - 1; i >= items.size(); --i)
        b.tails.removeAt(places[i]);
}

TailProperties TailProperties::from(const Composition& c, int index)
{
    TailProperties p;
    p.index = index;
    if (c.balloon && index >= 0 && index < c.balloon->tails.size())
        p.tail = c.balloon->tails.at(index).tail;
    return p;
}

void TailProperties::applyTo(Composition& c) const
{
    if (!c.balloon || index < 0 || index >= c.balloon->tails.size())
        return;
    Tail& t = c.balloon->tails[index].tail;
    if (t.look != tail.look)
        c.balloon->style.nextLook = tail.look;   // a look picked: the next tail takes it
    t = tail;
}
