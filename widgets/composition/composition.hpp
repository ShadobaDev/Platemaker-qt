#ifndef COMPOSITION_HPP
#define COMPOSITION_HPP

#include <QHash>
#include <QJsonObject>
#include <QLineF>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QSize>
#include <QString>
#include <QtGlobal>

#include <optional>

#include "elementid.hpp"
#include "propertygroups.hpp"   // the groups the elements are made of

/**
 * @file
 * \brief What one object on the strip is made of: a background (a balloon or a picture, or none) and the words
 *        set over it.
 *
 * A **typed tree**, two levels deep: the composition holds its elements, and a balloon holds its bodies and
 * tails. What an object is, is which elements it has: a balloon is `{balloon, words}`, a text object
 * `{words}`, an artwork `{picture, words}`. Each element carries all its own properties; nothing points at a
 * shared look. The balloon owns its line, fill, texture and shadow, so every body and tail of it, unioned
 * and stroked once, wears one style by structure.
 *
 * Coordinates are strip-scale pixels in the composition's frame; what is placed by hand starts at its origin, what
 * is left of a chain, or an AI assistant wrote, where it is (sizedCorner()).
 */

/**
 * \brief The preset last applied to an object: where its look came from, as a hint. Nothing follows the
 *        preset once it is copied in — an edit to the object, or to the preset, leaves this as it was.
 */
struct PresetOrigin
{
    QString uid;    //!< The preset's (BubblePreset::uid); empty for none.
    QString name;   //!< Its name when applied: what is shown when the preset is not among the artist's.

    [[nodiscard]] bool isEmpty() const { return uid.isEmpty(); }
    [[nodiscard]] bool operator==(const PresetOrigin& o) const { return uid == o.uid && name == o.name; }
};

//! Where an element sits in its composition's frame. Only the position is edited; rotation and scale are kept.
struct Place
{
    QPointF pos;
    qreal   rotation = 0.0;   //!< Degrees, clockwise.
    qreal   scale    = 1.0;

    [[nodiscard]] bool operator==(const Place& o) const
    {
        return pos == o.pos && qFuzzyCompare(1.0 + rotation, 1.0 + o.rotation) && qFuzzyCompare(scale, o.scale);
    }
    [[nodiscard]] bool operator!=(const Place& o) const { return !(*this == o); }
};

//! One body of a balloon: its place, its size (what the words in it wrap in) and its own shape.
struct Body
{
    ElementId       id;
    Place           place;
    QSize           size;
    ShapeProperties shape;

    [[nodiscard]] bool operator==(const Body& o) const
    {
        return id == o.id && place == o.place && size == o.size && shape == o.shape;
    }
    [[nodiscard]] bool operator!=(const Body& o) const { return !(*this == o); }
};

/**
 * \brief One tail of a balloon, leaving from the body \c root: to its tip, or, as a **bridge**, to the body \c to.
 *
 * A bridge joins two bodies of one balloon into a chain (chain.hpp); it keeps a tail's width, bend and breaks,
 * and its tip is not read: it runs from its tail's anchor in \c root to \c toAnchor in \c to.
 */
struct BalloonTail
{
    ElementId id;
    ElementId root;                      //!< The body it leaves from.
    Tail      tail;                      //!< Its tip (in the composition's frame), anchor, width, bend and look.
    ElementId to;                        //!< A bridge's far body; none for a tail.
    QPointF   toAnchor = Tail::k_centre;  //!< A bridge's anchor in its far body (Tail::anchor); not read on a tail.
    /**
     * Its own share of the style seed: what its rough edge is dealt from, with the composition's seed. Minted with
     * the tail (newTail()) and copied with it, so a duplicate's tail looks the same; a file from before it was
     * kept reads the tail's id there, which is what the edge was dealt from then.
     */
    quint32   stream = 0;

    [[nodiscard]] bool isBridge() const { return !to.isNull(); }

    [[nodiscard]] bool operator==(const BalloonTail& o) const
    {
        return id == o.id && root == o.root && tail == o.tail && to == o.to && toAnchor == o.toAnchor
            && stream == o.stream;
    }
    [[nodiscard]] bool operator!=(const BalloonTail& o) const { return !(*this == o); }
};

