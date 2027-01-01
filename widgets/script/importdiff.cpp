#include "importdiff.hpp"

#include "lcs.hpp"

#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace Script {

namespace {

QList<Address> flatten(const Document& d)
{
    QList<Address> out;
    for (int p = 0; p < d.pages.size(); ++p)
        for (int t = 0; t < d.pages[p].texts.size(); ++t)
            out.append({p, t});
    return out;
}

/**
 * \brief Pairs what @p at left unpaired in order: each with the first item of @p to's between the pairs around it
 *        that @p fits it. @p m is the size of @p to.
 */
template<class Fits>
void fillGaps(QList<qsizetype>& at, qsizetype m, Fits fits)
{
    qsizetype last = -1;
    for (qsizetype i = 0; i < at.size(); ++i) {
        if (at[i] >= 0) {
            last = at[i];
            continue;
        }
        qsizetype end = m;
        for (qsizetype k = i + 1; k < at.size(); ++k)
            if (at[k] >= 0) {
                end = at[k];
                break;
            }
        for (qsizetype j = last + 1; j < end; ++j)
            if (fits(i, j)) {
                at[i] = j;
                last  = j;
                break;
            }
    }
}

/**
 * Two texts are one rewritten, not one replaced by another, when at least one in this many of their words is a word
 * they share in order (each shared word counted on both sides): half, by default.
 */
constexpr qsizetype k_rewrittenOneIn = 2;

//! @p text's words, lower case: its runs of letters and digits.
QStringList wordsOf(const QString& text)
{
    static const QRegularExpression word(QStringLiteral(R"(\w+)"), QRegularExpression::UseUnicodePropertiesOption);
    QStringList out;
    for (auto it = word.globalMatch(text); it.hasNext();)
        out << it.next().captured().toLower();
    return out;
}

//! Whether @p a and @p b are one text rewritten: they share enough of their words, in order.
bool rewritten(const QString& a, const QString& b)
{
    const QStringList      x = wordsOf(a), y = wordsOf(b);
    const QList<qsizetype> at     = lcs(x, y);
    const qsizetype        shared = std::count_if(at.begin(), at.end(), [](qsizetype j) { return j >= 0; });
    return 2 * shared * k_rewrittenOneIn >= x.size() + y.size();
}

// The keys two items are paired by: a shared id, or else (texts) an equal text. An item with neither can never be
// paired by its key, only in order; the two sides' "neither" differ so that they never match each other.
const QString k_shared(QStringLiteral("=")), k_byText(QStringLiteral("t")), k_panel(QStringLiteral("f")),
    k_importOnly(QStringLiteral("i")), k_projectOnly(QStringLiteral("p"));

QString pageIdOf(const Page& p)
{
    return valueOf(p.meta, k_pageId).toLower();
}

/**
 * \brief Each imported page-box's pair: by its `id`; one with none, by its texts @p at already paired (@p from and
 *        @p to: the two sides' text-boxes), with the project's page-box holding the most of them, when none other
 *        holds as many, that page-box has no pair by its `id`, and no other imported page-box has as many there.
 */
QList<int> pairPages(const Document& project, const Document& imported, const QList<Address>& from,
                     const QList<Address>& to, const QList<qsizetype>& at)
{
    if (noPages(imported))
        return {-1};

    QList<int> out(imported.pages.size(), -1);
    QSet<int>  byId;
    for (int i = 0; i < imported.pages.size(); ++i) {
        const QString id = pageIdOf(imported.pages[i]);
        for (int j = 0; !id.isEmpty() && j < project.pages.size(); ++j)
            if (pageIdOf(project.pages[j]) == id) {
                out[i] = j;
                byId.insert(j);
                break;
            }
    }

    QList<QList<int>> counts(imported.pages.size(), QList<int>(project.pages.size(), 0));
    for (qsizetype k = 0; k < from.size(); ++k)
        if (at[k] >= 0)
            ++counts[from[k].page][to[at[k]].page];
    // The page-box holding the most of an imported page-box's texts, and how many: none on a tie.
    QList<std::pair<int, int>> most(imported.pages.size(), {-1, 0});
    for (int i = 0; i < imported.pages.size(); ++i) {
        if (out[i] >= 0)
            continue;
        for (int j = 0; j < project.pages.size(); ++j) {
            if (counts[i][j] > most[i].second)
                most[i] = {j, counts[i][j]};
            else if (counts[i][j] == most[i].second)
                most[i].first = -1;
        }
    }
    for (int i = 0; i < imported.pages.size(); ++i) {
        const auto [page, held] = most[i];
        if (page < 0 || byId.contains(page))
            continue;
        bool rival = false;
        for (int k = 0; k < most.size(); ++k)
            rival = rival || (k != i && most[k].first == page && most[k].second >= held);
        if (!rival)
            out[i] = page;
    }
    return out;
}

//! Whether the script has all of the imported page-box @p page already, merged into a page-box that pairs with another of the file's.
bool isTaken(const ImportComparison& c, int page)
{
    const QList<ImportPair>& texts = c.texts[page];
    return !texts.isEmpty() && std::none_of(texts.cbegin(), texts.cend(), [](const ImportPair& p) { return p.project.isNull(); });
}

/**
 * \brief pageFills() for every imported page-box. Between what the script has of the file's before it and after it, the nth of the file's
 *        page-boxes alone fills the nth empty page.
 */
QList<int> fillsOf(const Document& project, const Document& imported, const ImportComparison& c)
{
    QList<int> out(imported.pages.size(), -1);
    if (noPages(imported))
        return out;
    // The first and the last of the project's page-boxes that have something of the imported page-box @p page.
    const auto held = [&](int page) {
        std::pair<int, int> at{int(project.pages.size()), -1};
        const auto          with = [&at](int p) { at = {std::min(at.first, p), std::max(at.second, p)}; };
        if (c.pages[page] >= 0)
            with(c.pages[page]);
        for (const ImportPair& pair : c.texts[page])
            if (!pair.project.isNull())
                with(pair.project.page);
        return at;
    };
    int next = 0;   // the project's page-box to look from
    for (int i = 0; i < imported.pages.size(); ++i) {
        next = std::max(next, held(i).second + 1);
        if (c.pages[i] >= 0 || imported.pages[i].texts.isEmpty() || isTaken(c, i))
            continue;
        int end = int(project.pages.size());
        for (int k = i + 1; k < imported.pages.size(); ++k)
            end = std::min(end, held(k).first);
        for (; next < end && out[i] < 0; ++next)
            if (!pageIdOf(project.pages[next]).isEmpty() && project.pages[next].texts.isEmpty())
                out[i] = next;
    }
    return out;
}

/**
 * \brief @p page, whose texts are to be @p theirs too, takes the notes it has not, and, while it has no texts of its own, where that one ends:
 *        the gap below counts from there.
 */
void takeSaid(Page& page, const Page& theirs)
{
    if (page.texts.isEmpty() && valueOf(page.meta, k_cut).isEmpty())
        setValue(page.meta, k_cut, valueOf(theirs.meta, k_cut), page.meta.size() - commentsOf(page.meta).size());
    for (const Entry& e : theirs.meta)
        if (e.kind == Entry::Kind::Comment && !page.meta.contains(e))
            page.meta.append(e);
}

//! What an imported text-box with no pair may land between: the pages, and the project's text-box it follows.
struct Range
{
    int     first = -1, last = -1;
    Address after;   //!< The project's text-box paired with the last imported one before it; null when none is.
};

Range rangeOf(const ImportComparison& c, const Document& project, const Document& imported, int page, int text)
{
    if (page < 0 || page >= c.texts.size() || text < 0 || text >= c.texts[page].size()
        || !c.texts[page][text].project.isNull() || project.pages.isEmpty())
        return {};
    Range   r;
    Address before;
    bool    past = false;
    for (const Address& a : flatten(imported)) {
        const Address pair = c.texts[a.page][a.text].project;
        if (a == Address{page, text}) {
            past = true;
        } else if (!pair.isNull() && !past) {
            before = pair;
        } else if (!pair.isNull()) {
            r.last = pair.page;
            break;
        }
    }
    r.after = before;
    r.first = before.isNull() ? 0 : before.page;
    if (r.last < 0)
        r.last = int(project.pages.size()) - 1;
    return r;
}

//! Where the project's text-boxes alone in its page-box @p onto end after its @p after (its start, when that stands on
//! another page-box): the lowest an imported text-box before the next pair may stand.
int lowestIn(const ImportComparison& c, int onto, const Address& after)
{
    int at = onto == after.page ? after.text + 1 : 0;
    while (at < c.project[onto].size() && c.project[onto][at].isNull())
        ++at;
    return at;
}

/**
 * \brief Where in the project's page-box @p onto an imported text-box lands after the project's @p after: past the
 *        project's text-boxes alone there (lowestIn()), as the script's own stay above what the file brings, but not
 *        into a further panel: it is said in the one it comes after.
 */
int placeIn(const ImportComparison& c, const Document& project, int onto, const Address& after)
{
    const int first = onto == after.page ? after.text + 1 : 0, last = lowestIn(c, onto, after);
    for (int at = std::max(first, 1); at < last; ++at)
        if (project.pages[onto].texts[at].panel)
            return at;
    return last;
}

/**
 * \brief @p what put on the project's page-box @p onto, if rangeOf() allows the imported text-box there: before the
 *        project's text-box @p before, as near as the order allows (between the pairs of the ones before and after
 *        it); with none asked (-1), where placeIn() says.
 */
bool land(Document& project, const Document& imported, int page, int text, const Text& what, int onto,
          int before = -1)
{
    const ImportComparison c = compareImport(project, imported);
    const Range            r = rangeOf(c, project, imported, page, text);
    if (r.first < 0 || onto < r.first || onto > r.last)
        return false;
    const int first = onto == r.after.page ? r.after.text + 1 : 0;   // right after the pair of the one before it
    const int last  = lowestIn(c, onto, r.after);                      // before the next pair
    project.pages[onto].texts.insert(before < 0 ? placeIn(c, project, onto, r.after) : std::clamp(before, first, last),
                                     what);
    return true;
}

}  // namespace

