#include "stripdiff.hpp"

#include "chain.hpp"

#include <QHash>
#include <QSet>

#include <algorithm>
#include <tuple>

namespace Script {

namespace {

//! Page ids are compared as the reader compares them: case-insensitive.
bool samePage(const QString& a, const QString& b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

int pageIndex(const Strip& strip, const QString& uid)
{
    for (int i = 0; i < strip.pages.size(); ++i)
        if (samePage(strip.pages[i], uid))
            return i;
    return -1;
}

bool excluded(const Text& text)
{
    return valueOf(text.meta, k_keptOut).compare(k_yes, Qt::CaseInsensitive) == 0;
}

/**
 * \brief Where each page-box stands. A `page-id` an earlier page-box has is read as none (the first keeps it). A free
 *        page-box takes the first page of its stretch (after the bound page-box before it, before the bound one
 *        after it) that no page-box is bound to and no free one before it took.
 */
QList<PageState> bindingsOf(const Document& script, const Strip& strip)
{
    using Binding = PageState::Binding;
    const qsizetype  n = script.pages.size();
    QList<PageState> out(n);
    QList<bool>      taken(strip.pages.size(), false);
    for (qsizetype i = 0; i < n; ++i) {
        const QString id = valueOf(script.pages[i].meta, k_pageId);
        if (id.isEmpty())
            continue;
        const int p = pageIndex(strip, id);
        if (p < 0)
            out[i].binding = Binding::Waiting;
        else if (!taken[p]) {
            out[i]   = {Binding::Bound, p};
            taken[p] = true;
        }
    }

    QList<int> limit(n);   // the page of the next bound page-box, where a stretch ends
    int        next = int(strip.pages.size());
    for (qsizetype i = n - 1; i >= 0; --i) {
        limit[i] = next;
        if (out[i].binding == Binding::Bound)
            next = out[i].page;
    }

    int from = 0;
    for (qsizetype i = 0; i < n; ++i) {
        if (out[i].binding == Binding::Bound) {
            from = out[i].page + 1;
            continue;
        }
        if (out[i].binding == Binding::Waiting)
            continue;
        while (from < limit[i] && taken[from])
            ++from;
        if (from < limit[i])
            out[i] = {Binding::Tentative, from++};
    }
    return out;
}

//! The page a page-box stands for: its strip page's uid, a waiting one's `page-id`, or none. A free page-box
//! stands for none, even lined up with a page: that is a hint, not a binding.
QString uidOf(const Document& script, const Strip& strip, const PageState& state, int page)
{
    if (state.binding == PageState::Binding::Bound)
        return strip.pages[state.page];
    if (state.binding == PageState::Binding::Waiting)
        return valueOf(script.pages[page].meta, k_pageId);
    return {};
}

//! The first page-box standing for the page @p uid, or -1.
int boxOf(const Document& script, const Strip& strip, const Comparison& c, const QString& uid)
{
    for (int i = 0; i < c.pages.size(); ++i) {
        const QString mine = uidOf(script, strip, c.pages[i], i);
        if (!mine.isEmpty() && samePage(mine, uid))
            return i;
    }
    return -1;
}

/**
 * \brief Sorts @p items by @p rank; one ranked -1 keeps its place right after the item before it (at the start when
 *        none is ranked before it).
 */
template<class T>
void orderBy(QList<T>& items, const QList<int>& rank)
{
    struct Group
    {
        int      rank;
        QList<T> items;
    };
    QList<Group> groups{Group{-1, {}}};
    for (qsizetype i = 0; i < items.size(); ++i) {
        if (rank[i] >= 0)
            groups.append(Group{rank[i], {}});
        groups.last().items.append(items[i]);
    }
    std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return a.rank < b.rank; });
    items.clear();
    for (const Group& g : groups)
        items += g.items;
}

//! Where a text-box for the words @p words goes among @p row's: before the first whose words come later.
int placeOf(const QList<TextState>& row, int words)
{
    for (int i = 0; i < row.size(); ++i)
        if (row[i].words > words)
            return i;
    return int(row.size());
}

//! A new empty page-box bound to strip page @p page, before the page-box of the next page bound. @return Its index.
int insertBound(Document& script, const Strip& strip, int page)
{
    const QList<PageState> states = bindingsOf(script, strip);
    const auto             later  = std::find_if(states.cbegin(), states.cend(), [&](const PageState& s) {
        return s.binding == PageState::Binding::Bound && s.page > page;
    });
    Page box;
    box.meta.append({Entry::Kind::Pair, QString(k_pageId), strip.pages[page]});
    const int at = int(later - states.cbegin());
    script.pages.insert(at, box);
    return at;
}

/**
 * \brief The page-box of the page @p uid; for a strip page none is bound to, a new one in its place: the author's arrow
 *        binds it, a free page-box lined up with it stays free. -1 for a page not on the strip with no page-box.
 */
int boxFor(Document& script, const Strip& strip, const QString& uid)
{
    const int box = boxOf(script, strip, compare(script, strip), uid);
    if (box >= 0)
        return box;
    const int page = pageIndex(strip, uid);
    return page < 0 ? -1 : insertBound(script, strip, page);
}

//! @p text, for the strip-only words @p words, put in its page's page-box (boxFor()) in reading order.
bool add(Document& script, const Strip& strip, int words, const Text& text)
{
    if (!compare(script, strip).stripOnly.contains(words))
        return false;
    const int box = boxFor(script, strip, strip.words[words].page);
    if (box < 0)
        return false;
    script.pages[box].texts.insert(placeOf(compare(script, strip).texts[box], words), text);
    return true;
}

}  // namespace

