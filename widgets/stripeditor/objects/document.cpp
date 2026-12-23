#include "objects/document.hpp"

#include <QPainterPath>
#include <QPolygonF>
#include <QtGlobal>
#include <QtMath>

#include <algorithm>
#include <functional>
#include <iterator>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace StripEdit {

void Document::reset(std::vector<Overlay> overlays, Composition::Map compositions, std::vector<Group> groups)
{
    m_overlays     = std::move(overlays);
    m_compositions = std::move(compositions);
    m_groups       = std::move(groups);
    // A composition with no overlay is no object.
    for (auto it = m_compositions.begin(); it != m_compositions.end();)
        it = overlay(it.key()) ? std::next(it) : m_compositions.erase(it);
}

std::optional<Composition> Document::composition(const QString& uid) const
{
    const auto it = m_compositions.constFind(uid);
    return it == m_compositions.constEnd() ? std::nullopt : std::optional<Composition>(*it);
}

bool Document::setComposition(const QString& uid, const Composition& c)
{
    if (!overlay(uid))
        return false;
    const auto it = m_compositions.find(uid);
    if (it != m_compositions.end() && *it == c)
        return false;
    m_compositions.insert(uid, c);
    return true;
}

const Document::Overlay* Document::overlay(const QString& uid) const
{
    const std::string id = uid.toStdString();
    const auto        it = std::find_if(m_overlays.cbegin(), m_overlays.cend(), [&](const Overlay& o) { return o.uid == id; });
    return it == m_overlays.cend() ? nullptr : &*it;
}

Document::Overlay* Document::find(const QString& uid)
{
    return const_cast<Overlay*>(std::as_const(*this).overlay(uid));
}

bool Document::setPlace(const QString& uid, const StripLayout::Anchored& at)
{
    Overlay* o = find(uid);
    if (!o)
        return false;
    o->xFrac          = at.xFrac;
    o->yFrac          = at.yFrac;
    o->wFrac          = at.wFrac;
    o->anchorInputUid = at.anchor.toStdString();
    return true;
}

bool Document::setAnchor(const QString& uid, const QString& page)
{
    Overlay* o = find(uid);
    if (!o || QString::fromStdString(o->anchorInputUid) == page)
        return false;
    // Only the anchor changes. Placement is measured from the anchor page's top, so the object lands at the
    // offset it had on its old page — for an unanchored one, where it sat on the page it lost, which is the best
    // starting point there is and one drag from wherever it should be.
    o->anchorInputUid = page.toStdString();
    return true;
}

std::optional<Platemaker::Models::BlendMode> Document::blendOf(const QStringList& uids) const
{
    std::optional<Platemaker::Models::BlendMode> shared;
    for (const Overlay& o : m_overlays) {
        if (!uids.contains(QString::fromStdString(o.uid)))
            continue;
        if (!shared)
            shared = o.blend;
        else if (*shared != o.blend)
            return std::nullopt;   // no one answer — which is an answer, and it is *Mixed*
    }
    return shared;
}

QStringList Document::setBlend(const QStringList& uids, Platemaker::Models::BlendMode blend)
{
    QStringList changed;
    for (Overlay& o : m_overlays) {
        const QString uid = QString::fromStdString(o.uid);
        if (!uids.contains(uid) || o.blend == blend)
            continue;
        o.blend = blend;
        changed << uid;
    }
    return changed;
}

bool Document::setEnabled(const QString& uid, bool on)
{
    Overlay* o = find(uid);
    if (!o || o->enabled == on)
        return false;
    o->enabled = on;
    return true;
}