bool noPages(const Document& imported)
{
    return imported.pages.size() == 1 && pageIdOf(imported.pages[0]).isEmpty();
}

ImportComparison compareImport(const Document& project, const Document& imported)
{
    ImportComparison     c;
    const QList<Address> from = flatten(imported), to = flatten(project);
    const auto           textOf = [](const Document& d, const Address& a) -> const Text& {
        return d.pages[a.page].texts[a.text];
    };
    QSet<ElementId> ids, theirs;
    for (const Address& a : to)
        ids.insert(idOf(textOf(project, a)));
    for (const Address& a : from)
        theirs.insert(idOf(textOf(imported, a)));
    const auto key = [&](const Text& t, const QSet<ElementId>& other) {
        if (t.panel)
            return k_panel + t.text;
        const ElementId id = idOf(t);
        return id && other.contains(id) ? k_shared + id.toHex() : k_byText + t.text;
    };
    QStringList fromKeys, toKeys;
    for (const Address& a : from)
        fromKeys << key(textOf(imported, a), ids);
    for (const Address& a : to)
        toKeys << key(textOf(project, a), theirs);

    QList<qsizetype> at = lcs(fromKeys, toKeys);
    c.pages             = pairPages(project, imported, from, to, at);
    const bool across   = noPages(imported);
    fillGaps(at, to.size(), [&](qsizetype i, qsizetype j) {
        const int pair = c.pages[from[i].page];
        const Text& theirs = textOf(imported, from[i]);
        const Text& mine   = textOf(project, to[j]);
        return (pair < 0 ? across : to[j].page == pair) && theirs.panel == mine.panel
            && rewritten(theirs.text, mine.text);
    });

    for (const Page& p : imported.pages)
        c.texts.append(QList<ImportPair>(p.texts.size()));
    for (const Page& p : project.pages)
        c.project.append(QList<Address>(p.texts.size()));
    for (qsizetype i = 0; i < from.size(); ++i) {
        if (at[i] < 0)
            continue;
        const Address mine = from[i], theirsAt = to[at[i]];
        const int     pair = c.pages[mine.page];
        c.texts[mine.page][mine.text] = {theirsAt, textOf(imported, mine).text != textOf(project, theirsAt).text,
                                         pair >= 0 && theirsAt.page != pair};
        c.project[theirsAt.page][theirsAt.text] = mine;
    }
    return c;
}