//! How a balloon is drawn, whatever its shape: one value, so a preset carries it whole.
struct BalloonStyle
{
    StyleProperties   line;
    SkinProperties    fill;
    TextureProperties texture;
    EffectProperties  effects;
    TailLook          nextLook;   //!< The look a tail added to it takes (TailsProperties::nextLook).

    [[nodiscard]] bool operator==(const BalloonStyle& o) const
    {
        return line == o.line && fill == o.fill && texture == o.texture && effects == o.effects
            && nextLook == o.nextLook;
    }
    [[nodiscard]] bool operator!=(const BalloonStyle& o) const { return !(*this == o); }
};

//! A balloon as a preset or the tool options carry it: the shape its bodies take and the style it is drawn in.
struct BalloonLook
{
    ShapeProperties shape;
    BalloonStyle    style;

    [[nodiscard]] bool operator==(const BalloonLook& o) const { return shape == o.shape && style == o.style; }
};

//! The background the words sit on: one style for all its parts, and the parts.
struct Balloon
{
    ElementId          id;
    BalloonStyle       style;
    QList<Body>        bodies;
    QList<BalloonTail> tails;

    [[nodiscard]] bool operator==(const Balloon& o) const
    {
        return id == o.id && style == o.style && bodies == o.bodies && tails == o.tails;
    }
    [[nodiscard]] bool operator!=(const Balloon& o) const { return !(*this == o); }
};

/**
 * \brief Where words sit on their seat: four edges, each **set** — its distance in from the seat's inner box (a
 *        body's box less the stroke and the edge's teeth, a picture's whole box), in its pixels, negative past
 *        it — or **automatic** (none): that box's own edge. The frame keeps its distances from the seat's edges
 *        when the seat changes size.
 */
struct Frame
{
    std::optional<qreal> left, top, right, bottom;

    [[nodiscard]] bool operator==(const Frame& o) const
    {
        const auto same = [](const std::optional<qreal>& a, const std::optional<qreal>& b) {
            return a.has_value() == b.has_value() && (!a || qFuzzyCompare(1.0 + *a, 1.0 + *b));
        };
        return same(left, o.left) && same(top, o.top) && same(right, o.right) && same(bottom, o.bottom);
    }
    [[nodiscard]] bool operator!=(const Frame& o) const { return !(*this == o); }
};

/**
 * \brief Words and how they are set: the text, its lettering, and where they sit.
 *
 * They sit on a seat (\c seat, its id: a body, or the picture), in their \c frame on it; or, with no seat
 * (\c seat none), in their own \c box at \c place: a caption.
 */
struct Words
{
    ElementId      id;
    ElementId      seat;
    Place          place;   //!< Read only with no seat.
    QSize          box;     //!< Read only with no seat.
    TextProperties text;
    Frame          frame;   //!< Read only with a seat.

    [[nodiscard]] bool operator==(const Words& o) const
    {
        return id == o.id && seat == o.seat && place == o.place && box == o.box && text == o.text
            && frame == o.frame;
    }
    [[nodiscard]] bool operator!=(const Words& o) const { return !(*this == o); }
};

//! An imported picture: a file name in the workspace's `overlays/`, drawn at \c size.
struct Picture
{
    ElementId id;
    QString file;
    Place   place;
    QSize   size;

    [[nodiscard]] bool operator==(const Picture& o) const
    {
        return id == o.id && file == o.file && place == o.place && size == o.size;
    }
    [[nodiscard]] bool operator!=(const Picture& o) const { return !(*this == o); }
};

/**
 * \brief A cut out of the object's own drawing: where it hides what the object draws, as a layer mask does.
 *
 * Its \c regions are bodies' geometry (each a place, a size and a shape, outlined by Geometry::outlineOf()), in the
 * composition's frame, so they move with the object; resize() scales them with the object's box. They lie apart,
 * as few as can be: regions that meet are one. Inside them, but in their \c holes, the object is hidden. It fades by a shape (\c shape:
 * along a line, or by the fill's cross, a rectangle or ellipses, once over all of them on the box round them,
 * Geometry::maskBox(); or inwards from their outline), smoothly, through a pattern or a zigzag (\c transition).
 */
