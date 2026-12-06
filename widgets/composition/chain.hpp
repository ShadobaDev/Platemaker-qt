/**
 * \file chain.hpp
 * \brief A balloon of several bodies, joined by bridges: the rules a chain keeps and the edits that keep them.
 *
 * Bodies are a balloon's bubbles and bridges its joints (BalloonTail::to). The bodies of a balloon form **one
 * chain**: every two are joined through bridges, a body has at most two of them, and no ring is closed. Each
 * edit here either keeps that, or refuses with a ChainError and leaves the composition as it was. What breaks
 * the chain in two (a bridge or a middle body removed) does not refuse: it hands back the pieces.
 */

#ifndef CHAIN_HPP
#define CHAIN_HPP

#include <QList>
#include <QPointF>

#include "composition.hpp"

namespace Chain {

//! The most bridges one body has: a chain reads from one end to the other, so nothing branches.
inline constexpr int k_maxBridgesPerBody = 2;

//! Why an edit was refused; `None` when it was made.
enum class ChainError {
    None,
    NoBalloon,     //!< The composition has no balloon.
    NotABody,      //!< An end is not a body of the balloon.
    NotATail,      //!< The id is no tail of the balloon, or it is a bridge already.
    SameBody,      //!< Both ends are one body.
    NotAChainEnd,  //!< A body has its k_maxBridgesPerBody already; or a held tail's body is not the last of its
                   //!< chain and the bubble it is held over not the first of its own (canJoinByTail()).
    ClosesRing,    //!< The two bodies are joined already: a second bridge would close a ring.
};

//! How many bridges @p b has on body @p body.
[[nodiscard]] int bridgesOn(const Balloon& b, ElementId body);

//! Whether @p body is an end of its chain, so a bridge may still be added to it: a lone body is one.
[[nodiscard]] bool chainEnd(const Balloon& b, ElementId body);

//! Whether bodies @p from and @p to are joined, through any number of bridges.
[[nodiscard]] bool joined(const Balloon& b, ElementId from, ElementId to);

/**
 * \brief @p b's bodies in reading order: from the first body that ends its chain along its bridges, then each
 *        other chain the same way (a balloon is one chain; a merge not yet bridged is two).
 */
[[nodiscard]] QList<ElementId> order(const Balloon& b);

/**
 * \brief @p c's words in reading order, by id: a balloon's along its chain (order()), each bubble's words in their
 *        list order; then the words on no bubble (a picture's, a text object's), in theirs.
 */
[[nodiscard]] QList<ElementId> wordsInOrder(const Composition& c);

//! The bridge between bodies @p a and @p c, its id; none for none.
[[nodiscard]] ElementId bridgeBetween(const Balloon& b, ElementId a, ElementId c);

//! Body @p body of @p c moved @p by, with the tails leaving it; its words sit on it, its bridges stretch.
void moveBody(Composition& c, ElementId body, const QPointF& by);

/**
 * \brief Body @p body of @p c given the box @p to: its place and size. The tails leaving it keep their tips and
 *        their base width; its words sit on it.
 */
void resizeBody(Composition& c, ElementId body, const QRectF& to);

//! Whether a bridge from @p from to @p to may be added to @p b, and why not.
[[nodiscard]] ChainError canBridge(const Balloon& b, ElementId from, ElementId to);

//! A new bridge from body @p from to body @p to, in the look the balloon gives a new tail.
ChainError addBridge(Composition& c, ElementId from, ElementId to);

//! Tail @p tail made a bridge from its body to body @p to: what the held tail of a join becomes.
ChainError makeBridge(Composition& c, ElementId tail, ElementId to);

/**
 * \brief A new body after @p from, its shape and size, at @p from's place moved @p by, with a bridge to it and
 *        empty words seated in it, in the lettering of @p from's first words: *Add bubble*.
 *
 * Its id in @p added. Refused as a bridge from @p from would be.
 */
ChainError addBody(Composition& c, ElementId from, const QPointF& by, ElementId* added = nullptr);

/**
 * \brief @p other's balloon and words taken into @p c, moved by @p by (from @p other's frame into @p c's).
 *
 * Their elements keep their ids (ElementId), the words on their bodies; one that @p c holds already, which two
 * objects of one project never do, is given a fresh one (reissueIds()). @p c's style, seed and preset stay. The two
 * balloons are not bridged yet: two pieces until addBridge() or makeBridge() joins them. @p c unchanged unless both
 * have a balloon. The ids of @p other's bodies in @p c, in its order, in @p bodies.
 */
ChainError merge(Composition& c, const Composition& other, const QPointF& by, QList<ElementId>* bodies = nullptr);

/**
 * \brief @p other joined to @p c: merged into it, moved by @p by (merge()), and bridged from the end of @p c's chain to
 *        the end of @p other's that lie nearest each other, by their boxes' middles: the menu's *Join* of two balloons.
 *
 * @p c's chain keeps its reading direction: @p other is read after it when bridged to its last body, before it
 * when bridged to its first. @p c keeps its style, as merge() does. Refused, @p c as it was, unless both have a balloon with a chain end.
 */
ChainError join(Composition& c, const Composition& other, const QPointF& by);

//! Whether tail @p tail of @p own, released over body @p to of @p other, may join them by joinByTail(), and why not.
[[nodiscard]] ChainError canJoinByTail(const Balloon& own, ElementId tail, const Balloon& other, ElementId to);

/**
 * \brief @p other joined to @p c by tail @p tail of @p c held over @p other's body @p to: the tail's body is then read
 *        just before @p to (the hold-to-join gesture).
 *
 * Merged as merge() does, moved by @p by, and drawn as the chain: a lone bubble joined to a chain takes the chain's
 * style, seed and preset; otherwise @p c keeps its own (two chains: the one joined yields to the one joining). The
 * words keep their lettering. The held tail becomes the bridge to @p to. If @p to had a bubble before it,
 * that bridge moves to the first of @p c's chain; if the tail's body had one after it, that bridge moves to the last
 * of @p other's chain; the end a bridge moves to is aimed from its middle. order() reads the result in that order.
 * Refused, @p c as it was, as canJoinByTail() says.
 */
ChainError joinByTail(Composition& c, const Composition& other, const QPointF& by, ElementId tail, ElementId to);

/**
 * \brief @p c cut into its chains: one composition per set of bodies the bridges join, each with its tails and
 *        the words seated on it. The first holds the first body, and the words with no seat.
 *
 * Each keeps the style, the seed and the preset, and every element its id; the balloon's own id and its mask are in
 * every piece, which the project mends where the pieces come in (reissueIds()). One piece, @p c as it is, when it is
 * one chain or has no balloon.
 */
[[nodiscard]] QList<Composition> pieces(const Composition& c);

//! @p c without bridge @p bridge, in its pieces(); @p c alone when it has no such bridge.
[[nodiscard]] QList<Composition> withoutBridge(const Composition& c, ElementId bridge);

/**
 * \brief @p c without body @p body, its tails, its bridges and the words seated on it, in its pieces().
 *
 * @p c alone when it has no such body, or when it is the last one: removing that is deleting the object.
 */
[[nodiscard]] QList<Composition> withoutBody(const Composition& c, ElementId body);

}  // namespace Chain

#endif // CHAIN_HPP