QList<PageRow> pageRows(const Document& project, const Document& imported)
{
    const int        projectPages = int(project.pages.size());
    QList<int>       pairs;
    if (!noPages(imported)) {
        const ImportComparison c = compareImport(project, imported);
        const QList<int>       fills = fillsOf(project, imported, c);
        for (int i = 0; i < c.pages.size(); ++i)
            pairs << std::max(c.pages[i], fills[i]);   // level with the one it would fill
    }
    const int        theirs = int(pairs.size());
    QList<PageRow>   out;
    int              mine = 0, file = 0;
    bool             paired = false;   // a pair stood above: a file's page-box alone follows its previous one
    // Before any pair, a file's page-box alone waits for the project's page-boxes above the next pair (all of them,
    // when none follows): where takePage() puts it.
    const auto projectFirst = [&] {
        if (paired || mine >= projectPages)
            return false;
        for (int k = file; k < theirs; ++k)
            if (pairs[k] >= mine)
                return pairs[k] != mine;
        return true;
    };
    while (mine < projectPages || file < theirs) {
        const bool alone = file < theirs && pairs[file] < mine;   // no pair, or one already passed
        if (file < theirs && mine < projectPages && pairs[file] == mine) {
            out.append({mine++, file++});
            paired = true;
        } else if (alone && !projectFirst()) {
            out.append({-1, file++});
        } else {   // the project's alone; a file's page-box still to come pairs below it
            out.append({mine++, -1});
        }
    }
    return out;
}

