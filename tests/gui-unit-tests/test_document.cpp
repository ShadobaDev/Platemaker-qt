// The strip editor's objects as the project holds them, and the operations on them: each says whether it
// changed anything. QtCore and the library's types only, so tested without a scene.

#include <gtest/gtest.h>

#include "objects/document.hpp"
#include "objects/maskarea.hpp"
#include "handles.hpp"
#include "shapes.hpp"
#include "styles.hpp"
#include "objectparts.hpp"

#include <QImage>
#include <QPainterPath>

#include <array>
#include <cmath>
using StripEdit::Document;
using Platemaker::Models::BlendMode;

namespace {

constexpr double k_tolerance = 1e-12;   //!< Fractions are copied, not computed.

//! Overlays @p ids, back to front, all on page "p1", in no group.
Document of(const QStringList& ids)
{
    std::vector<Document::Overlay> list(static_cast<size_t>(ids.size()));
    for (qsizetype i = 0; i < ids.size(); ++i) {
        list[size_t(i)].uid            = ids.at(i).toStdString();
        list[size_t(i)].anchorInputUid = "p1";
    }
    Document d;
    d.reset(list, {}, {});
    return d;
}

//! Three overlays, back to front: "a", "b", "c", all on page "p1".
Document three()
{
    return of({"a", "b", "c"});
}

//! The uid of the group overlay @p uid of @p d is in; empty for none.
std::string groupOf(const Document& d, const QString& uid)
{
    const Document::Group* g = d.groupOf(*d.overlay(uid));
    return g ? g->uid : std::string{};
}

QStringList order(const Document& d)
{
    QStringList out;
    for (const Document::Overlay& o : d.overlays())
        out << QString::fromStdString(o.uid);
    return out;
}

} // namespace

TEST(Document, TheStackOrderMovesOnePlaceAndNotPastItsEnds)
{
    Document d = three();
    EXPECT_TRUE(d.canMove({"a"}, true));
    EXPECT_TRUE(d.move({"a"}, true));
    EXPECT_EQ(order(d), (QStringList{"b", "a", "c"}));
    EXPECT_FALSE(d.canMove({"c"}, true));
    EXPECT_FALSE(d.move({"c"}, true)) << "already in front";
    EXPECT_FALSE(d.move({"b"}, false)) << "already at the back";
    EXPECT_FALSE(d.move({"gone"}, true));

    // All the way: the others keep their order.
    EXPECT_TRUE(d.move({"b"}, true, /*toEnd=*/true));
    EXPECT_EQ(order(d), (QStringList{"a", "c", "b"}));
    EXPECT_TRUE(d.move({"b"}, false, /*toEnd=*/true));
    EXPECT_EQ(order(d), (QStringList{"b", "a", "c"}));
    EXPECT_FALSE(d.move({"b"}, false, /*toEnd=*/true)) << "already at the back";
    EXPECT_FALSE(d.move({"c"}, true, /*toEnd=*/true)) << "already in front";

    // Several: each passes the next one not picked, keeping their order; a block at the end holds.
    Document m = of({"a", "b", "c", "d", "e"});
    EXPECT_TRUE(m.move({"a", "c"}, true));
    EXPECT_EQ(order(m), (QStringList{"b", "a", "d", "c", "e"}));
    EXPECT_FALSE(m.move({"c", "e"}, true)) << "e at the front holds c behind it";
    EXPECT_EQ(order(m), (QStringList{"b", "a", "d", "c", "e"}));
    EXPECT_FALSE(m.canMove({"c", "e"}, true));
    EXPECT_TRUE(m.move({"b", "d"}, true, /*toEnd=*/true));
    EXPECT_EQ(order(m), (QStringList{"a", "c", "e", "b", "d"}));
    EXPECT_TRUE(m.move({"e", "d"}, false));
    EXPECT_EQ(order(m), (QStringList{"a", "e", "c", "d", "b"}));

    EXPECT_EQ(d.setOrder({"c", "a", "b"}, {}), Document::Reorder::Done);
    EXPECT_EQ(order(d), (QStringList{"c", "a", "b"}));
    EXPECT_EQ(d.setOrder({"strip", "c", "a", "b"}, {}), Document::Reorder::Unchanged) << "a row that is no overlay drops out";
    EXPECT_EQ(d.setOrder({"c", "a"}, {}), Document::Reorder::Refused) << "an order that lost one";
    EXPECT_EQ(order(d), (QStringList{"c", "a", "b"}));
}

TEST(Document, BlendIsSharedOrMixedAndSetOnlyWhereItDiffers)
{
    Document d = three();
    EXPECT_EQ(d.blendOf({"a", "b"}), BlendMode::Over);
    EXPECT_EQ(d.setBlend({"a"}, BlendMode::Multiply), QStringList{"a"});
    EXPECT_FALSE(d.blendOf({"a", "b"}).has_value()) << "mixed";
    EXPECT_EQ(d.setBlend({"a", "b"}, BlendMode::Multiply), QStringList{"b"}) << "a has it already";
    EXPECT_FALSE(d.blendOf({}).has_value());
}

TEST(Document, AnOverlaysPlaceAndPropertiesChangeOnlyWhenTheyDiffer)
{
    Document d = three();
    EXPECT_FALSE(d.setEnabled("a", true)) << "shown already";
    EXPECT_TRUE(d.setEnabled("a", false));
    EXPECT_FALSE(d.overlay("a")->enabled);

    EXPECT_FALSE(d.setAnchor("b", "p1"));
    EXPECT_TRUE(d.setAnchor("b", "p2"));
    EXPECT_EQ(d.overlay("b")->anchorInputUid, "p2");

    ASSERT_TRUE(d.setPlace("c", {"p3", 0.1, 0.2, 0.3}));
    EXPECT_EQ(d.overlay("c")->anchorInputUid, "p3");
    EXPECT_NEAR(d.overlay("c")->xFrac, 0.1, k_tolerance);
    EXPECT_NEAR(d.overlay("c")->yFrac, 0.2, k_tolerance);
    EXPECT_NEAR(d.overlay("c")->wFrac, 0.3, k_tolerance);
    EXPECT_FALSE(d.setPlace("gone", {}));

    d.remove({"a", "c"});
    EXPECT_EQ(order(d), QStringList{"b"});
    EXPECT_EQ(d.overlay("a"), nullptr);
}

