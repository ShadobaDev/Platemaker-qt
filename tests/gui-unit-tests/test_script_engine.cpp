// The manuscript against the strip: what an arrow does to either side.

#include <gtest/gtest.h>

#include "composition.hpp"
#include "retext.hpp"
#include "stripdiff.hpp"

using namespace Script;

namespace {

StripWords words(qint64 id, const char* text, const char* page)
{
    return {ElementId(id), QString::fromUtf8(text), QString::fromUtf8(page)};
}

//! The texts of @p page's text-boxes, in order.
QStringList textsOf(const Document& d, int page)
{
    QStringList out;
    for (const Text& t : d.pages[page].texts)
        out << t.text;
    return out;
}

//! Three pages, and a fourth removed while a words still waits on it.
const Strip k_strip{
    {"file-1", "file-2", "file-3"},
    {words(0xa1, "Three days later.", "file-1"), words(0xa2, "We can't stay here.", "file-1"),
     words(0xa3, "Not after what they did.", "file-2"), words(0xa4, "Then go.", "file-2"),
     words(0xa5, "Run!", "file-3"), words(0xa6, "Kept out.", "file-3"), words(0xa7, "Waiting.", "file-gone")}};

//! A script with a text-box in every state against k_strip.
const QByteArray k_everyState = R"(#####
## page-id: file-1

+---+
+ id: a1

Three days later.

+---+
+ [[the script's own]]

Whispers.

+---+
+ id: a2

We can't stay here!

+---+
+ id: a3

Not after what they did.

#####
## page-id: FILE-2

+---+
+ id: 00a4

Then go.

+---+
+ id: a4

A copy.

+---+
+ id: b0

Cut.

#####
## page-id: file-3

+---+
+ id: a6
+ script: no

#####
## page-id: file-gone

+---+
+ id: a7

Waiting.
)";

constexpr unsigned k_inStep = 0;

//! Words lettered plain, with bold over [from, from + length) of @p body.
TextProperties boldOver(const QString& body, int from, int length)
{
    TextProperties t;
    t.body = body;
    TextRun r;
    r.from   = from;
    r.length = length;
    r.bold   = true;
    t.runs   = {r};
    return t;
}

//! What of @p t's text its runs cover, in order.
QStringList covered(const TextProperties& t)
{
    QStringList out;
    for (const TextRun& r : t.runs)
        out << t.body.mid(r.from, r.length);
    return out;
}

}  // namespace

/**
 * \brief → of a text into words with lettering: a run keeps its characters wherever the edit moves them, takes in
 *        what is typed inside it, loses what is deleted, and goes with its last character. The lettering of an
 *        author's balloon is never lost by a typo fixed in the script, and never spreads past where it was.
 */
TEST(ScriptEngine, ATextGivenToWordsKeepsItsLetteringWhereItsCharactersAre)
{
    const QString line = QStringLiteral("We can't stay here.");
    const auto    after = [&](int from, int length, const QString& body) {
        TextProperties t = boldOver(line, from, length);
        Script::retext(t, body);
        return t;
    };

    EXPECT_EQ(covered(after(9, 4, QStringLiteral("Now we can't stay here."))), QStringList{"stay"}) << "moved by an edit before it";
    EXPECT_EQ(covered(after(9, 4, QStringLiteral("We can't staay here."))), QStringList{"staay"}) << "typed inside it";
    EXPECT_EQ(covered(after(9, 4, QStringLiteral("We can't stays here."))), QStringList{"stay"}) << "typed at its edge";
    EXPECT_EQ(covered(after(14, 4, QStringLiteral("We can't stay her."))), QStringList{"her"}) << "shrunk by a deletion";
    EXPECT_TRUE(after(3, 6, QStringLiteral("We stay here.")).runs.isEmpty()) << "all of it deleted";
    EXPECT_TRUE(after(9, 4, QStringLiteral("Go.")).runs.isEmpty()) << "a text rewritten whole";

    const TextProperties same = after(9, 4, line);
    EXPECT_EQ(same, boldOver(line, 9, 4)) << "the same text changes nothing";

    TextProperties two = boldOver(QStringLiteral("Not after what they did."), 0, 3);
    TextRun        did;
    did.from   = 20;
    did.length = 3;
    did.italic = true;
    two.runs << did;
    Script::retext(two, QStringLiteral("Not after what you did!"));
    EXPECT_EQ(covered(two), (QStringList{"Not", "did"}));
    ASSERT_EQ(two.runs.size(), 2);
    EXPECT_TRUE(two.runs[1].italic.value_or(false)) << "each run keeps its own lettering";

    TextProperties whole = boldOver(QStringLiteral("Go now."), 0, 2);
    Script::retext(whole, QStringLiteral("Go"));
    EXPECT_TRUE(whole.runs.isEmpty());
    EXPECT_TRUE(whole.bold) << "a run left over the whole text is the words' own lettering (tidyRuns)";
}

/**
 * \brief Every text-box pairs by its id alone, and stands in the state that tells it from its words: in step, its text
 *        or its page differing, the script's own (no id, or one an earlier text-box has), gone, excluded, or waiting
 *        with a removed page. Words no text-box carries are the strip's alone.
 */
TEST(ScriptEngine, EachTextBoxStandsWhereItsIdPutsIt)
{
    const Comparison c = compare(read(k_everyState).document, k_strip);
    using B            = PageState::Binding;
    EXPECT_EQ(c.pages, (QList<PageState>{{B::Bound, 0}, {B::Bound, 1}, {B::Bound, 2}, {B::Waiting, -1}}))
        << "a page-id is compared as the reader compares it, case-insensitive";
    EXPECT_EQ(c.texts[0], (QList<TextState>{{k_inStep, 0}, {ScriptOnly, -1}, {TextDiffers, 1}, {PageDiffers, 2}}));
    EXPECT_EQ(c.texts[1], (QList<TextState>{{k_inStep, 3}, {ScriptOnly, -1}, {Gone, -1}}))
        << "00a4 is a4; the second a4 is the script's own";
    EXPECT_EQ(c.texts[2], (QList<TextState>{{Excluded, 5}}));
    EXPECT_EQ(c.texts[3], (QList<TextState>{{Waiting, 6}})) << "the page-box and its words wait on the same page";
    EXPECT_EQ(c.stripOnly, QList<int>{4});
}

/**
 * \brief ← makes a text-box what the strip says, or removes one with no words to say it; → asks the strip for the
 *        script's text and page; a strip-only words gets a text-box, or one keeping it out, in its page's page-box in
 *        reading order. An arrow with nothing to do changes nothing.
 */
TEST(ScriptEngine, AnArrowResolvesItsTextBoxInItsDirection)
{
    const Document script = read(k_everyState).document;

    Document d = script;
    EXPECT_TRUE(toScript(d, k_strip, 0, 2));
    EXPECT_EQ(d.pages[0].texts[2].text, QStringLiteral("We can't stay here."));
    EXPECT_EQ(compare(d, k_strip).texts[0][2], (TextState{k_inStep, 1}));

    d = script;
    EXPECT_TRUE(toScript(d, k_strip, 0, 3)) << "page differs: moved to its words' page";
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Three days later.", "Whispers.", "We can't stay here!"}));
    EXPECT_EQ(textsOf(d, 1), (QStringList{"Not after what they did.", "Then go.", "A copy.", "Cut."}))
        << "before a4, which comes after it";
    EXPECT_EQ(compare(d, k_strip).texts[1][0], (TextState{k_inStep, 2}));

    for (const auto& [page, text] : {std::pair{0, 1}, {1, 1}, {1, 2}, {2, 0}}) {
        d = script;
        EXPECT_TRUE(toScript(d, k_strip, page, text));
        EXPECT_EQ(d.pages[page].texts.size(), script.pages[page].texts.size() - 1)
            << page << "/" << text << ": the script's own, gone and excluded are removed";
    }
    d = script;
    EXPECT_TRUE(toScript(d, k_strip, 2, 0));
    EXPECT_EQ(compare(d, k_strip).stripOnly, (QList<int>{4, 5})) << "an exclusion removed: strip-only again";

    d = script;
    EXPECT_FALSE(toScript(d, k_strip, 0, 0)) << "in step";
    EXPECT_FALSE(toScript(d, k_strip, 3, 0)) << "waiting";
    EXPECT_FALSE(toScript(d, k_strip, 4, 0)) << "no such page-box";
    EXPECT_EQ(d, script);

    EXPECT_TRUE(addToScript(d, k_strip, 4));
    EXPECT_EQ(textsOf(d, 2), (QStringList{"Run!", ""})) << "before a6, which comes after it";
    EXPECT_EQ(idOf(d.pages[2].texts[0]), ElementId(0xa5));
    EXPECT_TRUE(compare(d, k_strip).stripOnly.isEmpty());
    EXPECT_FALSE(addToScript(d, k_strip, 4)) << "carried already";

    d = script;
    EXPECT_TRUE(keepOutOfScript(d, k_strip, 4));
    EXPECT_EQ(compare(d, k_strip).texts[2], (QList<TextState>{{Excluded, 4}, {Excluded, 5}}));
    EXPECT_EQ(write(d), write(read(write(d)).document)) << "an exclusion is written, and read back as one";

    const std::optional<StripChange> text = toStrip(script, k_strip, 0, 2);
    ASSERT_TRUE(text);
    EXPECT_EQ(text->words, ElementId(0xa2));
    EXPECT_EQ(text->text, QStringLiteral("We can't stay here!"));
    EXPECT_FALSE(text->page);

    const std::optional<StripChange> page = toStrip(script, k_strip, 0, 3);
    ASSERT_TRUE(page);
    EXPECT_EQ(page->words, ElementId(0xa3));
    EXPECT_FALSE(page->text);
    EXPECT_EQ(page->page, QStringLiteral("file-1")) << "its object re-anchored to the text-box's page";

    for (const auto& [p, t] : {std::pair{0, 0}, {0, 1}, {1, 2}, {2, 0}, {3, 0}})
        EXPECT_FALSE(toStrip(script, k_strip, p, t)) << p << "/" << t << ": nothing for the strip to take";
}

/**
 * \brief follow(): bound page-boxes in the strip's order, the free and the script's own kept after the one they
 *        followed, a free page-box lined up with a page of its stretch, an empty page-box for every page left, and
 *        text-boxes in reading order. A page added at the start of a script all bound is a new first page-box.
 */
TEST(ScriptEngine, TheScriptFollowsTheStripsPages)
{
    const Strip strip{{"file-new", "file-1", "file-x", "file-2", "file-y"},
                      {words(0xa3, "Not after.", "file-2"), words(0xa4, "Then go.", "file-2")}};
    Document d = read(R"(#####

A free page first.

#####
## page-id: file-2

+---+
+ id: a4

Then go.

+---+

Whispers.

+---+
+ id: a3

Not after.

#####

A free page after file-2.

#####
## page-id: file-1
)").document;

    follow(d, strip);
    using B = PageState::Binding;
    const Comparison c = compare(d, strip);
    EXPECT_EQ(c.pages,
              (QList<PageState>{{B::Tentative, 0}, {B::Bound, 1}, {B::Bound, 2}, {B::Bound, 3}, {B::Tentative, 4}}));
    EXPECT_EQ(valueOf(d.pages[2].meta, k_pageId), QStringLiteral("file-x")) << "an empty page-box for the page left";
    EXPECT_TRUE(d.pages[2].texts.isEmpty());
    EXPECT_EQ(textsOf(d, 4), QStringList{"A free page after file-2."}) << "it went with file-2";
    EXPECT_EQ(textsOf(d, 3), (QStringList{"Not after.", "Then go.", "Whispers."})) << "the script's own after a4";

    Document again = d;
    follow(again, strip);
    EXPECT_EQ(again, d) << "a script that follows the strip is left as it is";

    Document bound = read("#####\n## page-id: file-1\n\n#####\n## page-id: file-2\n").document;
    follow(bound, Strip{{"file-0", "file-1", "file-2"}, {}});
    ASSERT_EQ(bound.pages.size(), 3);
    EXPECT_EQ(valueOf(bound.pages[0].meta, k_pageId), QStringLiteral("file-0"));

    const Document  more  = read("#####\n\nMore script than art.\n\n#####\n## page-id: file-1\n").document;
    const Comparison spare = compare(more, Strip{{"file-1", "file-2"}, {}});
    EXPECT_EQ(spare.pages, (QList<PageState>{{B::Unplaced, -1}, {B::Bound, 0}}))
        << "a free page-box takes no page past the bound one after it";
}