std::pair<int, int> landing(const Document& project, const Document& imported, int page, int text)
{
    const Range r = rangeOf(compareImport(project, imported), project, imported, page, text);
    return {r.first, r.last};
}

Address landsAt(const Document& project, const Document& imported, int page, int text)
{
    const ImportComparison c = compareImport(project, imported);
    if (!noPages(imported) && c.pages.value(page, -1) < 0)
        return {};   // its page-box is placed first (takePage())
    const Range r = rangeOf(c, project, imported, page, text);
    if (r.first < 0)
        return {};
    const int own  = c.pages[page];
    const int onto = own >= r.first && own <= r.last ? own : r.first;
    return {onto, placeIn(c, project, onto, r.after)};
}

bool take(Document& project, const Document& imported, int page, int text)
{
    const ImportComparison c = compareImport(project, imported);
    if (page < 0 || page >= c.texts.size() || text < 0 || text >= c.texts[page].size())
        return false;
    const ImportPair pair = c.texts[page][text];
    const Text&      mine = imported.pages[page].texts[text];
    if (pair.project.isNull()) {
        const Address at = landsAt(project, imported, page, text);
        if (at.isNull())
            return false;
        project.pages[at.page].texts.insert(at.text, mine);
        return true;
    }

    QList<Text>& theirs  = project.pages[pair.project.page].texts;
    bool         changed = false;
    if (pair.textDiffers) {
        theirs[pair.project.text].text = mine.text;
        changed                        = true;
    }
    if (pair.pageDiffers) {
        const Text moved = theirs.takeAt(pair.project.text);
        if (land(project, imported, page, text, moved, c.pages[page]))
            changed = true;
        else
            project.pages[pair.project.page].texts.insert(pair.project.text, moved);   // the order forbids it
    }
    return changed;
}