namespace {

/**
 * \brief The rows @p picked of @p rows (bottom up) moved one place towards the end (@p forward) or the start, each past
 *        the next row not picked; with @p toEnd, all the way. Picked rows keep their order, and a picked block at
 *        the end stays. \return Whether a row moved.
 */
template <typename Row>
bool shift(std::vector<Row>& rows, std::vector<bool> picked, bool forward, bool toEnd)
{
    if (!forward) {   // the same walk, the other way round
        std::reverse(rows.begin(), rows.end());
        std::reverse(picked.begin(), picked.end());
    }
    bool moved = false;
    if (toEnd) {
        std::vector<std::pair<bool, Row>> tagged;
        for (std::size_t i = 0; i < rows.size(); ++i)
            tagged.emplace_back(picked[i], std::move(rows[i]));
        moved = !std::is_partitioned(tagged.cbegin(), tagged.cend(), [](const auto& t) { return !t.first; });
        std::stable_partition(tagged.begin(), tagged.end(), [](const auto& t) { return !t.first; });
        for (std::size_t i = 0; i < rows.size(); ++i)
            rows[i] = std::move(tagged[i].second);
    } else {
        // From the end down, so a block moves as one and one at the end holds those behind it.
        for (std::size_t i = rows.size(); i-- > 1;)
            if (picked[i - 1] && !picked[i]) {
                std::swap(rows[i - 1], rows[i]);
                picked[i - 1] = false;   // the two flags trade places
                picked[i]     = true;
                moved = true;
            }
    }
    if (!forward)
        std::reverse(rows.begin(), rows.end());
    return moved;
}

} // namespace

bool Document::reorder(std::vector<Overlay>& overlays, const QStringList& uids, bool forward, bool toEnd) const
{
    // The library draws the vector in order, so the **last** element is the front-most: forward is later in it.
    // A row of the stack's top level: a run of one group's members, or an object in none.
    struct Row {
        const Group*         group = nullptr;
        std::vector<Overlay> overlays;
    };
    const auto picked = [&](const Overlay& o) { return uids.contains(QString::fromStdString(o.uid)); };
    const auto whole  = [&](const Group* g) {
        return std::all_of(overlays.cbegin(), overlays.cend(), [&](const Overlay& o) { return groupOf(o) != g || picked(o); });
    };

    std::vector<Row> rows;
    for (const Overlay& o : overlays) {
        const Group* g = groupOf(o);
        if (!g || rows.empty() || rows.back().group != g)
            rows.push_back({g, {}});
        rows.back().overlays.push_back(o);
    }
    bool              moved = false;
    std::vector<bool> top;
    for (Row& row : rows) {
        if (!row.group) {
            top.push_back(picked(row.overlays.front()));
        } else if (whole(row.group)) {
            top.push_back(true);   // the group moves as one row
        } else {
            top.push_back(false);  // its members move among themselves, and stop at its edge
            std::vector<bool> inner;
            for (const Overlay& o : row.overlays)
                inner.push_back(picked(o));
            moved = shift(row.overlays, inner, forward, toEnd) || moved;
        }
    }
    moved = shift(rows, top, forward, toEnd) || moved;
    if (!moved)
        return false;
    overlays.clear();
    for (Row& row : rows)
        std::move(row.overlays.begin(), row.overlays.end(), std::back_inserter(overlays));
    return true;
}

bool Document::move(const QStringList& uids, bool forward, bool toEnd)
{
    return reorder(m_overlays, uids, forward, toEnd);
}

bool Document::canMove(const QStringList& uids, bool forward) const
{
    // A copy of the overlays, not the document: what the menu asks on every change of the selection.
    std::vector<Overlay> overlays = m_overlays;
    return reorder(overlays, uids, forward, /*toEnd=*/false);
}

Document::Reorder Document::setOrder(const QStringList& bottomUp, const QHash<QString, QString>& groups)
{
    std::unordered_map<std::string, Overlay> byUid;
    for (const Overlay& o : m_overlays)
        byUid.emplace(o.uid, o);

    std::vector<Overlay> reordered;
    reordered.reserve(m_overlays.size());
    for (const QString& uid : bottomUp) {
        const auto it = byUid.find(uid.toStdString());
        if (it == byUid.end())
            continue;
        Overlay o = it->second;
        if (const QString g = groups.value(uid); !g.isEmpty() || groupOf(o))
            o.groupUid = g.toStdString();
        reordered.push_back(o);
    }
    // A row landed where no overlay row belongs — among the strip's pages, say: an order that has lost
    // someone's bubble is not taken.
    if (reordered.size() != m_overlays.size())
        return Reorder::Refused;
    const bool same = std::equal(reordered.cbegin(), reordered.cend(), m_overlays.cbegin(),
                                 [](const Overlay& a, const Overlay& b) {
                                     return a.uid == b.uid && a.groupUid == b.groupUid;
                                 });
    if (same)
        return Reorder::Unchanged;
    m_overlays = std::move(reordered);
    return Reorder::Done;
}