TEST(Edits, EachSaysWhetherItChangedTheObject)
{
    namespace E = StripEdit::Edits;

    // A re-roll deals a new seed, never the old one nor 0, to what draws from one; plain ink has nothing to deal.
    Composition rough     = balloonObject();
    styleOf(rough).line   = StyleProperties::Line::Brush;
    rough.seed            = 7;
    const quint32 dealt[] = {7, 0, 9};
    int           next    = 0;
    EXPECT_TRUE(E::reroll(rough, [&] { return dealt[next++]; }));
    EXPECT_EQ(rough.seed, 9u);
    Composition plain = balloonObject();
    EXPECT_FALSE(E::reroll(plain, [] { return 1u; }));
    // A torn edge is dealt even when it is not irregular, and so is a mask's Torn transition.
    Composition torn        = balloonObject();
    shapeOf(torn).edge      = ShapeProperties::Edge::Torn;
    EXPECT_TRUE(E::reroll(torn, [] { return 1u; }));
    Composition tornMask    = balloonObject();
    tornMask.mask.emplace();
    tornMask.mask->transition = Mask::Transition::Torn;
    EXPECT_TRUE(E::reroll(tornMask, [] { return 1u; }));

    // Paint lands on a part the object has; a text object has no line.
    Composition text = textObject();
    EXPECT_TRUE(E::paint(text, Geometry::Part::Text, Qt::red));
    EXPECT_EQ(textOf(text).fill.colour, QColor(Qt::red));
    EXPECT_FALSE(E::paint(text, Geometry::Part::Outline, Qt::red));

    // Converting is to the other kind only; the tails go with the balloon.
    Composition balloon = balloonObject();
    setTails(balloon, {Tail{}});
    EXPECT_FALSE(E::convert(balloon, true, {}));
    EXPECT_TRUE(E::convert(balloon, false, {}));
    EXPECT_FALSE(balloon.balloon.has_value());
    EXPECT_TRUE(E::convert(balloon, true, {}));
    EXPECT_TRUE(tailsOf(balloon).isEmpty());
    Composition picture = pictureObject("p.png");
    EXPECT_FALSE(E::convert(picture, true, {})) << "a picture is no balloon";
    EXPECT_FALSE(E::fitToText(picture)) << "a picture's box is its own pixels";

    // Tails go highest first, whatever order they are named in; none there, nothing done.
    Composition three = balloonObject();
    Tail        a, b, c;
    a.baseWidth = 1;
    b.baseWidth = 2;
    c.baseWidth = 3;
    setTails(three, {a, b, c});
    EXPECT_TRUE(E::removeTails(three, {0, 2}));
    ASSERT_EQ(tailsOf(three).size(), 1);
    EXPECT_NEAR(tailsOf(three).first().tail.baseWidth, 2.0, k_tolerance);
    EXPECT_FALSE(E::removeTails(three, {5}));
}

/**
 * \brief Words added to a balloon share its body in equal bands, lettered as the words they came from, with no
 *        text; a text said on a bubble fills its empty words first; a body too small for its texts grows; a
 *        picture takes words too, a text object does not; the last words cannot be removed.
 */