QList<StripWords> wordsOf(const QStringList& pages, const std::vector<Platemaker::Models::StripOverlay>& overlays,
                          const Composition::Map& compositions)
{
    QList<const Platemaker::Models::StripOverlay*> objects;
    for (const auto& o : overlays)
        objects << &o;
    // A page not in the strip (removed: its objects wait) comes after every page that is.
    const auto pageOf = [&pages](const Platemaker::Models::StripOverlay* o) {
        const int at = int(pages.indexOf(QString::fromStdString(o->anchorInputUid)));
        return at < 0 ? int(pages.size()) : at;
    };
    std::stable_sort(objects.begin(), objects.end(), [&](const auto* a, const auto* b) {
        return std::tuple(pageOf(a), a->yFrac, a->xFrac) < std::tuple(pageOf(b), b->yFrac, b->xFrac);
    });

    QList<StripWords> out;
    for (const auto* o : std::as_const(objects)) {
        const QString      uid = QString::fromStdString(o->uid);
        const Composition  c   = compositions.value(uid);   // none for a raster: no words
        for (const ElementId id : Chain::wordsInOrder(c))
            for (const Words& w : c.words)
                if (w.id == id)
                    out.append({id, w.text.body, QString::fromStdString(o->anchorInputUid), uid});
    }
    return out;
}

Comparison compare(const Document& script, const Strip& strip)
{
    Comparison c;
    c.pages = bindingsOf(script, strip);

    QHash<ElementId, int> words;
    for (int k = 0; k < strip.words.size(); ++k)
        words.insert(strip.words[k].id, k);

    QSet<ElementId> carried;
    for (int p = 0; p < script.pages.size(); ++p) {
        const QString    mine = uidOf(script, strip, c.pages[p], p);
        QList<TextState> row;
        for (const Text& text : script.pages[p].texts) {
            if (text.panel) {
                row.append(TextState{Panel});
                continue;
            }
            TextState       s;
            const ElementId id = idOf(text);
            if (!id || carried.contains(id)) {
                row.append(TextState{ScriptOnly});
                continue;
            }
            carried.insert(id);
            if (!words.contains(id)) {
                s.flags = Gone;
            } else {
                s.words             = words.value(id);
                const StripWords& w = strip.words[s.words];
                if (excluded(text)) {
                    s.flags = Excluded;
                } else {
                    if (text.text != w.text)
                        s.flags |= TextDiffers;
                    if (mine.isEmpty() || pageIndex(strip, w.page) < 0)
                        s.flags |= Waiting;
                    else if (!samePage(mine, w.page))
                        s.flags |= PageDiffers;
                }
            }
            row.append(s);
        }
        c.texts.append(row);
    }

    for (int k = 0; k < strip.words.size(); ++k)
        if (!carried.contains(strip.words[k].id))
            c.stripOnly.append(k);
    return c;
}

QList<std::pair<int, int>> pickedTexts(const Comparison& c, const Strip& strip, const QStringList& objects,
                                       ElementId words)
{
    QList<std::pair<int, int>> out;
    for (int p = 0; p < c.texts.size(); ++p)
        for (int t = 0; t < c.texts[p].size(); ++t)
            if (const int k = c.texts[p][t].words; k >= 0)
                if (words ? strip.words[k].id == words : objects.contains(strip.words[k].object))
                    out.append({p, t});
    return out;
}

