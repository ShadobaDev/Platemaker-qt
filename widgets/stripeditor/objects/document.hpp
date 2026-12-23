#ifndef STRIPEDIT_DOCUMENT_HPP
#define STRIPEDIT_DOCUMENT_HPP

#include <QColor>
#include <QHash>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

#include "composition.hpp"
#include "geometry.hpp"   // Geometry::Part
#include "objects/striplayout.hpp"   // StripLayout::Anchored

#include <platemaker/models/project_item.hpp>

namespace StripEdit {

/**
 * \brief The strip editor's objects as the project holds them, **the one place each lives**: every overlay's
 *        place, width, order, blend, whether it is shown and the page it is anchored to, and the composition
 *        of each object we draw — and the operations that change them.
 *
 * QtCore and the library's types only, so every operation is tested without a scene. An operation says
 * whether it changed anything: one that did not is not an edit, and not a history step. The scene shows what
 * this holds and changes nothing itself; the controller writes here first, shows the result, and makes each
 * change one step.
 */
class Document
{
public:
    using Overlay = Platemaker::Models::StripOverlay;
    using Group   = Platemaker::Models::OverlayGroup;

    /**
     * \brief Adopts what the project fed: @p overlays in composite order (the last drawn on top), the
     *        compositions of those it has one for — every object we draw; a picture only once it was lettered —
     *        and the project's overlay @p groups.
     */
    void reset(std::vector<Overlay> overlays, Composition::Map compositions, std::vector<Group> groups);

    [[nodiscard]] const std::vector<Overlay>& overlays() const { return m_overlays; }   //!< In composite order.
    [[nodiscard]] const Overlay*              overlay(const QString& uid) const;          //!< None for a uid it does not hold.

    //! The composition of object @p uid; none for a picture never lettered, or a uid it does not hold.
    [[nodiscard]] std::optional<Composition> composition(const QString& uid) const;
    //! Object @p uid is @p c now. True when that changed it; false too for a uid it does not hold.
    bool setComposition(const QString& uid, const Composition& c);
    //! Every composition it holds, keyed by uid: what the project stores beside the overlays.
    [[nodiscard]] const Composition::Map& compositions() const { return m_compositions; }

    //! Overlay @p uid placed at @p at: its fractions and its page.
    bool setPlace(const QString& uid, const StripLayout::Anchored& at);
    //! Overlay @p uid anchored to the page of input uid @p page, at the offset it had. True when that changed it.
    bool setAnchor(const QString& uid, const QString& page);
    //! The blend mode the overlays @p uids share; none when they disagree, or there are none.
    [[nodiscard]] std::optional<Platemaker::Models::BlendMode> blendOf(const QStringList& uids) const;
    //! Gives the overlays @p uids blend mode @p blend. \return The uids it changed.
    QStringList setBlend(const QStringList& uids, Platemaker::Models::BlendMode blend);
    //! Shows or hides overlay @p uid. True when that changed it.
    bool setEnabled(const QString& uid, bool on);
    /**
     * \brief Moves the overlays @p uids one row of the stack towards the front (@p forward) or the back; with @p toEnd,
     *        all the way. A row is one of a group's members among them (it stops at the group's edge), or, at the top
     *        level, an overlay in none or a whole group, which moves as one when all its members are in @p uids. Each
     *        picked row passes the next one not picked; they keep their order. No move splits a group. False when
     *        nothing moved.
     */
    bool move(const QStringList& uids, bool forward, bool toEnd = false);
    //! Whether move() of @p uids one place towards the front (@p forward) or the back would move anything.
    [[nodiscard]] bool canMove(const QStringList& uids, bool forward) const;

    //! What setOrder() did.
    enum class Reorder {
        Refused,     //!< The order lost or gained an overlay: kept as it was.
        Unchanged,   //!< The same order, and the same groups.
        Done,
    };
    /**
     * \brief Adopts @p bottomUp — uids from the back to the front — as the composite order, each overlay in the
     *        group @p groups gives it (none when not there); ids that are not overlays drop out. An overlay naming a
     *        group it does not hold, given none, keeps the uid: it is shown in none, and was not taken out.
     */
    Reorder setOrder(const QStringList& bottomUp, const QHash<QString, QString>& groups);
    //! Removes the overlays @p uids, and their compositions.
    void remove(const QStringList& uids);