struct Mask
{
    ElementId   id;              //!< The mask's, as an element of the composition: what selects it.
    QList<Body> regions;         //!< Where it hides, each with an id of its own (whose nodes are edited).
    //! Cut out of the regions, each with an id of its own as a region has; one inside a region may hold a region again.
    QList<Body> holes;
    //! Fade Edge's width when a mask starts fading so: about a letter's stroke on a page, a soft edge.
    static constexpr qreal k_defaultEdgeWidth = 20.0;
    qreal edgeWidth = k_defaultEdgeWidth;   //!< Fade Edge: how deep from the outline it is hidden wholly, in pixels.
    //! The fade's shape. Persisted by name.
    enum class Fade { None, Linear, Rectangle, Ellipse, Edge };
    /**
     * How it fades. None, the default, hides the regions evenly. Linear, along `line`. Rectangle and Ellipse, by the
     * fill's cross on the regions' box (`tone`'s `fade…` fields, Geometry::fadeTone()): hidden wholly at the cross's
     * centre, not at all past its arms' ends, its corners square or on ellipses; turned over by `fadeReversed`. Edge,
     * inwards from the regions' outline: not at all on it, wholly `edgeWidth` deep and deeper.
     */
    Fade shape = Fade::None;
    /**
     * The Linear fade, as fractions of the regions' box: hidden wholly at its start, not at all at its end. Kept
     * while another shape is picked, so picking Linear again gives it back.
     */
    std::optional<QLineF> fade;
    /**
     * The transition's cell and the cross. Its `spacing` is from one mark, or tooth, to the next, its `angle` how far
     * a pattern is turned; its `fade…` fields are the cross. Its kind is not read (`transition` says it), nor its
     * `fadeRound` (the shape says it), nor its colours.
     */
    Paint tone;
    //! How it goes from hidden to shown. Persisted by name.
    enum class Transition { Smooth, Halftone, Hatch, CrossHatch, Zigzag, Torn };
    /**
     * Smooth, the default: gradually (gradients). Halftone, Hatch and CrossHatch break what it leaves into dots,
     * lines or a grid (`tone`'s spacing and angle). Zigzag cuts what it hides off by teeth `tone.spacing` wide, from
     * where it hides wholly to where it hides nothing: hidden or shown, never between. Torn likewise, by a ragged
     * front (tornDepth()), its wobble `tone.spacing` long. All by its fade (maskMarks()); with no fade it hides
     * evenly whatever this is.
     */
    Transition transition = Transition::Smooth;
    /**
     * The other way round: the regions are what shows, and everything of the object outside is hidden, as a
     * balloon tucked into a panel keeps what is inside the panel. A fade then shows wholly at its start and not at
     * all at its end.
     */
    bool keepInside = false;
    /**
     * A mask object's view on the strip: Hued draws what it covers at half opacity (black where it hides, white
     * where it keeps), Applied (false) only its effect. The editor's alone: kept with the object, never in the file
     * the render reads, which a mask always hides by and never shows.
     */
    bool hued = false;

    [[nodiscard]] bool operator==(const Mask& o) const
    {
        return id == o.id && regions == o.regions && holes == o.holes && qFuzzyCompare(1.0 + edgeWidth, 1.0 + o.edgeWidth) && fade == o.fade
            && shape == o.shape && tone == o.tone && keepInside == o.keepInside && hued == o.hued
            && transition == o.transition;
    }
    [[nodiscard]] bool operator!=(const Mask& o) const { return !(*this == o); }
};

/**
 * \brief What a censor does to what is below it on the strip, inside its balloon's body (cut by its own mask): covers
 *        it with the balloon's fill colour, or pixelates or blurs it (the library's censor role).
 */
struct Censor
{
    //! Persisted by name.
    enum class Effect { Solid, Pixelate, Blur };
    Effect effect = Effect::Pixelate;
    //! What the Censor tool starts each effect with, and how far it goes, in the composition's pixels.
    static constexpr qreal k_defaultPixelate = 16.0;
    static constexpr qreal k_defaultBlur     = 12.0;
    static constexpr qreal k_minSize         = 1.0;
    static constexpr qreal k_maxSize         = 200.0;
    /**
     * Pixelate's block, Blur's sigma, in the composition's pixels: scaled with the object, as its line's width is, so
     * the overlay's `censorSizeFrac` is this at the overlay's scale over the target width. Not read for Solid.
     */
    qreal size = k_defaultPixelate;