void follow(Document& script, const Strip& strip)
{
    QList<int> rank;
    for (const PageState& s : bindingsOf(script, strip))
        rank.append(s.binding == PageState::Binding::Bound ? s.page : -1);
    orderBy(script.pages, rank);

    // A strip page no page-box stands for gets an empty one, before the page-box of the next page bound.
    QList<PageState> states = bindingsOf(script, strip);
    for (int p = 0; p < strip.pages.size(); ++p) {
        if (std::any_of(states.cbegin(), states.cend(), [&](const PageState& s) { return s.page == p; }))
            continue;
        insertBound(script, strip, p);
        states = bindingsOf(script, strip);
    }

    const Comparison c = compare(script, strip);
    for (int p = 0; p < script.pages.size(); ++p) {
        script.pages[p].drawn = c.pages[p].binding == PageState::Binding::Bound ? strip.heights.value(c.pages[p].page) : std::nullopt;
        QList<Text> ordered;
        QList<Text> part;    // a panel and its texts, or those before the first panel
        QList<int>  words;
        const auto  close = [&] {
            orderBy(part, words);
            ordered += part;
            part.clear();
            words.clear();
        };
        for (int t = 0; t < c.texts[p].size(); ++t) {
            if (script.pages[p].texts[t].panel)
                close();
            part.append(script.pages[p].texts[t]);
            words.append(c.texts[p][t].words);
        }
        close();
        script.pages[p].texts = ordered;
    }
}

Document labelled(Document script, const Strip& strip, const QString& chapter, const QStringList& fileNames)
{
    // A label replaces the one there, in its place, or comes first among the block's lines; an empty one goes.
    setValue(script.chapter, k_chapter, chapter, 0);
    const QList<PageState> states = bindingsOf(script, strip);
    for (int p = 0; p < script.pages.size(); ++p) {
        const int page = states[p].binding == PageState::Binding::Bound ? states[p].page : -1;
        Entries& meta = script.pages[p].meta;
        setValue(meta, k_page, page < 0 ? QString() : QString::number(page + 1), 0);   // counted from 1
        const auto number = std::find_if(meta.cbegin(), meta.cend(), [](const Entry& e) { return e.key == k_page; });
        setValue(meta, k_file, page < 0 || page >= fileNames.size() ? QString() : fileNames[page],
                 number == meta.cend() ? 0 : number - meta.cbegin() + 1);   // right after its number
    }
    return script;
}

bool toScript(Document& script, const Strip& strip, int page, int text)
{
    const Comparison c = compare(script, strip);
    if (page < 0 || page >= c.texts.size() || text < 0 || text >= c.texts[page].size())
        return false;
    const TextState s = c.texts[page][text];
    if (s.flags & Panel)
        return false;
    if (s.flags & (ScriptOnly | Gone | Excluded)) {
        script.pages[page].texts.removeAt(text);
        return true;
    }

    const StripWords& w       = strip.words[s.words];
    bool              changed = false;
    if (s.flags & TextDiffers) {
        script.pages[page].texts[text].text = w.text;
        changed                             = true;
    }
    if (s.flags & PageDiffers) {   // its words' page is on the strip: boxFor() finds or makes its page-box
        const Text moved = script.pages[page].texts.takeAt(text);
        const int  box   = boxFor(script, strip, w.page);
        script.pages[box].texts.insert(placeOf(compare(script, strip).texts[box], s.words), moved);
        changed = true;
    }
    return changed;
}

bool addToScript(Document& script, const Strip& strip, int words)
{
    if (words < 0 || words >= strip.words.size())
        return false;
    Text text;
    text.meta.append({Entry::Kind::Pair, QString(k_id), strip.words[words].id.toHex()});
    text.text = strip.words[words].text;
    return add(script, strip, words, text);
}

bool keepOutOfScript(Document& script, const Strip& strip, int words)
{
    if (words < 0 || words >= strip.words.size())
        return false;
    Text text;
    text.meta.append({Entry::Kind::Pair, QString(k_id), strip.words[words].id.toHex()});
    text.meta.append({Entry::Kind::Pair, QString(k_keptOut), QString(k_yes)});
    return add(script, strip, words, text);
}

std::optional<StripChange> toStrip(const Document& script, const Strip& strip, int page, int text)
{
    const Comparison c = compare(script, strip);
    if (page < 0 || page >= c.texts.size() || text < 0 || text >= c.texts[page].size())
        return std::nullopt;
    const TextState s = c.texts[page][text];
    StripChange     change;
    if (s.flags & TextDiffers)
        change.text = script.pages[page].texts[text].text;
    if ((s.flags & PageDiffers) && c.pages[page].page >= 0)
        change.page = strip.pages[c.pages[page].page];
    if (!change.text && !change.page)
        return std::nullopt;
    change.words = strip.words[s.words].id;
    return change;
}