    // --- groups ---------------------------------------------------------------------------------------------
    // Every operation here that changes membership keeps each group's members standing together in composite
    // order. A file written elsewhere may have them apart; nothing gathers them unasked.

    [[nodiscard]] const std::vector<Group>& groups() const { return m_groups; }
    //! The group @p o is in; none when it is in none, or names a group not held (then it is in none).
    [[nodiscard]] const Group* groupOf(const Overlay& o) const;
    //! Whether @p o is drawn: shown itself, and its group, if any, not muted.
    [[nodiscard]] bool isShown(const Overlay& o) const;
    //! Whether mask @p mask reaches @p below: a mask in a group cuts only its group, one in none every overlay.
    [[nodiscard]] bool reaches(const Overlay& mask, const Overlay& below) const;

    /**
     * \brief A new group @p groupUid named @p name of the overlays @p uids, gathered next to the topmost of them,
     *        keeping their order among themselves; each leaves the group it was in first (removeFromGroup()). The
     *        caller mints the uid (`makeUniqueId("grp", …)`), as the owner mints an overlay's. False when it holds
     *        none of @p uids, or has a group @p groupUid already.
     */
    bool group(const QStringList& uids, const QString& groupUid, const QString& name);
    /**
     * \brief Puts the overlays @p uids in group @p groupUid, gathered to its topmost member (to the topmost of them
     *        when it has none), all keeping their order among themselves. False when nothing changed, or there is
     *        no such group.
     */
    bool addToGroup(const QStringList& uids, const QString& groupUid);
    /**
     * \brief Takes the overlays @p uids out of their groups. One that stood between members of its group moves to
     *        just above them, so the group stays together. False when none of them was in a group.
     */
    bool removeFromGroup(const QStringList& uids);
    //! Removes group @p groupUid; its members stay where they are, in no group. False when there is no such group.
    bool ungroup(const QString& groupUid);
    //! Group @p groupUid called @p name. True when that changed it.
    bool renameGroup(const QString& groupUid, const QString& name);
    //! Group @p groupUid muted (@p on false) or not. True when that changed it.
    bool setGroupEnabled(const QString& groupUid, bool on);
    //! Group @p groupUid folded (@p on) in the stack. True when that changed it.
    bool setGroupCollapsed(const QString& groupUid, bool on);

    //! @p pattern ("Group %1") with the lowest number from 1 that no group of @p groups is named with.
    [[nodiscard]] static QString freeName(const std::vector<Group>& groups, const QString& pattern);
    /**
     * \brief Adds to @p groups a record for each group @p overlays name that it does not hold, in composite order of
     *        first mention: the uid they name, shown, open, named freeName() of @p pattern. Their members, shown in
     *        no group until then, are in it again. \return How many it added.
     */
    static int restoreMissing(std::vector<Group>& groups, const std::vector<Overlay>& overlays,
                              const QString& pattern);

private:
    //! move()'s work on @p overlays, this document's or a copy.
    bool reorder(std::vector<Overlay>& overlays, const QStringList& uids, bool forward, bool toEnd) const;
    Overlay* find(const QString& uid);
    Group*   findGroup(const QString& uid);
    //! Takes the overlays @p block out and puts them back together, bottom up in the order @p block gives, where
    //! overlay @p at (one of them) stood among the others; the others keep their order.
    void gather(const QStringList& block, const QString& at);