    //! @p e's starting size (Solid has none to start with; Pixelate's is given).
    [[nodiscard]] static constexpr qreal defaultSize(Effect e)
    {
        return e == Effect::Blur ? k_defaultBlur : k_defaultPixelate;
    }

    [[nodiscard]] bool operator==(const Censor& o) const
    {
        return effect == o.effect && qFuzzyCompare(1.0 + size, 1.0 + o.size);
    }
    [[nodiscard]] bool operator!=(const Censor& o) const { return !(*this == o); }
};

/**
 * \brief One object on the strip: one overlay, one SVG.
 *
 * At most one background: a balloon or a picture. Its elements' ids are unique in the project (ElementId), so an
 * element is addressed by its id wherever it sits, and keeps it when it moves to another composition.
 */
struct Composition
{
    std::optional<Balloon> balloon;
    std::optional<Picture> picture;
    QList<Words>           words;
    std::optional<Mask>    mask;          //!< What of its drawing it hides; none by default.
    std::optional<Censor>  censor;        //!< What its balloon does to the strip below it (isCensor()); none by default.
    quint32                seed   = 0;   //!< The style seed (topUpStyleSeed()).
    PresetOrigin           preset;

    //! One project's compositions, keyed by `StripOverlay::uid`.
    using Map = QHash<QString, Composition>;

    [[nodiscard]] bool operator==(const Composition& o) const
    {
        return balloon == o.balloon && picture == o.picture && words == o.words && mask == o.mask
            && censor == o.censor && seed == o.seed && preset == o.preset;
    }
    [[nodiscard]] bool operator!=(const Composition& o) const { return !(*this == o); }
};

//! The body @p w sits in, or none: words with no seat, on the picture, or on a seat the balloon does not have.
[[nodiscard]] const Body* seatOf(const Composition& c, const Words& w);

//! Whether @p w sit on a seat @p c has: a body (seatOf()) or the picture. Otherwise they keep their own box.
[[nodiscard]] bool seated(const Composition& c, const Words& w);

/**
 * \brief @p t's runs made tidy: in order, none overlapping (the earlier keeps the letters), each within the body,
 *        none overriding a field with the words' own value, none overriding nothing, two neighbours alike merged;
 *        one left over the whole text folded into the words' own lettering.
 */
void tidyRuns(TextProperties& t);

//! Whether any words of @p c has text: what makes a picture a file of ours, and offers the words' handles.
[[nodiscard]] bool lettered(const Composition& c);

/**
 * \brief The words the editor edits: @p c's first. ponytail: one until the editor picks one of several words.
 */
[[nodiscard]] const Words* wordsOf(const Composition& c);
[[nodiscard]] Words*       wordsOf(Composition& c);

//! The body the editor edits: the first of @p c's balloon; none without a balloon. ponytail: as wordsOf().
[[nodiscard]] const Body* bodyOf(const Composition& c);
[[nodiscard]] Body*       bodyOf(Composition& c);
//! @p c's body @p id, its first for none; none without a balloon or with no such body.
[[nodiscard]] const Body* bodyOf(const Composition& c, ElementId id);
[[nodiscard]] Body*       bodyOf(Composition& c, ElementId id);
/**
 * \brief @p c's mask's region @p id; for the mask's own id, its region when it has one alone (what the Shape section
 *        edits); none otherwise.
 */
[[nodiscard]] const Body* maskRegion(const Composition& c, ElementId id);
[[nodiscard]] Body*       maskRegion(Composition& c, ElementId id);

/**
 * \brief Whether @p c is a **mask object**: a mask and nothing else, no balloon, picture or words. It draws nothing;
 *        its overlay hides the overlays below it where its regions are (the library's mask role).
 */
[[nodiscard]] bool isMaskObject(const Composition& c);

/**
 * \brief Whether @p c is a **censor**: a balloon's body with a censor, no words. Solid, it is drawn as its balloon
 *        (its fill's colour, no line); Pixelate and Blur, its file draws its body hidden, what the library obscures.
 */
[[nodiscard]] bool isCensor(const Composition& c);
//! Whether @p c is a censor that **obscures** (Pixelate, Blur): the library's patch, not its own drawing.
[[nodiscard]] bool isObscuring(const Composition& c);

