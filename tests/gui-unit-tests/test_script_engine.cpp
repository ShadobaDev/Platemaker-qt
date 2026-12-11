// The manuscript against the strip and against an imported file: what an arrow does to either side.

#include <gtest/gtest.h>

#include "composition.hpp"
#include "importdiff.hpp"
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

    // What is picked on the strip is marked on the text-boxes that stand for it.
    Strip lettered = k_strip;
    for (StripWords& w : lettered.words)
        w.object = QStringLiteral("on-") + w.page;   // one object per page
    const Comparison onObjects = compare(read(k_everyState).document, lettered);
    using At                   = QList<std::pair<int, int>>;
    EXPECT_EQ(pickedTexts(onObjects, lettered, {"on-file-1"}, {}), (At{{0, 0}, {0, 2}})) << "every words of an object";
    EXPECT_EQ(pickedTexts(onObjects, lettered, {"on-file-2"}, {}), (At{{0, 3}, {1, 0}}))
        << "a text-box on another page stands for its words still";
    EXPECT_EQ(pickedTexts(onObjects, lettered, {"on-file-1"}, ElementId(0xa2)), (At{{0, 2}}))
        << "words picked alone: only theirs";
    EXPECT_EQ(pickedTexts(onObjects, lettered, {"on-file-3"}, {}), (At{{2, 0}}))
        << "words kept out of the script have their text-box; the strip's own words have none";
}

/**
 * \brief The strip's words, as the script sees them: page by page, the objects waiting on a removed page last; on a
 *        page from the top, then from the left; in an object, along its balloon before its captions. A raster object
 *        has no words.
 */