void Document::remove(const QStringList& uids)
{
    m_overlays.erase(std::remove_if(m_overlays.begin(), m_overlays.end(),
                                    [&](const Overlay& o) { return uids.contains(QString::fromStdString(o.uid)); }),
                     m_overlays.end());
    for (const QString& uid : uids)
        m_compositions.remove(uid);
}

// --- groups -----------------------------------------------------------------------------------------------

namespace {

[[nodiscard]] QString uidOf(const Document::Overlay& o)
{
    return QString::fromStdString(o.uid);
}

} // namespace

const Document::Group* Document::groupOf(const Overlay& o) const
{
    return Platemaker::Models::groupOf(o, m_groups);   // the library's one reading, so the two cannot disagree
}

bool Document::isShown(const Overlay& o) const
{
    const Group* g = groupOf(o);
    return o.enabled && (!g || g->enabled);
}

bool Document::reaches(const Overlay& mask, const Overlay& below) const
{
    const Group* g = groupOf(mask);
    return !g || groupOf(below) == g;
}

Document::Group* Document::findGroup(const QString& uid)
{
    const auto it = std::find_if(m_groups.begin(), m_groups.end(),
                                 [&](const Group& g) { return QString::fromStdString(g.uid) == uid; });
    return it == m_groups.end() ? nullptr : &*it;
}

void Document::gather(const QStringList& block, const QString& at)
{
    std::vector<Overlay> others;
    std::vector<Overlay> moved(static_cast<std::size_t>(block.size()));
    std::size_t          place = 0;
    for (const Overlay& o : m_overlays) {
        if (uidOf(o) == at)
            place = others.size();
        const qsizetype i = block.indexOf(uidOf(o));
        if (i < 0)
            others.push_back(o);
        else
            moved[static_cast<std::size_t>(i)] = o;
    }
    others.insert(others.begin() + static_cast<std::ptrdiff_t>(place), moved.begin(), moved.end());
    m_overlays = std::move(others);
}

bool Document::group(const QStringList& uids, const QString& groupUid, const QString& name)
{
    if (findGroup(groupUid)
        || std::none_of(m_overlays.cbegin(), m_overlays.cend(), [&](const Overlay& o) { return uids.contains(uidOf(o)); }))
        return false;
    Group g;
    g.uid  = groupUid.toStdString();
    g.name = name.toStdString();
    m_groups.push_back(g);
    addToGroup(uids, groupUid);
    return true;
}

bool Document::addToGroup(const QStringList& uids, const QString& groupUid)
{
    if (!findGroup(groupUid))
        return false;
    const std::string gid = groupUid.toStdString();
    QStringList       joining;
    for (const Overlay& o : m_overlays)
        if (uids.contains(uidOf(o)) && o.groupUid != gid)
            joining << uidOf(o);
    if (joining.isEmpty())
        return false;
    removeFromGroup(joining);   // out of the groups they were in, which stay together

    // The group's members and the newcomers, bottom up, gathered where the group's topmost member stands — or,
    // for a group with none, the newcomers' topmost.
    QStringList members;
    QString     top;
    for (const Overlay& o : m_overlays) {
        const bool member = o.groupUid == gid;
        if (member || joining.contains(uidOf(o)))
            members << uidOf(o);
        if (member)
            top = uidOf(o);
    }
    gather(members, top.isEmpty() ? members.last() : top);
    for (Overlay& o : m_overlays)
        if (joining.contains(uidOf(o)))
            o.groupUid = gid;
    return true;
}