TEST(Edits, WordsAddedShareTheirSeatInEqualBandsAndTheLastOneStays)
{
    namespace E = StripEdit::Edits;
    constexpr qreal k_px = 1e-9;

    Composition balloon      = balloonObject();
    textOf(balloon).body     = QStringLiteral("Hi");
    textOf(balloon).bold     = true;
    const ElementId first    = wordsOf(balloon)->id;
    const QRectF    whole    = Geometry::textArea(balloon, balloon.words.first());
    const ElementId added    = E::addWords(balloon, first);
    ASSERT_FALSE(added.isNull());
    ASSERT_EQ(balloon.words.size(), 2);
    const Words& second      = balloon.words.last();
    EXPECT_EQ(second.id, added);
    EXPECT_EQ(second.seat, balloon.words.first().seat);
    EXPECT_TRUE(second.text.body.isEmpty());
    EXPECT_TRUE(second.text.bold) << "the lettering of the words it came from";
    const QRectF upper = Geometry::textArea(balloon, balloon.words.first());
    const QRectF lower = Geometry::textArea(balloon, second);
    const qreal  half  = qRound(whole.height() / 2.0);
    EXPECT_NEAR(upper.top(), whole.top(), k_px) << "the first words, the upper half";
    EXPECT_NEAR(upper.bottom(), whole.top() + half, k_px);
    EXPECT_NEAR(lower.top(), whole.top() + half, k_px) << "the added, the lower";
    EXPECT_NEAR(lower.bottom(), whole.bottom(), k_px);

    // A colour poured on words lands on those words.
    EXPECT_TRUE(E::paint(balloon, Geometry::Part::Text, Qt::red, added));
    EXPECT_EQ(balloon.words.last().text.fill.colour, QColor(Qt::red));
    EXPECT_NE(balloon.words.first().text.fill.colour, QColor(Qt::red));

    // Said on a bubble: into its words with no text, then into words added beside them.
    const ElementId seat  = balloon.words.first().seat;
    Words           stray = balloon.words.last();   // empty, on another seat: not this bubble's
    stray.id   = ElementId::mint();
    stray.seat = ElementId::mint();
    balloon.words.insert(1, stray);
    EXPECT_EQ(E::sayOn(balloon, seat, QStringLiteral("Bye")), added) << "the empty words take it";
    EXPECT_EQ(balloon.words.last().text.body, QStringLiteral("Bye"));
    const ElementId third = E::sayOn(balloon, seat, QStringLiteral("Now"));
    ASSERT_EQ(balloon.words.size(), 4) << "none empty: added";
    EXPECT_EQ(balloon.words.last().id, third);
    EXPECT_EQ(balloon.words.last().seat, seat);
    EXPECT_EQ(balloon.words.last().text.body, QStringLiteral("Now"));
    const auto bandOf = [&](ElementId id) {
        for (const Words& w : balloon.words)
            if (w.id == id)
                return Geometry::textArea(balloon, w);
        return QRectF();
    };
    const qreal third1 = qRound(whole.height() / 3.0), third2 = qRound(whole.height() * 2.0 / 3.0);
    EXPECT_NEAR(bandOf(added).top(), whole.top() + third1, k_px) << "three words: thirds, in their order";
    EXPECT_NEAR(bandOf(added).bottom(), whole.top() + third2, k_px);
    EXPECT_NEAR(bandOf(third).top(), whole.top() + third2, k_px);
    ASSERT_EQ(balloon.words[1].id, stray.id);
    EXPECT_NEAR(balloon.words[1].frame.top.value_or(0), half, k_px) << "another seat's words untouched";

    // Put in the script's order: the last said comes first, the others after it as they were.
    E::orderSeat(balloon, seat, {third});
    EXPECT_EQ(balloon.words[0].id, third);
    EXPECT_EQ(balloon.words[1].id, stray.id) << "another seat's words keep their place";
    EXPECT_EQ(balloon.words[2].id, first);
    EXPECT_EQ(balloon.words[3].id, added);
    EXPECT_NEAR(bandOf(third).top(), whole.top(), k_px);
    EXPECT_NEAR(bandOf(third).bottom(), whole.top() + third1, k_px);
    EXPECT_NEAR(bandOf(added).bottom(), whole.bottom(), k_px);
    EXPECT_TRUE(E::sayOn(balloon, ElementId::mint(), QStringLiteral("x")).isNull()) << "no such bubble";
    EXPECT_TRUE(E::removeWords(balloon, third));
    EXPECT_TRUE(E::removeWords(balloon, stray.id));

    EXPECT_TRUE(E::removeWords(balloon, added));
    EXPECT_FALSE(E::removeWords(balloon, first)) << "the last words stay";
    EXPECT_FALSE(E::removeWords(balloon, added)) << "gone already";

    // A text taller than its band: the body grows down, its top left corner kept, until each band holds its text.
    const Body      before = *bodyOf(balloon, seat);
    const ElementId tall   = E::sayOn(balloon, seat, QStringLiteral("A\nB\nC\nD\nE\nF\nG\nH\nI\nJ"));
    E::orderSeat(balloon, seat, {});
    const Body& grown = *bodyOf(balloon, seat);
    EXPECT_GT(grown.size.height(), before.size.height()) << "taller";
    EXPECT_NEAR(grown.place.pos.x(), before.place.pos.x(), k_px) << "the top left corner kept";
    EXPECT_NEAR(grown.place.pos.y(), before.place.pos.y(), k_px);
    for (const Words& w : balloon.words)
        EXPECT_FALSE(Geometry::textOverflows(balloon, w)) << "each band holds its text: " << w.text.body.toStdString();
    EXPECT_FALSE(tall.isNull());

    Composition picture = pictureObject("p.png");
    EXPECT_FALSE(E::addWords(picture, {}).isNull()) << "a picture's words sit on it";
    Composition text = textObject();
    EXPECT_TRUE(E::addWords(text, {}).isNull()) << "a text object is its one words";
    EXPECT_EQ(text.words.size(), 1);
}

/**
 * \brief *Add mask to object* covers the right third of the frame and reaches past it, its edge soft along its
 *        outline (Fade Edge), under an id of its own; an object has one mask, and removing it takes it away.
 */
TEST(Edits, AMaskCoversTheRightThirdAndThereIsOne)
{
    namespace E = StripEdit::Edits;
    Composition  a     = balloonObject();
    const QRectF frame = frameOf(a);
    const QSet<ElementId> before = idsOf(a);
    const ElementId       id     = E::addMask(a);
    ASSERT_FALSE(id.isNull());
    EXPECT_FALSE(before.contains(id)) << "an id of its own";
    ASSERT_TRUE(a.mask);
    EXPECT_EQ(a.mask->id, id);
    ASSERT_EQ(a.mask->regions.size(), 1);
    const QRectF region(a.mask->regions[0].place.pos, QSizeF(a.mask->regions[0].size));
    const qreal  inside = qRound(frame.width() / 3.0);
    EXPECT_EQ(region.left(), frame.right() - inside);
    EXPECT_GT(region.right(), frame.right()) << "past the frame, where an Edge fade shows nothing back";
    EXPECT_LT(region.top(), frame.top());
    EXPECT_GT(region.bottom(), frame.bottom());
    EXPECT_EQ(a.mask->shape, Mask::Fade::Edge) << "a soft edge following what is painted";
    constexpr qreal k_px = 1e-9;
    EXPECT_NEAR(a.mask->edgeWidth, Mask::k_defaultEdgeWidth, k_px);
    EXPECT_FALSE(a.mask->fade) << "no line";

    // Its region a Curve of four sharp corners: shape editing offers nodes and "+", no corner radius, and nothing
    // of a fade's (an Edge has no handles).
    const Body& own = a.mask->regions[0];
    EXPECT_EQ(own.shape.kind, ShapeProperties::Kind::Curve);
    EXPECT_EQ(own.shape.nodes.size(), 4);
    EXPECT_EQ(Geometry::outlineOf(own, region, a.seed).boundingRect(), region);
    Geometry::HandleContext context;
    context.body = id;
    const QList<Geometry::Handle> handles = Geometry::handlesOf(a, context);
    ASSERT_FALSE(handles.isEmpty());
    for (const Geometry::Handle& h : handles) {
        EXPECT_EQ(h.element, own.id) << "the region's alone";
        EXPECT_NE(h.part, int(Geometry::ShapePart::Radius)) << "no corner radius";
    }

    EXPECT_TRUE(E::addMask(a).isNull()) << "one mask";
    EXPECT_TRUE(E::removeMask(a));
    EXPECT_FALSE(a.mask);
    EXPECT_FALSE(E::removeMask(a));

    Composition picture = pictureObject("p.png");
    EXPECT_FALSE(E::addMask(picture).isNull()) << "a picture is masked as a balloon is";
}