int takeAll(Document& project, const Document& imported)
{
    int placed = 0;   // the texts that came with a page-box placed
    for (int p = 0; p < imported.pages.size(); ++p)
        if (takePage(project, imported, p))
            placed += int(imported.pages[p].texts.size());

    // Each pass that changes something lets at least one more text-box in; as many passes as text-boxes bound it,
    // should equal texts ever pair otherwise after a take.
    QSet<std::pair<int, int>> taken;
    const qsizetype           passes = flatten(imported).size() + 1;
    bool                      more   = true;
    for (qsizetype pass = 0; more && pass < passes; ++pass) {
        more = false;
        for (int p = 0; p < imported.pages.size(); ++p)
            for (int t = 0; t < imported.pages[p].texts.size(); ++t)
                if (take(project, imported, p, t)) {
                    taken.insert({p, t});
                    more = true;
                }
    }
    return placed + int(taken.size());
}

bool takeOnto(Document& project, const Document& imported, int page, int text, int onto, int before)
{
    if (page < 0 || page >= imported.pages.size() || text < 0 || text >= imported.pages[page].texts.size())
        return false;
    return land(project, imported, page, text, imported.pages[page].texts[text], onto, before);
}

int pageFills(const Document& project, const Document& imported, int page)
{
    return fillsOf(project, imported, compareImport(project, imported)).value(page, -1);
}

int pageLandsAt(const Document& project, const Document& imported, int page)
{
    const ImportComparison c = compareImport(project, imported);
    if (page < 0 || page >= c.pages.size() || c.pages[page] >= 0 || noPages(imported) || isTaken(c, page))
        return -1;   // a file with no pages has c.pages {-1}, its one page-box no page-box to place
    for (int q = page - 1; q >= 0; --q)
        if (c.pages[q] >= 0)
            return c.pages[q] + 1;
    for (int q = page + 1; q < c.pages.size(); ++q)
        if (c.pages[q] >= 0)
            return c.pages[q];
    return int(project.pages.size());
}

bool takePage(Document& project, const Document& imported, int page, int before)
{
    const int lands = pageLandsAt(project, imported, page);
    if (lands < 0)
        return false;
    if (const int onto = before < 0 ? pageFills(project, imported, page) : -1; onto >= 0) {
        takeSaid(project.pages[onto], imported.pages[page]);
        project.pages[onto].texts = imported.pages[page].texts;
        return true;
    }
    if (before < 0 || before > project.pages.size())
        before = lands;
    Page taken = imported.pages[page];
    taken.meta.removeIf([](const Entry& e) {
        return e.kind == Entry::Kind::Pair && e.key.compare(k_pageId, Qt::CaseInsensitive) == 0;
    });
    project.pages.insert(before, taken);
    return true;
}

int mergePage(Document& project, const Document& imported, int page, int onto)
{
    Document merged = project;
    takeSaid(merged.pages[onto], imported.pages[page]);
    for (int t = 0; t < imported.pages[page].texts.size(); ++t) {
        const ImportPair pair = compareImport(merged, imported).texts[page][t];
        Text             text = imported.pages[page].texts[t];
        if (!pair.project.isNull()) {
            QList<Text>& there = merged.pages[pair.project.page].texts;
            there[pair.project.text].text = text.text;
            if (pair.project.page == onto)
                continue;
            text = there.takeAt(pair.project.text);   // the project's own, its metadata with it
        }
        // After one of the file's it stands as any text taken does; the first goes below all the script has of its own.
        const Range r = rangeOf(compareImport(merged, imported), merged, imported, page, t);
        if (!land(merged, imported, page, t, text, onto, r.after.page == onto ? -1 : int(merged.pages[onto].texts.size())))
            return t;
    }
    project = merged;
    return -1;
}

bool copyOnto(Document& project, const Document& imported, int page, int text, int onto)
{
    if (page < 0 || page >= imported.pages.size() || text < 0 || text >= imported.pages[page].texts.size()
        || onto < 0 || onto >= project.pages.size())
        return false;
    Text copy = imported.pages[page].texts[text];
    copy.meta.removeIf([](const Entry& e) {
        return e.kind == Entry::Kind::Pair && e.key.compare(k_id, Qt::CaseInsensitive) == 0;
    });
    project.pages[onto].texts.append(copy);
    return true;
}

}  // namespace Script