std::optional<QString> balloonPage(const Document& script, const Strip& strip, int page, int text)
{
    const Comparison c = compare(script, strip);
    if (page < 0 || page >= c.texts.size() || text < 0 || text >= c.texts[page].size())
        return std::nullopt;
    if (!(c.texts[page][text].flags & (ScriptOnly | Gone)) || excluded(script.pages[page].texts[text])
        || c.pages[page].binding != PageState::Binding::Bound)
        return std::nullopt;
    return strip.pages[c.pages[page].page];
}

void setId(Document& script, int page, int text, ElementId id)
{
    Entries& meta = script.pages[page].texts[text].meta;
    const auto at = std::find_if(meta.begin(), meta.end(), [](const Entry& e) {
        return e.kind == Entry::Kind::Pair && e.key.compare(k_id, Qt::CaseInsensitive) == 0;
    });
    if (at != meta.end())
        at->value = id.toHex();
    else
        meta.append({Entry::Kind::Pair, QString(k_id), id.toHex()});
}

namespace {

//! Whether the page-box standing as @p s is free: no strip page bound to it (lined up with one or not).
bool isFree(const PageState& s)
{
    return s.binding == PageState::Binding::Tentative || s.binding == PageState::Binding::Unplaced;
}

//! The page-box bound to strip page @p page among @p states, or -1.
int boundTo(const QList<PageState>& states, int page)
{
    for (int i = 0; i < states.size(); ++i)
        if (states[i].binding == PageState::Binding::Bound && states[i].page == page)
            return i;
    return -1;
}

//! Whether strip page @p page may take a free page-box: none is bound to it, or only an empty one.
bool isOpen(const Document& script, const QList<PageState>& states, int page)
{
    const int bound = boundTo(states, page);
    return bound < 0 || script.pages[bound].texts.isEmpty();
}

}  // namespace

QList<int> pagesToBind(const Document& script, const Strip& strip, int box)
{
    const QList<PageState> states = bindingsOf(script, strip);
    if (box < 0 || box >= states.size() || !isFree(states[box]))
        return {};
    QList<int> out;
    for (int p = 0; p < strip.pages.size(); ++p)
        if (isOpen(script, states, p))
            out.append(p);
    if (out.removeOne(states[box].page))   // the one it lines up with first
        out.prepend(states[box].page);
    return out;
}

QList<int> boxesToBind(const Document& script, const Strip& strip, int page)
{
    const QList<PageState> states = bindingsOf(script, strip);
    if (page < 0 || page >= strip.pages.size() || !isOpen(script, states, page))
        return {};
    QList<int> out;
    for (int i = 0; i < states.size(); ++i)
        if (isFree(states[i]))
            out.insert(states[i].page == page ? 0 : out.size(), i);   // the one lined up with it first
    return out;
}

bool bind(Document& script, const Strip& strip, int box, int page)
{
    if (!pagesToBind(script, strip, box).contains(page))
        return false;
    const int empty = boundTo(bindingsOf(script, strip), page);   // the empty page-box it takes the place of
    Entries&  meta  = script.pages[box].meta;
    meta.removeIf([](const Entry& e) {
        return e.kind == Entry::Kind::Pair && e.key.compare(k_pageId, Qt::CaseInsensitive) == 0;
    });
    meta.prepend({Entry::Kind::Pair, QString(k_pageId), strip.pages[page]});
    if (empty >= 0)
        script.pages.removeAt(empty);
    return true;
}

int allToScript(Document& script, const Strip& strip)
{
    // One at a time, compared again after each: a removal or a move shifts the text-boxes after it.
    const auto one = [&] {
        const Comparison c = compare(script, strip);
        for (int p = 0; p < c.texts.size(); ++p)
            for (int t = 0; t < c.texts[p].size(); ++t)
                if (c.texts[p][t].flags & (TextDiffers | PageDiffers | ScriptOnly | Gone))
                    if (toScript(script, strip, p, t))
                        return true;
        for (const int w : c.stripOnly)
            if (addToScript(script, strip, w))
                return true;
        return false;
    };
    // Each change settles one text-box or one words for good; the bound only guards against one that would not.
    qsizetype bound = strip.words.size();
    for (const Page& p : std::as_const(script.pages))
        bound += p.texts.size();
    int changed = 0;
    while (changed <= bound && one())
        ++changed;
    return changed;
}

QList<StripChange> allToStrip(const Document& script, const Strip& strip)
{
    const Comparison   c = compare(script, strip);
    QList<StripChange> out;
    for (int p = 0; p < c.texts.size(); ++p)
        for (int t = 0; t < c.texts[p].size(); ++t)
            if (const auto change = toStrip(script, strip, p, t))
                out << *change;
    return out;
}

}  // namespace Script