TEST(Edits, ATailAddedGoesWhereTheFirstGoesThenOppositeTheLast)
{
    namespace E = StripEdit::Edits;
    Composition a = balloonObject();
    a.balloon->tails.clear();
    ASSERT_EQ(E::addTail(a), 0);
    ASSERT_EQ(a.balloon->tails.size(), 1);
    const QPointF first = a.balloon->tails[0].tail.tip;
    EXPECT_EQ(first, firstTailTip(sizeOf(a))) << "where a reader expects a speaker";

    ASSERT_EQ(E::addTail(a), 1);
    ASSERT_EQ(a.balloon->tails.size(), 2);
    const QPointF second = a.balloon->tails[1].tail.tip;
    EXPECT_NEAR(second.x(), sizeOf(a).width() - first.x(), k_tolerance) << "mirrored across the bubble";
    EXPECT_NEAR(second.y(), first.y(), k_tolerance);

    Composition picture = pictureObject("p.png");
    EXPECT_EQ(E::addTail(picture), -1) << "nothing to grow a tail from";
}

namespace {

constexpr qreal k_fit = 0.5;    //!< How near a stroke's regions keep to it, in the object's pixels.
constexpr qreal k_dab = 20.0;   //!< A dab's radius.

//! A press of the brush at @p at, @p radius round.
QPainterPath dab(const QPointF& at, qreal radius = k_dab)
{
    QPainterPath p;
    p.addEllipse(at, radius, radius);
    return p;
}

//! A rectangle of the brush or the eraser.
QPainterPath bar(const QRectF& r)
{
    QPainterPath p;
    p.addRect(r);
    return p;
}

//! Whether @p c's mask has a region over @p at.
bool coveredAt(const Composition& c, const QPointF& at)
{
    return c.mask && Geometry::maskOutline(*c.mask, c.seed).contains(at);
}

} // namespace

/**
 * \brief Each mask tool's area, as the gesture draws it: the brush's track a size across (a dab for a click), a box
 *        from its two points (square with Shift, centred with Alt), an ellipse in it, an outline closed; none for too
 *        few points. A polygon's edge with Shift turns onto 45°, its length kept. The wand takes a colour's pixels
 *        round a click, through side neighbours only, within its tolerance, a speck's holes with them and the bigger
 *        ones kept, grown when asked; nothing for a click off the page.
 */
TEST(Edits, AMaskToolDrawsItsArea)
{
    using StripEdit::BoxDraw;
    using StripEdit::MaskStroke;
    using StripEdit::maskArea;
    constexpr qreal k_size = 10.0;
    constexpr qreal k_px   = 1e-6;

    const QPainterPath click = maskArea(MaskStroke::Brush, {{20, 20}}, k_size);
    EXPECT_TRUE(click.contains(QPointF(20 + k_size / 2 - 1, 20)));
    EXPECT_FALSE(click.contains(QPointF(20 + k_size / 2 + 1, 20)));
    const QPainterPath track = maskArea(MaskStroke::Brush, {{0, 0}, {100, 0}}, k_size);
    EXPECT_TRUE(track.contains(QPointF(50, k_size / 2 - 1))) << "the track is a size across";
    EXPECT_FALSE(track.contains(QPointF(50, k_size / 2 + 1)));
    EXPECT_TRUE(track.contains(QPointF(-k_size / 2 + 1, 0))) << "round caps";

    const QPolygonF drag{{10, 10}, {40, 30}};
    const QRectF    box = maskArea(MaskStroke::Rectangle, drag, k_size).boundingRect();
    EXPECT_NEAR(box.left(), 10, k_px);
    EXPECT_NEAR(box.top(), 10, k_px);
    EXPECT_NEAR(box.right(), 40, k_px);
    EXPECT_NEAR(box.bottom(), 30, k_px);
    const QRectF square = maskArea(MaskStroke::Rectangle, drag, k_size, BoxDraw{true, false}).boundingRect();
    EXPECT_NEAR(square.width(), 30, k_px) << "Shift: its longer side";
    EXPECT_NEAR(square.height(), 30, k_px);
    const QRectF centred = maskArea(MaskStroke::Rectangle, drag, k_size, BoxDraw{false, true}).boundingRect();
    EXPECT_NEAR(centred.center().x(), 10, k_px) << "Alt: the press is its centre";
    EXPECT_NEAR(centred.center().y(), 10, k_px);
    EXPECT_NEAR(centred.width(), 60, k_px);
    const QPainterPath ellipse = maskArea(MaskStroke::Ellipse, drag, k_size);
    EXPECT_TRUE(ellipse.contains(QPointF(25, 20)));
    EXPECT_FALSE(ellipse.contains(QPointF(11, 11))) << "the box's corner is outside the ellipse";
    EXPECT_TRUE(maskArea(MaskStroke::Rectangle, {{10, 10}, {10, 30}}, k_size).isEmpty()) << "a box with no width";

    const QPolygonF triangle{{0, 0}, {100, 0}, {0, 100}};
    for (const MaskStroke outline : {MaskStroke::Freehand, MaskStroke::Polygon}) {
        const QPainterPath closed = maskArea(outline, triangle, k_size);
        EXPECT_TRUE(closed.contains(QPointF(20, 20))) << "closed back to the start";
        EXPECT_FALSE(closed.contains(QPointF(80, 80)));
        EXPECT_TRUE(maskArea(outline, {{0, 0}, {100, 0}}, k_size).isEmpty()) << "two points close round nothing";
    }

    const QPointF snapped = StripEdit::snappedTo45({0, 0}, {100, 10});
    EXPECT_NEAR(snapped.x(), std::hypot(100.0, 10.0), k_px) << "onto the horizontal, its length kept";
    EXPECT_NEAR(snapped.y(), 0, k_px);
    const QPointF diagonal = StripEdit::snappedTo45({0, 0}, {50, 45});
    EXPECT_NEAR(diagonal.x(), diagonal.y(), k_px) << "onto the diagonal";

    // The wand, on a white page with a black frame: inside it a speck, a hole too big for one, and a near white.
    using StripEdit::wandArea;
    constexpr int k_tolerance = 32;
    constexpr int k_nearWhite = 255 - 10;   //!< Within the tolerance of white, and not within 5.
    QImage page(100, 100, QImage::Format_RGB32);
    page.fill(Qt::white);
    for (int i = 20; i < 80; ++i)
        for (const int line : {20, 21, 78, 79}) {
            page.setPixel(i, line, qRgb(0, 0, 0));
            page.setPixel(line, i, qRgb(0, 0, 0));
        }
    page.setPixel(35, 35, qRgb(128, 128, 128));                            // a speck: one pixel
    for (int y = 22; y < 25; ++y)
        for (int x = 50; x < 54; ++x)
            page.setPixel(x, y, qRgb(0, 0, 0));                            // a notch in the frame: small, not a hole
    for (int i = 0; i <= 18; ++i)
        page.setPixel(22 + i, 40 - i, qRgb(0, 0, 0));                      // a line a pixel wide cuts a corner off
    for (int y = 40; y < 50; ++y)
        for (int x = 40; x < 50; ++x)
            page.setPixel(x, y, qRgb(0, 0, 0));                            // a hole: 100 pixels
    for (int x = 22; x < 78; ++x)
        page.setPixel(x, 62, qRgb(k_nearWhite, k_nearWhite, k_nearWhite)); // a near white line, the frame to frame
    const QPainterPath inside = wandArea(page, {50, 30}, k_tolerance, 0.0);
    EXPECT_EQ(inside.boundingRect(), QRectF(22, 22, 56, 56)) << "up to the frame, along the pixels' edges";
    EXPECT_TRUE(inside.contains(QPointF(30.5, 62.5))) << "a near colour is taken";
    EXPECT_TRUE(inside.contains(QPointF(35.5, 35.5))) << "a speck is taken with the area";
    EXPECT_FALSE(inside.contains(QPointF(45.5, 45.5))) << "a hole past a speck's size is kept";
    EXPECT_FALSE(inside.contains(QPointF(51.5, 22.5))) << "a notch open to the outside is no hole, however small";
    EXPECT_FALSE(inside.contains(QPointF(10.5, 10.5))) << "past the frame is not reached";
    EXPECT_FALSE(inside.contains(QPointF(24.5, 24.5))) << "nor through a diagonal line: side neighbours only";
    const QPainterPath strict = wandArea(page, {50, 30}, 5, 0.0);
    EXPECT_FALSE(strict.contains(QPointF(30.5, 62.5))) << "a tighter tolerance leaves the near white";
    EXPECT_FALSE(strict.contains(QPointF(50.5, 70.5))) << "...and what is past it, as a line across the frame";
    const QPainterPath grown = wandArea(page, {50, 30}, k_tolerance, 3.0);
    EXPECT_TRUE(grown.contains(QPointF(20.5, 50.5))) << "grown over the frame's line";
    EXPECT_FALSE(grown.contains(QPointF(17.5, 50.5)));
    EXPECT_TRUE(wandArea(page, {100, 50}, k_tolerance, 0.0).isEmpty()) << "a click off the page takes nothing";
}