bool Document::removeFromGroup(const QStringList& uids)
{
    bool changed = false;
    for (const Group& g : m_groups) {
        // How far the members that stay reach; one leaving from between them moves over the top one.
        QString     top;
        QStringList leaving;
        QStringList between;
        QStringList pending;   // leaving since the last member that stays, above one already
        for (const Overlay& o : m_overlays) {
            if (o.groupUid != g.uid)
                continue;
            if (uids.contains(uidOf(o))) {
                leaving << uidOf(o);
                if (!top.isEmpty())
                    pending << uidOf(o);
            } else {
                between << pending;   // a member that stays is above them: they stood between
                pending.clear();
                top = uidOf(o);
            }
        }
        if (leaving.isEmpty())
            continue;
        changed = true;
        for (Overlay& o : m_overlays)
            if (leaving.contains(uidOf(o)))
                o.groupUid.clear();
        if (!between.isEmpty())
            gather(QStringList{top} << between, top);
    }
    return changed;
}

bool Document::ungroup(const QString& groupUid)
{
    const Group* g = findGroup(groupUid);
    if (!g)
        return false;
    const std::string gid = g->uid;
    for (Overlay& o : m_overlays)
        if (o.groupUid == gid)
            o.groupUid.clear();
    m_groups.erase(m_groups.begin() + (g - m_groups.data()));
    return true;
}

bool Document::renameGroup(const QString& groupUid, const QString& name)
{
    Group* g = findGroup(groupUid);
    if (!g || g->name == name.toStdString())
        return false;
    g->name = name.toStdString();
    return true;
}

bool Document::setGroupEnabled(const QString& groupUid, bool on)
{
    Group* g = findGroup(groupUid);
    if (!g || g->enabled == on)
        return false;
    g->enabled = on;
    return true;
}

bool Document::setGroupCollapsed(const QString& groupUid, bool on)
{
    Group* g = findGroup(groupUid);
    if (!g || g->collapsed == on)
        return false;
    g->collapsed = on;
    return true;
}

QString Document::freeName(const std::vector<Group>& groups, const QString& pattern)
{
    const auto taken = [&](const QString& name) {
        return std::any_of(groups.cbegin(), groups.cend(),
                           [&](const Group& g) { return QString::fromStdString(g.name) == name; });
    };
    int n = 1;
    while (taken(pattern.arg(n)))
        ++n;
    return pattern.arg(n);
}

int Document::restoreMissing(std::vector<Group>& groups, const std::vector<Overlay>& overlays, const QString& pattern)
{
    int added = 0;
    for (const Overlay& o : overlays) {
        if (o.groupUid.empty() || Platemaker::Models::groupOf(o, groups))
            continue;   // in none, or in one held (perhaps restored a moment ago, for an earlier member)
        Group g;
        g.uid  = o.groupUid;
        g.name = freeName(groups, pattern).toStdString();
        groups.push_back(std::move(g));
        ++added;
    }
    return added;
}