    std::vector<Overlay> m_overlays;
    Composition::Map     m_compositions;   //!< Only of overlays it holds.
    std::vector<Group>   m_groups;
};

/**
 * \brief The operations on one object's composition: a value in, the value changed. Each returns whether it changed
 *        anything — one that did not is not an edit — and the controller makes a selection's one history step.
 */
namespace Edits {

//! A new style seed, never the one it had nor 0, drawn from @p random. False when @p c draws nothing from a seed.
bool reroll(Composition& c, const std::function<quint32()>& random);
/**
 * \brief Gives @p part of @p c @p colour: the fill of its words @p words (their id; none, or none such: the first),
 *        the balloon's line, or its fill. False when @p c has no such part.
 */
bool paint(Composition& c, Geometry::Part part, const QColor& colour, ElementId words = {});
/**
 * \brief @p c made a balloon of @p look (@p toBalloon) or text — the balloon goes with its tails — and sized to its
 *        lettering in its new kind, both ways. False when it is that kind already.
 */
bool convert(Composition& c, bool toBalloon, const BalloonLook& look);
//! The body fitted to every words' text where it lies (Geometry::fitToBlocks()), or only body @p body when it is one
//! (a bubble picked), with no padding then; @p padding as fitToBlocks()'. False for a picture, whose box is its own
//! pixels.
bool fitToText(Composition& c, ElementId body = {}, qreal padding = 0.0);
//! Removes tails @p indexes of @p c's balloon, whichever order they come in. False when none of them is there.
bool removeTails(Composition& c, QList<int> indexes);
/**
 * \brief Adds words to @p c on the seat of its words @p from (its first when there are none such): their lettering,
 *        no text, last; on body @p seat instead when it is one (a bubble picked on its own). The seat's words then
 *        share its text area in equal bands, top to bottom, each frame set anew; a body too small for each band to
 *        hold its text grows down and right first, its top left corner kept. Returns their id; none when those
 *        words have no seat (a text object is its one words).
 */
ElementId addWords(Composition& c, ElementId from, ElementId seat = {});
/**
 * \brief @p text said on bubble @p seat of @p c: in its first words with no text, or else in words added on it
 *        (addWords()). Returns their id; none when @p seat is nothing of @p c's to sit on.
 */
ElementId sayOn(Composition& c, ElementId seat, const QString& text);
//! The words of @p c on @p seat put in @p order (those it does not name after, as they were), then sharing the seat's
//! text area in equal bands as addWords() leaves them.
void orderSeat(Composition& c, ElementId seat, const QList<ElementId>& order);
//! Removes @p c's words @p id. False when there are no such words, or they are the last: a balloon keeps somewhere to type.
bool removeWords(Composition& c, ElementId id);
/**
 * \brief Gives @p c a mask of its own: a plain rectangle over the right third of its frame (frameOf()), reaching past
 *        the frame's top, bottom and right so its Edge fade, a soft edge following its outline, shows nothing back
 *        there. Returns the mask's id; none when @p c has a mask already, or no frame.
 */
ElementId addMask(Composition& c);
//! Removes @p c's mask. False when it has none.
bool removeMask(Composition& c);
/**
 * \brief One more tail on balloon @p c, leaving body @p body (the first for none), where addedTail() puts it.
 *        Returns its index in the balloon's tails; -1 when @p c is no balloon.
 */
int addTail(Composition& c, ElementId body = {});
/**
 * \brief A stroke of the mask brush: @p area (in @p c's frame) hidden (@p hide) or shown — with Keep inside, taken
 *        from the regions or added to them. The regions it meets, with their holes and the islands in those, and the
 *        area become regions and holes, as few as lie apart (a contour inside an odd number of others a hole,
 *        Mask::holes), each a Curve fitted within @p tolerance (Bezier::fitted()); what it does not meet keeps its
 *        nodes. The fade stays where it was on the object. An object with no mask gets one
 *        from its first stroke that hides; a mask left with no regions is removed.
 *
 * False when nothing changed: an empty area, or one that adds nothing to the regions or takes nothing from them.
 */
bool paintMask(Composition& c, const QPainterPath& area, bool hide, qreal tolerance);

}  // namespace Edits

}  // namespace StripEdit

#endif // STRIPEDIT_DOCUMENT_HPP