/**
 * \brief A mask tool's area added hides and subtracted shows, in as few regions as lie apart: an area apart is a region
 *        of its own, one that meets two joins them, one subtracted cutting one through leaves two, one subtracted
 *        inside cuts a hole (an island in it, painted over it filled), and subtracted to nothing the mask goes. With Keep inside it is the other way round. The fade stays where it
 *        was.
 */
TEST(Edits, AMaskToolsAreaIsAddedAndSubtractedInRegionsApart)
{
    namespace E = StripEdit::Edits;
    Composition a = balloonObject();
    EXPECT_FALSE(E::paintMask(a, dab({50, 50}), false, k_fit)) << "nothing is hidden to show";
    ASSERT_TRUE(E::paintMask(a, dab({50, 50}), true, k_fit)) << "the first stroke makes the mask";
    ASSERT_TRUE(a.mask);
    ASSERT_EQ(a.mask->regions.size(), 1);
    EXPECT_EQ(a.mask->regions[0].shape.kind, ShapeProperties::Kind::Curve);
    EXPECT_TRUE(coveredAt(a, {50, 50}));
    EXPECT_FALSE(coveredAt(a, {50 + k_dab + 1, 50}));
    EXPECT_FALSE(E::paintMask(a, dab({50, 50}, k_dab / 2), true, k_fit)) << "hidden already";

    const Body first = a.mask->regions[0];
    ASSERT_TRUE(E::paintMask(a, dab({200, 50}), true, k_fit));
    ASSERT_EQ(a.mask->regions.size(), 2) << "an area apart is a region of its own";
    EXPECT_EQ(a.mask->regions[0], first) << "a region the area does not meet keeps its nodes";

    ASSERT_TRUE(E::paintMask(a, bar({50, 45, 150, 10}), true, k_fit));
    EXPECT_EQ(a.mask->regions.size(), 1) << "an area meeting both joins them";
    EXPECT_TRUE(coveredAt(a, {125, 50}));

    ASSERT_TRUE(E::paintMask(a, bar({115, 0, 20, 100}), false, k_fit));
    EXPECT_EQ(a.mask->regions.size(), 2) << "subtracted cutting it through, it leaves two";
    EXPECT_FALSE(coveredAt(a, {125, 50}));
    ASSERT_TRUE(E::paintMask(a, dab({50, 50}, k_dab / 2), false, k_fit)) << "subtracted inside, it cuts a hole";
    ASSERT_EQ(a.mask->holes.size(), 1);
    ASSERT_EQ(a.mask->regions.size(), 2);
    EXPECT_FALSE(coveredAt(a, {50, 50})) << "the hole shows";
    EXPECT_TRUE(coveredAt(a, {50 + 0.75 * k_dab, 50})) << "round it, hidden";
    EXPECT_TRUE(compositionFromJson(toJson(a)) == a) << "the hole read back";
    {
        // Its nodes are edited as a region's, under its own id; resized with the object, it keeps its place in it.
        const Body& hole = a.mask->holes[0];
        Geometry::HandleContext context;
        context.body = a.mask->id;
        const QList<Geometry::Handle> handles = Geometry::handlesOf(a, context);
        EXPECT_TRUE(std::any_of(handles.cbegin(), handles.cend(),
                                [&](const Geometry::Handle& h) { return h.element == hole.id; }));
        Composition twice = a;
        resize(twice, sizeOf(a) * 2);
        EXPECT_FALSE(coveredAt(twice, frameOf(twice).topLeft() + (QPointF(50, 50) - frameOf(a).topLeft()) * 2))
            << "the hole grown with the object";
        // Dragged past its region's edge, the part outside hides nothing.
        Composition past = a;
        past.mask->holes[0].place.pos += QPointF(0, 3 * k_dab);
        EXPECT_FALSE(coveredAt(past, {50, 50 + 3 * k_dab}));
        // Its outline is remembered, being slow to cut, but never for another hole or another deal of its edge.
        EXPECT_TRUE(coveredAt(past, {50, 50})) << "where the hole was, hidden again";
        Composition rough = a;
        rough.mask->holes[0].shape.edge               = ShapeProperties::Edge::Zigzag;
        rough.mask->holes[0].shape.teeth.depth        = k_dab / 4;
        rough.mask->holes[0].shape.teeth.irregularity = 100;
        EXPECT_NE(Geometry::maskOutline(*rough.mask, 1), Geometry::maskOutline(*rough.mask, 2)) << "dealt anew";
    }
    ASSERT_TRUE(E::paintMask(a, dab({50, 50}, k_dab / 5), true, k_fit)) << "added inside the hole: an island";
    EXPECT_EQ(a.mask->regions.size(), 3);
    EXPECT_EQ(a.mask->holes.size(), 1);
    EXPECT_TRUE(coveredAt(a, {50, 50}));
    EXPECT_FALSE(coveredAt(a, {50 + 0.35 * k_dab, 50})) << "between the island and the hole's edge";
    ASSERT_TRUE(E::paintMask(a, dab({50, 50}, 0.75 * k_dab), true, k_fit)) << "added over the hole: filled";
    EXPECT_TRUE(a.mask->holes.isEmpty());
    EXPECT_EQ(a.mask->regions.size(), 2);
    EXPECT_TRUE(coveredAt(a, {50 + 0.35 * k_dab, 50}));

    ASSERT_TRUE(E::paintMask(a, bar({0, 0, 300, 100}), false, k_fit));
    EXPECT_FALSE(a.mask) << "subtracted to nothing, the mask goes";

    // A ring wide enough that its outer edge is far from its hole's.
    constexpr qreal  k_ring = 5 * k_dab;
    const QPointF    mid(150, 150);
    ASSERT_TRUE(E::paintMask(a, dab(mid, k_ring).subtracted(dab(mid, k_dab / 2)), true, k_fit));
    ASSERT_EQ(a.mask->regions.size(), 1) << "a ring painted round";
    ASSERT_EQ(a.mask->holes.size(), 1) << "its hole kept";
    EXPECT_FALSE(coveredAt(a, mid));
    // Fade Edge fades round a hole as round the outline: a quarter width out from the hole's edge, partly hidden.
    a.mask->shape         = Mask::Fade::Edge;
    const QPointF nearHole = mid + QPointF(k_dab / 2 + a.mask->edgeWidth / 4, 0);
    constexpr qreal k_cover = 1e-6;   // hidden wholly, within rounding
    EXPECT_LT(Geometry::maskCover(*a.mask, a.seed, nearHole), 1.0 - k_cover);
    a.mask->holes.clear();
    EXPECT_NEAR(Geometry::maskCover(*a.mask, a.seed, nearHole), 1.0, k_cover) << "with no hole, hidden wholly there";

    // A box taken from a round region, in from its edge: its sides stay straight, whichever way the edge runs where
    // they meet it (a side has a point only at each end: nothing between them holds the fitted curve to it).
    constexpr qreal k_blob = 100.0, k_side = 1.5;
    for (qreal top = 110.0; top <= 260.0; top += 10.0) {
        Composition b = balloonObject();
        ASSERT_TRUE(E::paintMask(b, dab({200, 200}, k_blob), true, k_fit));
        const QRectF cut(150, top, 200, 30);
        ASSERT_TRUE(E::paintMask(b, bar(cut), false, k_fit));
        const QPainterPath round = dab({200, 200}, k_blob - 2 * k_side);
        for (qreal x = cut.left() + 2 * k_side; x < cut.right(); x += 2.0)
            for (const auto& [y, outside] : {std::pair{cut.top() - k_side, true}, {cut.top() + k_side, false},
                                             {cut.bottom() - k_side, false}, {cut.bottom() + k_side, true}}) {
                if (!round.contains(QPointF(x, y)))
                    continue;   // near the round edge, or past it
                EXPECT_EQ(coveredAt(b, {x, y}), outside) << "a side bent, the box at " << top << ", at " << x << ", " << y;
            }
    }

    // Keep inside: the regions are what shows, so Add takes from them and Subtract adds to them.
    Composition k = balloonObject();
    ASSERT_TRUE(E::paintMask(k, dab({50, 50}), true, k_fit));
    k.mask->keepInside = true;
    ASSERT_TRUE(E::paintMask(k, dab({50 + k_dab, 50}, k_dab / 2), true, k_fit));
    EXPECT_FALSE(coveredAt(k, {50 + k_dab - 2, 50})) << "Add hides: it takes from what shows";
    ASSERT_TRUE(E::paintMask(k, dab({200, 50}), false, k_fit));
    EXPECT_EQ(k.mask->regions.size(), 2) << "Subtract shows: it adds";

    // The fade stays on the object where it was, though the box round the regions grows.
    Composition f = balloonObject();
    ASSERT_TRUE(E::paintMask(f, dab({50, 50}), true, k_fit));
    f.mask->shape = Mask::Fade::Linear;
    f.mask->fade  = QLineF(0.0, 0.5, 1.0, 0.5);
    const QLineF line = *Geometry::maskFade(*f.mask);
    ASSERT_TRUE(E::paintMask(f, dab({80, 50}), true, k_fit));
    constexpr qreal k_px = 1e-9;
    const QLineF    moved = *Geometry::maskFade(*f.mask);
    EXPECT_NEAR(moved.x1(), line.x1(), k_px);
    EXPECT_NEAR(moved.y1(), line.y1(), k_px);
    EXPECT_NEAR(moved.x2(), line.x2(), k_px);
    EXPECT_NEAR(moved.y2(), line.y2(), k_px);

    // The cross's centre and its right arm, in pixels. Saved in tenths of a per cent, of a box and an arm a couple of
    // hundred pixels long: that rounding moves them a fraction of a pixel.
    constexpr qreal k_roundedPx = 0.25;
    const auto cross = [](const Mask& m) {
        const QRectF  box = Geometry::maskBox(m);
        const Paint&  t   = m.tone;
        const QPointF c   = box.topLeft() + QPointF(box.width() * t.fadeCentreX, box.height() * t.fadeCentreY) / 100.0;
        const qreal   arm = box.right() - c.x();
        return std::array<qreal, 4>{c.x(), c.y(), c.x() + arm * t.fadeRightFrom / 100.0,
                                    c.x() + arm * t.fadeRightTo / 100.0};
    };
    f.mask->shape              = Mask::Fade::Rectangle;
    f.mask->tone.fadeCentreX   = 40.0;
    f.mask->tone.fadeRightFrom = 20.0;
    f.mask->tone.fadeRightTo   = 80.0;
    const auto was = cross(*f.mask);
    ASSERT_TRUE(E::paintMask(f, dab({140, 50}), true, k_fit));
    const auto now = cross(*f.mask);
    for (size_t i = 0; i < was.size(); ++i)
        EXPECT_NEAR(now[i], was[i], k_roundedPx) << "at " << i;
    EXPECT_NEAR(f.mask->tone.fadeLeftFrom, 100.0, k_px) << "a side that does not fade still does not";
}