namespace Edits {

bool reroll(Composition& c, const std::function<quint32()>& random)
{
    if (!usesSeed(c))
        return false;
    // Never the seed it had: a re-roll that changed nothing would look like a broken button.
    const quint32 was = c.seed;
    while (c.seed == was || c.seed == 0)
        c.seed = random();
    return true;
}

bool paint(Composition& c, Geometry::Part part, const QColor& colour, ElementId words)
{
    switch (part) {
    case Geometry::Part::Text: {
        const auto w = std::find_if(c.words.begin(), c.words.end(), [words](const Words& x) { return x.id == words; });
        Words*     target = w != c.words.end() ? &*w : wordsOf(c);
        if (!target)
            return false;
        target->text.fill.colour = colour;
        return true;
    }
    case Geometry::Part::Outline:
        if (c.balloon)
            c.balloon->style.line.stroke.colour = colour;
        return c.balloon.has_value();
    case Geometry::Part::Fill:
        if (c.balloon)
            c.balloon->style.fill.fill.colour = colour;
        return c.balloon.has_value();
    case Geometry::Part::None:
        break;
    }
    return false;
}

bool convert(Composition& c, bool toBalloon, const BalloonLook& look)
{
    if (c.picture || c.balloon.has_value() == toBalloon)
        return false;
    c = toBalloon ? withBalloon(c, look) : withoutBalloon(c);
    // ...and a size that fits the lettering in its new kind. A text object's box is its words' own size,
    // which a balloon's smaller text area could not hold. Fitted rather than only grown, both ways:
    // converting back gives the words' own box again.
    resize(c, Geometry::fittedBox(c));
    return true;
}

bool fitToText(Composition& c, ElementId body, qreal padding)
{
    if (c.picture)
        return false;
    const Composition was = c;
    c = !body.isNull() ? Geometry::fitBodyToBlocks(c, body, Geometry::textBlocks(c))
                  : Geometry::fitToBlocks(c, Geometry::textBlocks(c), padding);
    return c != was;
}

bool removeTails(Composition& c, QList<int> indexes)
{
    if (!c.balloon)
        return false;
    // Highest first, or removing tail 1 would renumber tail 2 under our feet.
    std::sort(indexes.begin(), indexes.end(), std::greater<int>());
    bool removed = false;
    for (int i : std::as_const(indexes))
        if (i >= 0 && i < c.balloon->tails.size()) {
            c.balloon->tails.removeAt(i);
            removed = true;
        }
    return removed;
}

namespace {

constexpr int   k_maxGrownSide = 1 << 16;   //!< The largest side a body grows to for its words.
constexpr int   k_growPasses   = 3;         //!< A thought balloon's lobes follow its shorter side: one side settled
                                            //!< can take room from the other.
constexpr qreal k_bandRounding = 1.0;       //!< What a band may lose to its edges rounded to a pixel.

//! Body @p seat of @p c given the smallest side across (@p horizontal) or up and down, no smaller than it has, whose
//! text area for @p whole spans @p need; its top left corner kept. As it was when no side up to k_maxGrownSide does.
void growSide(Composition& c, ElementId seat, const Words& whole, qreal need, bool horizontal)
{
    Body* const body = bodyOf(c, seat);
    const QSize was  = body->size;
    const auto  room = [&](int side) {
        (horizontal ? body->size.rwidth() : body->size.rheight()) = side;
        const QRectF area = Geometry::textArea(c, whole);
        return (horizontal ? area.width() : area.height()) >= need;
    };
    int lo = horizontal ? was.width() : was.height();
    if (room(lo))
        return;
    int hi = qMax(lo, 1) * 2;
    while (!room(hi) && hi < k_maxGrownSide)
        hi *= 2;
    if (!room(hi)) {
        body->size = was;
        return;
    }
    while (hi - lo > 1) {
        const int mid = (lo + hi) / 2;
        (room(mid) ? hi : lo) = mid;
    }
    room(hi);
}

/**
 * \brief The words of @p c on @p seat share its text area in equal bands, top to bottom in their order in
 *        Composition::words; a body too small for a band to hold the tallest text, or for the widest, grows first.
 */
void shareSeat(Composition& c, ElementId seat)
{
    QList<Words*> on;
    for (Words& w : c.words)
        if (w.seat == seat)
            on << &w;
    if (on.isEmpty())
        return;
    Words whole = *on.first();
    whole.frame = {};
    const qsizetype count = on.size();
    QSizeF          most;   // the largest text on each axis
    for (const Words* w : std::as_const(on))
        most = most.expandedTo(Geometry::textBlockSize(*w));
    if (bodyOf(c, seat) && !most.isEmpty())
        for (int pass = 0; pass < k_growPasses; ++pass) {
            growSide(c, seat, whole, most.width(), true);
            growSide(c, seat, whole, qreal(count) * (most.height() + k_bandRounding), false);
        }
    const qreal height = Geometry::textArea(c, whole).height();
    // Each band's edges rounded once, so two bands meet on the same pixel; the outer edges stay the seat's own.
    const auto edge = [&](qsizetype k) { return qreal(qRound(height * qreal(k) / qreal(count))); };
    for (qsizetype k = 0; k < count; ++k) {
        Frame band;
        if (k > 0)
            band.top = edge(k);
        if (k < count - 1)
            band.bottom = height - edge(k + 1);
        on[k]->frame = band;
    }
}

} // namespace

ElementId addWords(Composition& c, ElementId from, ElementId seat)
{
    const auto model = std::find_if(c.words.cbegin(), c.words.cend(), [from](const Words& w) { return w.id == from; });
    if (c.words.isEmpty())
        return {};
    Words added = model != c.words.cend() ? *model : c.words.first();
    if (!seat.isNull())
        added.seat = seat;
    if (!seated(c, added))
        return {};
    added.id = ElementId::mint();
    added.text.body.clear();
    c.words.append(added);
    shareSeat(c, added.seat);
    return added.id;
}

void orderSeat(Composition& c, ElementId seat, const QList<ElementId>& order)
{
    QList<qsizetype> places;
    QList<Words>     on;
    for (qsizetype i = 0; i < c.words.size(); ++i)
        if (c.words[i].seat == seat) {
            places << i;
            on << c.words[i];
        }
    // Those @p order does not name after those it does, each kind in the order it had.
    const auto rank = [&](const Words& w) {
        const qsizetype at = order.indexOf(w.id);
        return at < 0 ? order.size() : at;
    };
    std::stable_sort(on.begin(), on.end(), [&](const Words& a, const Words& b) { return rank(a) < rank(b); });
    for (qsizetype k = 0; k < places.size(); ++k)
        c.words[places[k]] = on[k];
    shareSeat(c, seat);
}

ElementId sayOn(Composition& c, ElementId seat, const QString& text)
{
    const auto on    = [seat](const Words& w) { return w.seat == seat; };
    const auto empty = std::find_if(c.words.begin(), c.words.end(),
                                    [&](const Words& w) { return on(w) && w.text.body.isEmpty(); });
    const auto model = std::find_if(c.words.cbegin(), c.words.cend(), on);
    const ElementId id = empty != c.words.end() ? empty->id
                                                : addWords(c, model != c.words.cend() ? model->id : ElementId(), seat);
    for (Words& w : c.words)
        if (w.id == id)
            w.text.body = text;
    return id;
}

bool removeWords(Composition& c, ElementId id)
{
    if (c.words.size() <= 1)
        return false;
    return c.words.removeIf([id](const Words& w) { return w.id == id; }) > 0;
}

namespace {

//! *Add mask to object*'s region inside the frame, as a fraction of its width.
constexpr qreal k_newMaskWidth = 1.0 / 3.0;
/**
 * How far *Add mask to object*'s region reaches past the frame's top, bottom and right, as a fraction of the frame's
 * shorter side. Its outline shows what it covers if it is later faded by its Edge: on the frame's own edge that would
 * let the object show back there, past it nothing is drawn.
 */
constexpr qreal k_newMaskOverhang = 0.25;

} // namespace

ElementId addMask(Composition& c)
{
    const QRectF frame = frameOf(c);
    if (c.mask || frame.isEmpty())
        return {};
    const qreal  inside = qRound(frame.width() * k_newMaskWidth);
    const qreal  past   = qRound(qMin(frame.width(), frame.height()) * k_newMaskOverhang);
    const QRectF region(frame.right() - inside, frame.top() - past, inside + past, frame.height() + 2 * past);
    Mask m;
    m.id = ElementId::mint();
    m.regions.append(rectRegion(ElementId::mint(), region));
    // A soft edge following the outline, as deep as its default (Mask::edgeWidth): wherever it is painted to.
    m.shape = Mask::Fade::Edge;
    c.mask = m;
    return m.id;
}

int addTail(Composition& c, ElementId body)
{
    if (!c.balloon || c.balloon->bodies.isEmpty())
        return -1;
    TailsProperties tails = TailsProperties::from(c, body);
    const Body*     own   = !body.isNull() ? bodyOf(c, body) : nullptr;
    tails.items.append(addedTail(tails, own ? own->place.pos : QPointF(), own ? own->size : sizeOf(c)));
    tails.applyTo(c, body);
    return int(c.balloon->tails.size()) - 1;   // a new tail goes last (TailsProperties::applyTo())
}

bool removeMask(Composition& c)
{
    const bool had = c.mask.has_value();
    c.mask.reset();
    return had;
}

namespace {

//! How many of @p contours the contour @p i lies inside: even, it outlines a region; odd, a hole.
int depthOf(const QList<QPolygonF>& contours, qsizetype i)
{
    int depth = 0;
    for (qsizetype j = 0; j < contours.size(); ++j)
        if (j != i && !contours[i].isEmpty() && contours[j].containsPoint(contours[i].first(), Qt::OddEvenFill))
            ++depth;
    return depth;
}

//! A region, or a hole, round @p outline: a box of whole pixels round it, its nodes a Curve fitted within @p tolerance.
std::optional<Body> regionRound(const QPolygonF& outline, qreal tolerance, ElementId id)
{
    const QRectF bounds = outline.boundingRect();
    const QPoint corner(qFloor(bounds.left()), qFloor(bounds.top()));
    const QSize  size(qMax(1, qCeil(bounds.right()) - corner.x()), qMax(1, qCeil(bounds.bottom()) - corner.y()));
    Body r;
    r.id                  = id;
    r.place.pos           = corner;
    r.size                = size;
    r.shape.kind          = ShapeProperties::Kind::Curve;
    r.shape.corner.radius = 0.0;
    r.shape.nodes         = Bezier::fitted(outline, QRectF(corner, QSizeF(size)), tolerance);
    if (r.shape.nodes.isEmpty())
        return std::nullopt;   // a sliver with no area to speak of
    return r;
}

//! @p p, a fraction of @p from, as the fraction of @p to at the same place.
QPointF sameFraction(const QPointF& p, const QRectF& from, const QRectF& to)
{
    const QPointF at = from.topLeft() + QPointF(p.x() * from.width(), p.y() * from.height());
    return {(at.x() - to.left()) / to.width(), (at.y() - to.top()) / to.height()};
}

} // namespace

bool paintMask(Composition& c, const QPainterPath& area, bool hide, qreal tolerance)
{
    if (area.isEmpty() || tolerance <= 0.0 || (!c.mask && !hide))
        return false;
    Mask         m    = c.mask.value_or(Mask{});
    const bool   grow = hide != m.keepInside;   // with Keep inside, hiding takes from the regions
    const QRectF before = Geometry::maskBox(m);

    // The regions it meets, then the holes in them and the islands in those (inside their outlines), as one area;
    // the others are kept as they are.
    const auto outlineOf = [&c](const Body& b) {
        return Geometry::outlineOf(b, QRectF(b.place.pos, QSizeF(b.size)), c.seed);
    };
    QList<Body>  regions, holes, metRegions, metHoles;
    QPainterPath reach;
    for (const Body& r : std::as_const(m.regions)) {
        if (const QPainterPath o = outlineOf(r); o.intersects(area)) {
            metRegions.append(r);
            reach.addPath(o);
        }
    }
    for (const auto& [from, taken, kept] : {std::tuple{&m.regions, &metRegions, &regions},
                                          std::tuple{&m.holes, &metHoles, &holes}})
        for (const Body& b : std::as_const(*from))
            if (!taken->contains(b))
                (outlineOf(b).intersects(reach) ? taken : kept)->append(b);
    const QPainterPath met = Geometry::maskOutline(metRegions, metHoles, c.seed);
    // Wholly inside, it adds nothing; wholly outside, it takes nothing. By the areas, not contains(): a hole wholly
    // inside the stroke has no edge crossing it, and contains() takes the stroke as inside.
    if ((grow ? area.subtracted(met) : area.intersected(met)).isEmpty())
        return false;

    const QPainterPath result = (grow ? met.united(area) : met.subtracted(area)).simplified();
    if (!c.mask)
        m.id = ElementId::mint();
    const QList<QPolygonF> pieces = result.toSubpathPolygons();
    for (qsizetype i = 0; i < pieces.size(); ++i)
        if (const std::optional<Body> r = regionRound(pieces[i], tolerance, ElementId::mint()))
            (depthOf(pieces, i) % 2 == 0 ? regions : holes).append(*r);
    if (regions.isEmpty()) {
        c.mask.reset();
        return true;
    }
    m.regions = regions;
    m.holes   = holes;

    // The fade where it was on the object, on the box round the regions as they are now.
    const QRectF after = Geometry::maskBox(m);
    if (!before.isEmpty() && m.fade)
        m.fade = QLineF(sameFraction(m.fade->p1(), before, after), sameFraction(m.fade->p2(), before, after));
    m.tone = Geometry::crossMoved(m.tone, before, after);
    c.mask = m;
    return true;
}

}  // namespace Edits

}  // namespace StripEdit