/**
 * \brief The rectangle the author dragged: the bodies', the picture's, and the box of words with no seat, as
 *        one; a mask object's, the box round its regions. Not what is drawn, which a tail may take past it
 *        (Geometry::bounds()).
 */
[[nodiscard]] QRectF frameOf(const Composition& c);

/**
 * \brief The size the grips drag: the first body's, or the picture's, or the first words' own box; a mask object's
 *        frame.
 */
[[nodiscard]] QSize sizeOf(const Composition& c);
//! Where the grips' box (sizeOf()) starts: the first body's place, or the picture's, or the first words' own; a mask
//! object's frame's corner. The origin for what is placed by hand, but not for a bubble left of a chain.
[[nodiscard]] QPointF sizedCorner(const Composition& c);
//! Sets sizeOf(): the first body's size; or the picture's; and the box of the words with no seat. A mask's
//! regions are scaled with it, from its top-left corner, so they keep their place on the object; a mask object's
//! are its size.
void resize(Composition& c, const QSize& size);
//! Scales @p mask's regions together, so the box round them (Geometry::maskBox()) becomes @p to.
void resizeMask(Mask& mask, const QRectF& to);

//! The size an object has before it is drawn on the strip: what a preset and the tool options show.
inline constexpr QSize k_defaultObjectSize{280, 160};

//! Words and nothing else: a text object, its words empty, in a box of @p size at the origin.
[[nodiscard]] Composition textObject(const QSize& size = k_defaultObjectSize);

//! A mask and nothing else: a mask object (isMaskObject()), one plain rectangle of @p size at the origin.
[[nodiscard]] Composition maskObject(const QSize& size = k_defaultObjectSize);

/**
 * \brief A censor (isCensor()) of @p censor: one sharp Box of @p size at the origin, its balloon drawing only its area
 *        (no line, filled black: Solid's colour).
 */
[[nodiscard]] Composition censorObject(const QSize& size, const Censor& censor);

/**
 * \brief A mask's region @p id: the rectangle @p rect as a Curve of its four sharp corners.
 *
 * A Curve from the start, so shape editing offers its nodes and their "+" as after a mask tool's stroke: a Box would
 * offer a corner radius, which a mask has not.
 */
[[nodiscard]] Body rectRegion(ElementId id, const QRectF& rect);

//! A new tail of body @p root, of @p tail: an id and an edge stream of its own (BalloonTail::stream).
[[nodiscard]] BalloonTail newTail(ElementId root, const Tail& tail);

//! Every element id @p c holds: its balloon, bodies, tails, picture, words, mask, regions and holes.
[[nodiscard]] QSet<ElementId> idsOf(const Composition& c);

/**
 * \brief Gives a fresh id to every element of @p c whose id is in @p taken, none, or already given in @p c, and
 *        rewrites what refers to it (a words' seat, a tail's root, a bridge's far body); adds @p c's ids to
 *        @p taken.
 *
 * What keeps ids unique in a project (ElementId), run where compositions come in: a workspace read, an object
 * created (a duplicate holds its original's ids), a file imported. An element whose id is free keeps it.
 * \return Whether any id changed.
 */
bool reissueIds(Composition& c, QSet<ElementId>& taken);

//! Every element id the compositions of @p compositions hold.
[[nodiscard]] QSet<ElementId> idsOf(const Composition::Map& compositions);

/**
 * \brief Makes the ids of @p compositions unique across them (reissueIds()), taking them in @p order: the first to
 *        hold an id keeps it. A key not in @p order is not looked at.
 * \return The keys whose composition changed.
 */
QStringList reissueIds(Composition::Map& compositions, const QStringList& order);

//! A picture of @p file at @p size (its own pixels), with empty words seated on it.
[[nodiscard]] Composition pictureObject(const QString& file, const QSize& size);

/**
 * \brief @p c given a balloon of @p look: one body of its shape where its first words' own box was, of its size,
 *        the words seated in it, and no tail. A composition with a background already comes back as it is.
 */
[[nodiscard]] Composition withBalloon(Composition c, const BalloonLook& look);