TEST(Document, ItHoldsTheCompositionsOfTheOverlaysItHoldsAndNothingElse)
{
    Document          d = three();
    Composition::Map  fed;
    fed.insert("a", balloonObject());
    fed.insert("orphan", balloonObject());   // no overlay: no object
    std::vector<Document::Overlay> list = d.overlays();
    d.reset(list, fed, {});
    EXPECT_TRUE(d.composition("a").has_value());
    EXPECT_FALSE(d.composition("b").has_value()) << "a picture never lettered has none";
    EXPECT_FALSE(d.composition("orphan").has_value());
    EXPECT_EQ(d.compositions().size(), 1);

    Composition said    = *d.composition("a");
    textOf(said).body   = QStringLiteral("said");
    EXPECT_TRUE(d.setComposition("a", said));
    EXPECT_FALSE(d.setComposition("a", said)) << "the same again is no change";
    EXPECT_EQ(textOf(*d.composition("a")).body, QStringLiteral("said"));
    EXPECT_FALSE(d.setComposition("gone", said)) << "no overlay, no composition";

    d.remove({"a"});
    EXPECT_FALSE(d.composition("a").has_value());
    EXPECT_TRUE(d.compositions().isEmpty());
}

TEST(Document, AGroupGathersItsMembersAndNeverSplits)
{
    Document      d = of({"a", "b", "c", "d", "e"});
    const QString g = QStringLiteral("grp-1");
    ASSERT_TRUE(d.group({"b", "d"}, g, QStringLiteral("Group 1")));
    EXPECT_FALSE(d.group({"a"}, g, QStringLiteral("Group 2"))) << "a uid it has";
    EXPECT_EQ(order(d), QStringList({"a", "c", "b", "d", "e"})) << "next to the topmost of them, in their order";
    EXPECT_EQ(groupOf(d, "b"), g.toStdString());
    EXPECT_EQ(groupOf(d, "c"), std::string{});
    ASSERT_EQ(d.groups().size(), 1u);
    EXPECT_EQ(d.groups().front().name, "Group 1");

    EXPECT_TRUE(d.addToGroup({"a"}, g));
    EXPECT_EQ(order(d), QStringList({"c", "a", "b", "d", "e"})) << "to the group, which stays where it is";
    EXPECT_FALSE(d.addToGroup({"a"}, g)) << "in it already";
    EXPECT_FALSE(d.addToGroup({"c"}, QStringLiteral("grp-none")));

    EXPECT_TRUE(d.removeFromGroup({"b"}));
    EXPECT_EQ(order(d), QStringList({"c", "a", "d", "b", "e"})) << "from between them, to just above them";
    EXPECT_EQ(groupOf(d, "b"), std::string{});
    EXPECT_TRUE(d.removeFromGroup({"a"}));
    EXPECT_EQ(order(d), QStringList({"c", "a", "d", "b", "e"})) << "at its edge, where it stood";

    // A row dragged into a group's rows joins it; dragged out, leaves it.
    const QStringList rows = order(d);
    EXPECT_EQ(d.setOrder(rows, {{"d", g}, {"b", g}}), Document::Reorder::Done);
    EXPECT_EQ(groupOf(d, "b"), g.toStdString());
    EXPECT_EQ(d.setOrder(rows, {{"d", g}, {"b", g}}), Document::Reorder::Unchanged);
    EXPECT_EQ(d.setOrder(rows, {{"b", g}}), Document::Reorder::Done) << "the same order, but d left";
    EXPECT_EQ(groupOf(d, "d"), std::string{});
    EXPECT_FALSE(d.removeFromGroup({"a", "c"})) << "in none";

    Document      f = of({"a", "b", "c", "d"});
    ASSERT_TRUE(f.group({"a"}, g, QStringLiteral("Group 1")));
    EXPECT_TRUE(f.addToGroup({"d"}, g));
    EXPECT_EQ(order(f), QStringList({"a", "d", "b", "c"})) << "down to the group, not the group up to it";

    // Grouped again from inside another group: it leaves that one whole.
    Document      e  = of({"a", "b", "c", "d"});
    const QString g1 = QStringLiteral("grp-1");
    const QString g2 = QStringLiteral("grp-2");
    ASSERT_TRUE(e.group({"a", "b", "c"}, g1, QStringLiteral("Group 1")));
    ASSERT_TRUE(e.group({"b"}, g2, QStringLiteral("Group 2")));
    EXPECT_EQ(order(e), QStringList({"a", "c", "b", "d"}));
    EXPECT_EQ(groupOf(e, "b"), g2.toStdString());
    EXPECT_EQ(groupOf(e, "c"), g1.toStdString());
    EXPECT_FALSE(e.group({"x"}, QStringLiteral("grp-3"), QStringLiteral("Group 3"))) << "of none it holds";
    EXPECT_EQ(e.groups().size(), 2u);

    // Its last member gone, a group stays; ungrouped, its members stay where they are.
    EXPECT_TRUE(e.removeFromGroup({"b"}));
    EXPECT_EQ(e.groups().size(), 2u);
    EXPECT_TRUE(e.ungroup(g1));
    EXPECT_FALSE(e.ungroup(g1));
    EXPECT_EQ(order(e), QStringList({"a", "c", "b", "d"}));
    EXPECT_EQ(groupOf(e, "a"), std::string{});
    EXPECT_TRUE(e.overlay("a")->groupUid.empty()) << "no uid left naming a group that is gone";
    EXPECT_EQ(e.groups().size(), 1u);
}

