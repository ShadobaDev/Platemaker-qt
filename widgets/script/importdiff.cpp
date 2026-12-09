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
const QString k_shared(QStringLiteral("=")), k_byText(QStringLiteral("t")), k_importOnly(QStringLiteral("i")),
    k_projectOnly(QStringLiteral("p"));

QList<int> pairPages(const Document& project, const Document& imported)
{
    const auto pageId = [](const Page& p) { return valueOf(p.meta, k_pageId).toLower(); };
    if (imported.pages.size() == 1 && pageId(imported.pages[0]).isEmpty())
        return {-1};   // no page separators: no page

    QSet<QString> ids, theirs;
    for (const Page& p : project.pages)
        ids.insert(pageId(p));
    for (const Page& p : imported.pages)
        theirs.insert(pageId(p));
    QStringList from, to;
    for (const Page& p : imported.pages)
        from << (ids.contains(pageId(p)) && !pageId(p).isEmpty() ? k_shared + pageId(p) : k_importOnly);
    for (const Page& p : project.pages)
        to << (theirs.contains(pageId(p)) && !pageId(p).isEmpty() ? k_shared + pageId(p) : k_projectOnly);

    QList<qsizetype> at = lcs(from, to);
    fillGaps(at, to.size(), [](qsizetype, qsizetype) { return true; });
    QList<int> out;
    for (const qsizetype j : at)
        out.append(int(j));
    return out;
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

//! @p what put on the project's page-box @p onto in the place rangeOf() gives the imported text-box, if it allows it.
bool land(Document& project, const Document& imported, int page, int text, const Text& what, int onto)
{
    const Range r = rangeOf(compareImport(project, imported), project, imported, page, text);
    if (r.first < 0 || onto < r.first || onto > r.last)
        return false;
    project.pages[onto].texts.insert(onto == r.after.page ? r.after.text + 1 : 0, what);
    return true;
}

}  // namespace

ImportComparison compareImport(const Document& project, const Document& imported)
{
    ImportComparison c;
    c.pages = pairPages(project, imported);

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
        const ElementId id = idOf(t);
        return id && other.contains(id) ? k_shared + idValue(id) : k_byText + t.text;
    };
    QStringList fromKeys, toKeys;
    for (const Address& a : from)
        fromKeys << key(textOf(imported, a), ids);
    for (const Address& a : to)
        toKeys << key(textOf(project, a), theirs);

    QList<qsizetype> at = lcs(fromKeys, toKeys);
    fillGaps(at, to.size(), [&](qsizetype i, qsizetype j) {
        const int pair = c.pages[from[i].page];
        return (pair < 0 || to[j].page == pair) && rewritten(textOf(imported, from[i]).text, textOf(project, to[j]).text);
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

std::pair<int, int> landing(const Document& project, const Document& imported, int page, int text)
{
    const Range r = rangeOf(compareImport(project, imported), project, imported, page, text);
    return {r.first, r.last};
}

bool take(Document& project, const Document& imported, int page, int text)
{
    const ImportComparison c = compareImport(project, imported);
    if (page < 0 || page >= c.texts.size() || text < 0 || text >= c.texts[page].size())
        return false;
    const ImportPair pair = c.texts[page][text];
    const Text&      mine = imported.pages[page].texts[text];
    if (pair.project.isNull()) {
        const Range r    = rangeOf(c, project, imported, page, text);
        const int   own  = c.pages[page];
        const int   onto = own >= r.first && own <= r.last ? own : r.first;
        return land(project, imported, page, text, mine, onto);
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
    int                          changed = 0;
    const QList<QList<Address>>  pairs   = compareImport(project, imported).project;
    for (int p = int(pairs.size()) - 1; p >= 0; --p)
        for (int t = int(pairs[p].size()) - 1; t >= 0; --t)
            if (pairs[p][t].isNull()) {
                project.pages[p].texts.removeAt(t);
                ++changed;
            }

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
    return changed + int(taken.size());
}

bool takeOnto(Document& project, const Document& imported, int page, int text, int onto)
{
    if (page < 0 || page >= imported.pages.size() || text < 0 || text >= imported.pages[page].texts.size())
        return false;
    return land(project, imported, page, text, imported.pages[page].texts[text], onto);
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