/**
 * \brief @p c with no balloon: the words that sat in a body in their own box, where that body was and of its
 *        size. The balloon's style and tails go with it (*Convert to text*).
 */
[[nodiscard]] Composition withoutBalloon(Composition c);

/**
 * \brief Whether @p c draws anything at random from its seed: a balloon whose line is not the solid one, with a
 *        texture, or with an irregular or torn edge on any body; a mask with a Torn transition, or an irregular or
 *        torn edge on a region or hole — so it needs a seed, and *Re-roll* has something to deal again.
 */
[[nodiscard]] bool usesSeed(const Composition& c);

/**
 * \brief Gives @p c a seed if it uses one (usesSeed()) and has none — **the one place that mints one**.
 *
 * The seed belongs to no property group, precisely so that no editor and no preset can copy it: a page of
 * marker balloons all wearing the same wobble is the failure it exists to prevent. Idempotent: a composition
 * that already has a seed keeps it, so re-styling never re-rolls the wobble.
 */
void topUpStyleSeed(Composition& c);

/**
 *  How much of the lettering names an object in a list. Long enough to tell two lines apart, short
 *  enough to leave room for what else a row carries.
 */
inline constexpr int k_labelChars = 32;

//! What to call a censor's effect on screen: Solid, Pixelate, Blur.
[[nodiscard]] QString censorEffectTitle(Censor::Effect e);

//! The first line of @p w's text, cut to k_labelChars with an ellipsis; empty when it says nothing.
[[nodiscard]] QString wordsLabel(const Words& w);

/**
 * \brief What to call @p c in the object stack: the first line of its words (wordsLabel()), or, with none, what it
 *        is in parentheses (its balloon's shape, or text; a censor with its effect).
 */
[[nodiscard]] QString objectLabel(const Composition& c);

/**
 * \brief The composition as its content: the JSON the workspace keeps with the overlay and the SVG copies.
 *
 * `{balloon: {id, style, bodies, tails}, picture, words, mask, censor, seed, preset}`, each
 * group an object and each section an object inside its group (a section's numbers left out while they are their
 * defaults). An id is an integer (ElementId::value()). A body is `{id, place, size, shape}`, a tail
 * `{id, root, stream, tip, width, bend, look}` and a bridge `to` too, words
 * `{id, text, seat, frame}` or, with no seat, `{id, text, place, box}`; a place is `{pos}`, with `rotation` and `scale`
 * only when they are not their defaults. A mask is `{id, regions}`, each region a body, with `holes` (bodies too) only when it has any, `fade`
 * (`[x1, y1, x2, y2]`) only when it has one, `fadeShape` (`linear`, `rectangle`, `ellipse`, `edge`) unless None,
 * `edgeWidth` unless its default, `transition` unless smooth, `tone` (`{spacing, angle, cross: [left from, to, right from,
 * to, top from, to, bottom from, to, centre x, y], reversed}`) unless it is its default, and `keepInside`
 * and `hued` only when true. A censor is `{effect, size}`, the effect `solid`, `pixelate` or `blur`; read only beside
 * a balloon.
 */
[[nodiscard]] QJsonObject toJson(const Composition& c);
/**
 * \brief The composition @p j describes (toJson()); what it leaves out is its default. A balloon with no body is
 *        not read, nor a picture beside a balloon. A tail with no `stream` (a file from before it was kept) takes
 *        its id as its stream, which is what its edge was dealt from then; a `nextId` (from then too) is not read.
 */
[[nodiscard]] Composition compositionFromJson(const QJsonObject& j);

/**
 * @name The parts a preset is made of, in the content's form (toJson()): a balloon's style `{line, fill, texture,
 *       effects, nextTail}`, a shape, a lettering. What a reader does not find is its default.
 * @{
 */
[[nodiscard]] QJsonObject     toJson(const BalloonStyle& s);
[[nodiscard]] BalloonStyle    balloonStyleFromJson(const QJsonObject& j);
[[nodiscard]] QJsonObject     toJson(const ShapeProperties& s);
[[nodiscard]] ShapeProperties shapeFromJson(const QJsonObject& j);
[[nodiscard]] QJsonObject     toJson(const TextProperties& t);
[[nodiscard]] TextProperties  textFromJson(const QJsonObject& j);
/** @} */

#endif // COMPOSITION_HPP
