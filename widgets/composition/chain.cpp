#include "chain.hpp"
#include "lengthof.hpp"

#include <QHash>
#include <QLineF>
#include <QSet>

#include <algorithm>
#include <limits>

namespace Chain {

namespace {

bool hasBody(const Balloon& b, ElementId body)
{
    for (const Body& x : b.bodies)
        if (x.id == body)
            return true;
    return false;
}

//! The bodies joined to @p from through bridges, @p from among them.
QSet<ElementId> reach(const Balloon& b, ElementId from)
{
    QSet<ElementId>  seen{from};
    QList<ElementId> todo{from};
    while (!todo.isEmpty()) {
        const ElementId at = todo.takeLast();
        for (const BalloonTail& t : b.tails) {
            if (!t.isBridge() || (t.root != at && t.to != at))
                continue;
            const ElementId next = t.root == at ? t.to : t.root;
            if (!seen.contains(next)) {
                seen.insert(next);
                todo.append(next);
            }
        }
    }
    return seen;
}

//! @p c with only the bodies in @p keep, what hangs on them, and the words with no seat when @p captions.
Composition piece(const Composition& c, const QSet<ElementId>& keep, bool captions)
{
    Composition p = c;
    Balloon&    b = *p.balloon;
    b.bodies.removeIf([&](const Body& x) { return !keep.contains(x.id); });
    b.tails.removeIf([&](const BalloonTail& t) {
        return !keep.contains(t.root) || (t.isBridge() && !keep.contains(t.to));
    });
    p.words.removeIf([&](const Words& w) { return w.seat.isNull() ? !captions : !keep.contains(w.seat); });
    return p;
}

}  // namespace

int bridgesOn(const Balloon& b, ElementId body)
{
    int n = 0;
    for (const BalloonTail& t : b.tails)
        if (t.isBridge() && (t.root == body || t.to == body))
            ++n;
    return n;
}

bool chainEnd(const Balloon& b, ElementId body)
{
    return bridgesOn(b, body) < k_maxBridgesPerBody;
}

bool joined(const Balloon& b, ElementId from, ElementId to)
{
    return reach(b, from).contains(to);
}

QList<ElementId> order(const Balloon& b)
{
    QList<ElementId> out;
    // Ends first, so a chain is read from one of them; a lone body is an end too.
    QList<ElementId> starts;
    for (const Body& x : b.bodies)
        if (bridgesOn(b, x.id) < k_maxBridgesPerBody)
            starts.append(x.id);
    for (const Body& x : b.bodies)
        starts.append(x.id);   // a ring has no end: whatever is left is read from where it is listed
    for (const ElementId start : std::as_const(starts)) {
        ElementId at = start;
        while (!at.isNull() && !out.contains(at)) {
            out.append(at);
            ElementId next;
            for (const BalloonTail& t : b.tails)
                if (t.isBridge() && (t.root == at || t.to == at)) {
                    const ElementId other = t.root == at ? t.to : t.root;
                    if (!out.contains(other) && next.isNull())
                        next = other;
                }
            at = next;
        }
    }
    return out;
}

void moveBody(Composition& c, ElementId body, const QPointF& by)
{
    if (!c.balloon)
        return;
    for (Body& b : c.balloon->bodies)
        if (b.id == body)
            b.place.pos += by;
    for (BalloonTail& t : c.balloon->tails)
        if (t.root == body && !t.isBridge())
            t.tail.tip += by;
}

void resizeBody(Composition& c, ElementId body, const QRectF& to)
{
    Body* own = bodyOf(c, body);
    if (!own || body.isNull())
        return;
    own->place.pos = to.topLeft();
    own->size      = to.size().toSize();
}

QList<ElementId> wordsInOrder(const Composition& c)
{
    QList<ElementId> out;
    if (c.balloon)
        for (const ElementId body : order(*c.balloon))
            for (const Words& w : c.words)
                if (w.seat == body)
                    out.append(w.id);
    for (const Words& w : c.words)
        if (!out.contains(w.id))
            out.append(w.id);
    return out;
}

ElementId bridgeBetween(const Balloon& b, ElementId a, ElementId c)
{
    for (const BalloonTail& t : b.tails)
        if (t.isBridge() && ((t.root == a && t.to == c) || (t.root == c && t.to == a)))
            return t.id;
    return {};
}

ChainError canBridge(const Balloon& b, ElementId from, ElementId to)
{
    if (!hasBody(b, from) || !hasBody(b, to))
        return ChainError::NotABody;
    if (from == to)
        return ChainError::SameBody;
    if (!chainEnd(b, from) || !chainEnd(b, to))
        return ChainError::NotAChainEnd;
    if (joined(b, from, to))
        return ChainError::ClosesRing;
    return ChainError::None;
}

ChainError addBridge(Composition& c, ElementId from, ElementId to)
{
    if (!c.balloon)
        return ChainError::NoBalloon;
    if (const ChainError e = canBridge(*c.balloon, from, to); e != ChainError::None)
        return e;
    BalloonTail bridge = newTail(from, Tail{});
    bridge.to          = to;
    bridge.tail.look = c.balloon->style.nextLook;
    c.balloon->tails.append(bridge);
    return ChainError::None;
}

ChainError makeBridge(Composition& c, ElementId tail, ElementId to)
{
    if (!c.balloon)
        return ChainError::NoBalloon;
    for (BalloonTail& t : c.balloon->tails) {
        if (t.id != tail || t.isBridge())
            continue;
        if (const ChainError e = canBridge(*c.balloon, t.root, to); e != ChainError::None)
            return e;
        t.to = to;
        return ChainError::None;
    }
    return ChainError::NotATail;
}

ChainError addBody(Composition& c, ElementId from, const QPointF& by, ElementId* added)
{
    if (!c.balloon)
        return ChainError::NoBalloon;
    const Body* source = nullptr;
    for (const Body& x : c.balloon->bodies)
        if (x.id == from)
            source = &x;
    if (!source)
        return ChainError::NotABody;
    if (!chainEnd(*c.balloon, from))
        return ChainError::NotAChainEnd;

    Body body = *source;
    body.id   = ElementId::mint();
    body.place.pos += by;
    c.balloon->bodies.append(body);

    Words words;
    words.id   = ElementId::mint();
    words.seat = body.id;
    for (const Words& w : c.words)
        if (w.seat == from) {
            words.text = w.text;
            break;
        }
    words.text.body.clear();
    words.text.runs.clear();
    c.words.append(words);

    const ChainError e = addBridge(c, from, body.id);
    Q_ASSERT(e == ChainError::None);   // a new body is a lone chain end
    if (added)
        *added = body.id;
    return e;
}

ChainError merge(Composition& c, const Composition& other, const QPointF& by, QList<ElementId>* bodies)
{
    if (!c.balloon || !other.balloon)
        return ChainError::NoBalloon;
    // Its elements keep their ids; only one @p c holds already is given another, what refers to it following.
    Composition     incoming = other;
    QSet<ElementId> taken    = idsOf(c);
    reissueIds(incoming, taken);

    for (Body body : std::as_const(incoming.balloon->bodies)) {
        body.place.pos += by;
        c.balloon->bodies.append(body);
        if (bodies)
            bodies->append(body.id);
    }
    for (BalloonTail t : std::as_const(incoming.balloon->tails)) {
        t.tail.tip += by;
        c.balloon->tails.append(t);
    }
    for (Words w : std::as_const(incoming.words)) {
        if (w.seat.isNull())
            w.place.pos += by;
        c.words.append(w);
    }
    return ChainError::None;
}

ChainError join(Composition& c, const Composition& other, const QPointF& by)
{
    if (!c.balloon || !other.balloon)
        return ChainError::NoBalloon;
    Composition      next = c;
    QList<ElementId> merged;
    if (const ChainError e = merge(next, other, by, &merged); e != ChainError::None)
        return e;

    const auto middle = [&next](ElementId id) {
        const Body* b = bodyOf(next, id);
        return QRectF(b->place.pos, QSizeF(b->size)).center();
    };
    ElementId from, to;
    qreal     best = std::numeric_limits<qreal>::max();
    for (const Body& own : c.balloon->bodies) {
        if (!chainEnd(*next.balloon, own.id))
            continue;
        for (const ElementId theirs : std::as_const(merged)) {
            if (!chainEnd(*next.balloon, theirs))
                continue;
            const qreal apart = Geometry::lengthOf(middle(theirs) - middle(own.id));
            if (apart < best) {
                best = apart;
                from = own.id;
                to   = theirs;
            }
        }
    }
    if (from.isNull())
        return ChainError::NotAChainEnd;
    const QList<ElementId> mine   = order(*c.balloon);
    const QList<ElementId> theirs = order(*next.balloon).mid(mine.size());   // merge() lists other's after c's
    if (const ChainError e = addBridge(next, from, to); e != ChainError::None)
        return e;
    // c's chain keeps its way: after its last, other follows it; before its first, other ends at it. order() reads
    // from the first end listed, so that start goes first.
    const ElementId start = from == mine.constLast() ? mine.constFirst()
                    : to == theirs.constFirst() ? theirs.constLast()
                                                : theirs.constFirst();
    QList<Body>& bodies = next.balloon->bodies;
    for (qsizetype i = 0; i < bodies.size(); ++i)
        if (bodies.at(i).id == start)
            bodies.move(i, 0);
    c = next;
    return ChainError::None;
}

ChainError canJoinByTail(const Balloon& own, ElementId tail, const Balloon& other, ElementId to)
{
    const auto held = std::find_if(own.tails.cbegin(), own.tails.cend(),
                                   [tail](const BalloonTail& t) { return t.id == tail && !t.isBridge(); });
    if (held == own.tails.cend())
        return ChainError::NotATail;
    if (!hasBody(other, to))
        return ChainError::NotABody;
    // One of the two goes in whole: the held tail's chain before the target, or the target's after the tail's body.
    if (order(own).constLast() != held->root && order(other).constFirst() != to)
        return ChainError::NotAChainEnd;
    return ChainError::None;
}

ChainError joinByTail(Composition& c, const Composition& other, const QPointF& by, ElementId tail, ElementId to)
{
    if (!c.balloon || !other.balloon)
        return ChainError::NoBalloon;
    if (const ChainError e = canJoinByTail(*c.balloon, tail, *other.balloon, to); e != ChainError::None)
        return e;
    Composition      next = c;
    QList<ElementId> merged;
    merge(next, other, by, &merged);
    // Other's ids as merge() kept them, or gave them anew where @p c held one: merged lists them in other's body order.
    const auto inNext = [&](ElementId id) {
        for (qsizetype i = 0; i < other.balloon->bodies.size(); ++i)
            if (other.balloon->bodies.at(i).id == id)
                return merged.at(i);
        return ElementId();
    };
    const QList<ElementId> mine = order(*c.balloon);
    QList<ElementId>       theirs;
    for (const ElementId id : order(*other.balloon))
        theirs.append(inNext(id));

    if (mine.size() == 1 && theirs.size() > 1) {   // a lone bubble wears the chain it joins
        next.balloon->style = other.balloon->style;
        next.seed           = other.seed;
        next.preset         = other.preset;
    }

    Balloon&        b      = *next.balloon;
    const ElementId target = inNext(to);
    const qsizetype at     = theirs.indexOf(target);
    ElementId       root;
    for (const BalloonTail& t : b.tails)
        if (t.id == tail)
            root = t.root;

    // A bridge that had @p from at one end gets @p onto there instead, aimed from its middle.
    const auto move = [&b](ElementId bridge, ElementId from, ElementId onto) {
        for (BalloonTail& t : b.tails)
            if (t.id == bridge) {
                if (t.root == from) {
                    t.root        = onto;
                    t.tail.anchor = Tail::k_centre;
                } else {
                    t.to       = onto;
                    t.toAnchor = Tail::k_centre;
                }
            }
    };
    if (mine.constLast() == root) {   // the whole chain before the target
        if (at > 0)
            move(bridgeBetween(b, theirs.at(at - 1), target), target, mine.constFirst());
    } else {                           // the whole other chain after the tail's body (the target is its first)
        const qsizetype own = mine.indexOf(root);
        move(bridgeBetween(b, root, mine.at(own + 1)), root, theirs.constLast());
    }
    for (BalloonTail& t : b.tails)
        if (t.id == tail) {
            t.to       = target;
            t.toAnchor = Tail::k_centre;
        }
    // No body is relisted: the new first is the first end listed (c's first, or other's, ahead of its last), and
    // order() reads from there.
    c = next;
    return ChainError::None;
}

QList<Composition> pieces(const Composition& c)
{
    if (!c.balloon)
        return {c};
    QList<Composition> out;
    QSet<ElementId>    placed;
    for (const Body& x : c.balloon->bodies) {
        if (placed.contains(x.id))
            continue;
        const QSet<ElementId> chain = reach(*c.balloon, x.id);
        placed.unite(chain);
        out.append(piece(c, chain, out.isEmpty()));
    }
    return out.size() > 1 ? out : QList<Composition>{c};
}

QList<Composition> withoutBridge(const Composition& c, ElementId bridge)
{
    if (!c.balloon)
        return {c};
    Composition cut = c;
    if (!cut.balloon->tails.removeIf([&](const BalloonTail& t) { return t.id == bridge && t.isBridge(); }))
        return {c};
    return pieces(cut);
}

QList<Composition> withoutBody(const Composition& c, ElementId body)
{
    if (!c.balloon || c.balloon->bodies.size() < 2 || !hasBody(*c.balloon, body))
        return {c};
    QSet<ElementId> keep;
    for (const Body& x : c.balloon->bodies)
        if (x.id != body)
            keep.insert(x.id);
    return pieces(piece(c, keep, true));
}

}  // namespace Chain