TEST(ScriptEngine, TheStripsWordsAreReadPageByPageFromTheTop)
{
    using Platemaker::Models::StripOverlay;
    const auto object = [](const char* uid, const char* page, double x, double y) {
        StripOverlay o;
        o.uid            = uid;
        o.anchorInputUid = page;
        o.xFrac          = x;
        o.yFrac          = y;
        return o;
    };
    const auto oneWords = [](const char* text) {
        Composition c = textObject();
        c.words.first().text.body = QString::fromUtf8(text);
        return c;
    };
    // A balloon's own words, then a caption put before them in the list: the balloon's are read first.
    Composition balloon = withBalloon(textObject(), BalloonLook{});
    balloon.words.first().text.body = QStringLiteral("Said.");
    Words caption;
    caption.id        = ElementId::mint();
    caption.text.body = QStringLiteral("Captioned.");
    balloon.words.prepend(caption);

    const std::vector<StripOverlay> overlays{
        object("waits", "file-gone", 0.0, 0.0), object("low", "file-1", 0.1, 0.8), object("right", "file-1", 0.7, 0.2),
        object("left", "file-1", 0.2, 0.2),     object("second", "file-2", 0.0, 0.0), object("raster", "file-1", 0.0, 0.0)};
    const Composition::Map compositions{{"waits", oneWords("Waiting.")}, {"low", balloon},
                                        {"right", oneWords("Right.")},   {"left", oneWords("Left.")},
                                        {"second", oneWords("Page two.")}};

    QStringList read, objects;
    for (const StripWords& w : wordsOf({"file-1", "file-2"}, overlays, compositions)) {
        read << w.text + QLatin1Char('@') + w.page;
        objects << w.object;
    }
    EXPECT_EQ(read, (QStringList{"Left.@file-1", "Right.@file-1", "Said.@file-1", "Captioned.@file-1",
                                 "Page two.@file-2", "Waiting.@file-gone"}));
    EXPECT_EQ(objects, (QStringList{"left", "right", "low", "low", "second", "waits"}));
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

    // All, each way: the arrows above, every one that has something to do.
    const QList<StripChange> given = allToStrip(script, k_strip);
    ASSERT_EQ(given.size(), 2);
    EXPECT_EQ(given[0].words, ElementId(0xa2));
    EXPECT_EQ(given[1].words, ElementId(0xa3));

    d = script;
    EXPECT_EQ(allToScript(d, k_strip), 6) << "a text, a page, two of the script's own, one gone, one strip-only";
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Three days later.", "We can't stay here."}));
    EXPECT_EQ(textsOf(d, 1), (QStringList{"Not after what they did.", "Then go."}));
    EXPECT_EQ(textsOf(d, 2), (QStringList{"Run!", ""}));
    const Comparison all = compare(d, k_strip);
    EXPECT_TRUE(all.stripOnly.isEmpty());
    for (const QList<TextState>& page : all.texts)
        for (const TextState& t : page)
            EXPECT_EQ(t.flags & ~(Excluded | Waiting), k_inStep) << "only the excluded and the waiting are left";
    EXPECT_EQ(allToScript(d, k_strip), 0) << "nothing left";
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

/**
 * \brief labelled(): the chapter's name and each page-box's page number and file, for a reader of the file: replaced
 *        where they stand, first where they are new, gone from a page-box with no page.
 */
TEST(ScriptEngine, AFileTellsItsReaderEachPagesNumberAndFile)
{
    const Strip    strip{{"file-1", "file-2"}, {}};
    const Document d = labelled(read(R"(# chapter: Old name
# [[the author's]]

#####

A free page lined up with page 1.

#####
## page-id: file-2
## page: 7
## page: 8

#####
## page: 9
## file: old.png

Free, after the last page.
)").document,
                                strip, QStringLiteral("The Bridge"), {QStringLiteral("p1.png"), QStringLiteral("p2.png")});

    EXPECT_EQ(d.chapter, (Entries{{Entry::Kind::Pair, "chapter", "The Bridge"}, {Entry::Kind::Comment, {}, "the author's"}}))
        << "replaced where it stood";
    EXPECT_EQ(d.pages[0].meta, (Entries{{Entry::Kind::Pair, "page", "1"}, {Entry::Kind::Pair, "file", "p1.png"}}))
        << "a free page-box lined up with page 1";
    EXPECT_EQ(d.pages[1].meta, (Entries{{Entry::Kind::Pair, "page-id", "file-2"},
                                        {Entry::Kind::Pair, "page", "2"},
                                        {Entry::Kind::Pair, "file", "p2.png"}}))
        << "the number replaced, its second copy gone, the file right after it";
    EXPECT_TRUE(d.pages[2].meta.isEmpty()) << "no page for it: no number, no file";
    EXPECT_EQ(compare(d, strip).pages, compare(read(write(d)).document, strip).pages) << "labels bind nothing";
}

/**
 * \brief An import's text-boxes pair with the project's by a shared id, then by an equal text, then in order between
 *        those pairs within their page's pair when one is the other rewritten (half their words shared); ← gives a pair its text, moves it to its page, or lands one the
 *        project lacks between its neighbours' pairs. Without page separators the import pairs across every page.
 */
TEST(ScriptEngine, AnImportPairsByIdThenTextThenOrder)
{
    const Document project = read("#####\n## page-id: a\n\n"
                                  "+---+\n+ id: 1\n\nHello.\n\n+---+\n\nWhispers.\n\n+---+\n+ id: 2\n\nBye.\n\n"
                                  "#####\n## page-id: b\n\n"
                                  "+---+\n+ id: 3\n\nGo.\n\n+---+\n\nOnly here.\n")
                                 .document;
    const Document imported = read("#####\n## page-id: a\n\n"
                                   "+---+\n+ id: 1\n\nHello!\n\n+---+\n\nWhispers.\n\n+---+\n\nNew line.\n\n"
                                   "#####\n## page-id: B\n\n"
                                   "+---+\n+ id: 2\n\nBye!\n\n+---+\n+ id: 3\n\nGo.\n")
                                  .document;

    const ImportComparison c = compareImport(project, imported);
    EXPECT_EQ(c.pages, (QList<int>{0, 1}));
    EXPECT_EQ(c.texts[0], (QList<ImportPair>{{{0, 0}, true, false}, {{0, 1}, false, false}, {}}))
        << "by id, its text differing; by text; nothing between two pairs to pair in order";
    EXPECT_EQ(c.texts[1], (QList<ImportPair>{{{0, 2}, true, true}, {{1, 0}, false, false}}))
        << "by id, on another page and with another text: not New line., which stands where Bye. was";
    EXPECT_TRUE(c.project[1][1].isNull()) << "only the project has it";

    Document d = project;
    EXPECT_TRUE(take(d, imported, 0, 0));
    EXPECT_EQ(d.pages[0].texts[0].text, QStringLiteral("Hello!"));
    EXPECT_FALSE(take(d, imported, 0, 1)) << "in step";

    EXPECT_TRUE(take(d, imported, 1, 0)) << "moved to its page, before Go., which comes after it";
    EXPECT_EQ(textsOf(d, 1), (QStringList{"Bye!", "Go.", "Only here."}));
    EXPECT_EQ(compareImport(d, imported).texts[1][0], (ImportPair{{1, 0}, false, false}));

    EXPECT_TRUE(take(d, imported, 0, 2)) << "landed after the pair of the one before it";
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Hello!", "Whispers.", "New line."}));
    EXPECT_EQ(compareImport(d, imported).texts[0][2], (ImportPair{{0, 2}, false, false}));

    d = project;
    EXPECT_EQ(takeAll(d, imported), 4) << "Only here. removed; Hello!, Bye! (text and page) and New line. taken";
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Hello!", "Whispers.", "New line."}));
    EXPECT_EQ(textsOf(d, 1), (QStringList{"Bye!", "Go."}));
    EXPECT_EQ(idOf(d.pages[1].texts[0]), ElementId(2)) << "the project's text-box kept, its id with it";
    EXPECT_EQ(takeAll(d, imported), 0) << "nothing left to take";

    const Document before = read("#####\n## page-id: a\n\n+---+\n+ id: 1\n\nX.\n\n+---+\n+ id: 2\n\nY.\n\n"
                                 "#####\n## page-id: b\n")
                                .document;
    const Document after  = read("#####\n## page-id: a\n\n"
                                 "#####\n## page-id: b\n\n+---+\n+ id: 1\n\nX.\n\n+---+\n+ id: 2\n\nY.\n")
                               .document;
    d = before;
    EXPECT_EQ(takeAll(d, after), 2);
    EXPECT_EQ(textsOf(d, 1), (QStringList{"X.", "Y."}))
        << "X. may move only once Y., after it, stands on page b: a second pass";

    const Document mine  = read("#####\n## page-id: a\n\n+---+\n+ id: 1\n\nHello.\n\n+---+\n\nBye.\n").document;
    const Document theirs = read("#####\n## page-id: a\n\n+---+\n+ id: 1\n\nHello.\n\n+---+\n\nBye now.\n").document;
    EXPECT_EQ(compareImport(mine, theirs).texts[0][1], (ImportPair{{0, 1}, true, false}))
        << "in order, after a pair: rewritten, one of its two words in the other";
    const Document other    = read("#####\n## page-id: a\n\n+---+\n+ id: 1\n\nHello.\n\n+---+\n\nCiao.\n").document;
    const ImportComparison replaced = compareImport(mine, other);
    EXPECT_TRUE(replaced.texts[0][1].project.isNull()) << "replaced, no word shared: only the file has Ciao.";
    EXPECT_TRUE(replaced.project[0][1].isNull()) << "and only the project has Bye.";

    const Document stay  = read("#####\n## page-id: a\n\n+---+\n+ id: 1\n\nHello.\n\n+---+\n\nStay.\n\n"
                                "#####\n## page-id: b\n")
                              .document;
    const Document leave = read("#####\n## page-id: a\n\n+---+\n+ id: 1\n\nHello.\n\n"
                                "#####\n## page-id: b\n\n+---+\n\nLeave.\n")
                               .document;
    EXPECT_TRUE(compareImport(stay, leave).texts[1][0].project.isNull()) << "in order only within its page's pair";
    d = stay;
    EXPECT_TRUE(take(d, leave, 1, 0));
    EXPECT_EQ(textsOf(d, 1), QStringList{"Leave."}) << "on its page's pair, the order allowing it";

    const Document pages = read("#####\n\n+---+\n\nOne.\n\n#####\n\n+---+\n\nTwo.\n").document;
    const Document plain = read("One!\n\n+---+\n\nTwo!\n").document;
    const ImportComparison across = compareImport(pages, plain);
    EXPECT_EQ(across.pages, QList<int>{-1}) << "no page separators: no page";
    EXPECT_EQ(across.texts[0], (QList<ImportPair>{{{0, 0}, true, false}, {{1, 0}, true, false}}))
        << "paired in order across the pages";
}

/**
 * \brief The author's case: an import of six texts without pages into a script of five empty pages. Two go to page
 *        1, two to page 2, one to page 5; the sixth can then go only to page 5, never back to page 2. A copy goes
 *        anywhere, without the id that would bind it to words.
 */
TEST(ScriptEngine, AnImportedTextLandsOnlyWhereItsOrderAllows)
{
    Document project;
    for (int p = 1; p <= 5; ++p) {
        Page page;
        page.meta.append({Entry::Kind::Pair, QString(k_pageId), QStringLiteral("file-%1").arg(p)});
        project.pages.append(page);
    }
    const Document imported =
        read("One.\n\n+---+\n\nTwo.\n\n+---+\n\nThree.\n\n+---+\n\nFour.\n\n+---+\n\nFive.\n\n+---+\n+ id: 6\n\nSix.\n")
            .document;

    EXPECT_EQ(landing(project, imported, 0, 0), std::pair(0, 4));
    Document d = project;
    EXPECT_TRUE(take(d, imported, 0, 0)) << "with nothing before it, on the first page";
    EXPECT_EQ(textsOf(d, 0), QStringList{"One."});

    d = project;
    EXPECT_TRUE(takeOnto(d, imported, 0, 2, 1));
    EXPECT_EQ(landing(d, imported, 0, 0), std::pair(0, 1)) << "before Three.'s page";
    EXPECT_FALSE(takeOnto(d, imported, 0, 0, 2));
    EXPECT_FALSE(landing(d, imported, 0, 2).first >= 0) << "Three. has a pair";

    d = project;
    for (const auto& [text, onto] : {std::pair{0, 0}, {1, 0}, {2, 1}, {3, 1}, {4, 4}})
        EXPECT_TRUE(takeOnto(d, imported, 0, text, onto)) << text;
    EXPECT_EQ(textsOf(d, 0), (QStringList{"One.", "Two."}));
    EXPECT_EQ(textsOf(d, 1), (QStringList{"Three.", "Four."}));
    EXPECT_EQ(landing(d, imported, 0, 5), std::pair(4, 4));
    EXPECT_FALSE(takeOnto(d, imported, 0, 5, 1)) << "never back to page 2";
    EXPECT_TRUE(takeOnto(d, imported, 0, 5, 4));
    EXPECT_EQ(textsOf(d, 4), (QStringList{"Five.", "Six."}));
    EXPECT_EQ(idOf(d.pages[4].texts[1]), ElementId(6)) << "taken with its metadata";

    EXPECT_TRUE(copyOnto(d, imported, 0, 5, 1));
    EXPECT_EQ(textsOf(d, 1), (QStringList{"Three.", "Four.", "Six."}));
    EXPECT_FALSE(idOf(d.pages[1].texts[2])) << "a copy binds to no words";
}