TEST(Document, AGroupMovesAsOneRowAndItsMembersWithinIt)
{
    // Back to front: a, [b, c in g], d.
    Document      d = of({"a", "b", "c", "d"});
    const QString g = QStringLiteral("grp-1");
    ASSERT_TRUE(d.group({"b", "c"}, g, QStringLiteral("Group 1")));
    ASSERT_EQ(order(d), (QStringList{"a", "b", "c", "d"}));

    EXPECT_FALSE(d.canMove({"c"}, true)) << "a member stops at its group's edge";
    EXPECT_FALSE(d.move({"c"}, true, /*toEnd=*/true));
    EXPECT_FALSE(d.move({"b"}, false));
    EXPECT_TRUE(d.move({"b"}, true)) << "among its members";
    EXPECT_EQ(order(d), (QStringList{"a", "c", "b", "d"}));

    EXPECT_TRUE(d.move({"a"}, true)) << "an object in none passes the whole group";
    EXPECT_EQ(order(d), (QStringList{"c", "b", "a", "d"}));
    EXPECT_TRUE(d.move({"b", "c"}, true, /*toEnd=*/true)) << "the whole group, as one row";
    EXPECT_EQ(order(d), (QStringList{"a", "d", "c", "b"}));
    EXPECT_TRUE(d.move({"b", "c", "d"}, false)) << "a group and an object, keeping their order";
    EXPECT_EQ(order(d), (QStringList{"d", "c", "b", "a"}));
    EXPECT_EQ(groupOf(d, "c"), g.toStdString());
    EXPECT_EQ(groupOf(d, "a"), std::string{}) << "nobody joined or left";
}

TEST(Document, AGroupIsMutedAndIsTheReachOfItsMasks)
{
    Document      d = of({"a", "b", "c", "d"});
    const QString g = QStringLiteral("grp-1");
    ASSERT_TRUE(d.group({"b", "c"}, g, QStringLiteral("Group 1")));
    const auto    at = [&](const char* uid) { return *d.overlay(QString::fromLatin1(uid)); };

    EXPECT_TRUE(d.reaches(at("c"), at("b"))) << "a mask in a group cuts its group";
    EXPECT_FALSE(d.reaches(at("c"), at("a"))) << "and nothing else";
    EXPECT_TRUE(d.reaches(at("d"), at("b"))) << "a mask in none cuts every overlay, those in groups too";

    EXPECT_TRUE(d.isShown(at("b")));
    EXPECT_TRUE(d.setGroupEnabled(g, false));
    EXPECT_FALSE(d.setGroupEnabled(g, false));
    EXPECT_FALSE(d.isShown(at("b"))) << "its group muted";
    EXPECT_TRUE(d.overlay("b")->enabled) << "its own switch kept for when the group is back";
    EXPECT_TRUE(d.isShown(at("a")));

    EXPECT_TRUE(d.renameGroup(g, QStringLiteral("Sfx")));
    EXPECT_FALSE(d.renameGroup(g, QStringLiteral("Sfx")));
    EXPECT_TRUE(d.setGroupCollapsed(g, true));
    EXPECT_FALSE(d.setGroupCollapsed(g, true));
    EXPECT_EQ(d.groups().front().name, "Sfx");
    EXPECT_TRUE(d.groups().front().collapsed);

    // A group the file names but does not have is no group: shown, and reaching everything.
    std::vector<Document::Overlay> list = d.overlays();
    d.reset(list, {}, {});
    EXPECT_TRUE(d.isShown(at("b")));
    EXPECT_TRUE(d.reaches(at("c"), at("a")));
    EXPECT_EQ(d.overlay("b")->groupUid, g.toStdString()) << "the uid kept";
    EXPECT_EQ(d.setOrder(order(d), {}), Document::Reorder::Unchanged) << "shown in none, but not taken out";
    EXPECT_EQ(d.overlay("b")->groupUid, g.toStdString());

    // Restored: one record per group named, under the uid named, with the next free name; its members in it again.
    const QString                pattern = QStringLiteral("Restored group %1");
    std::vector<Document::Group> groups(1);
    groups.front().uid  = "grp-held";
    groups.front().name = "Restored group 1";
    list.front().groupUid = "grp-other";
    EXPECT_EQ(Document::restoreMissing(groups, list, pattern), 2) << "b and c name one group, a another";
    ASSERT_EQ(groups.size(), 3u);
    EXPECT_EQ(groups[1].uid, "grp-other") << "in composite order of first mention";
    EXPECT_EQ(groups[1].name, "Restored group 2") << "1 is taken";
    EXPECT_EQ(groups[2].uid, g.toStdString());
    EXPECT_EQ(groups[2].name, "Restored group 3");
    EXPECT_TRUE(groups[2].enabled);
    EXPECT_FALSE(groups[2].collapsed);
    d.reset(list, {}, groups);
    EXPECT_EQ(QString::fromStdString(d.groupOf(at("b"))->uid), g);
    EXPECT_EQ(Document::restoreMissing(groups, list, pattern), 0) << "none missing any more";
    EXPECT_EQ(Document::freeName({}, pattern), QStringLiteral("Restored group 1"));
}
