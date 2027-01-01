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
const QByteArray k_everyState = R"(<script>
  <page id="file-1">
    <text id="a1">Three days later.</text>
    <text><note>the script's own</note>Whispers.</text>
    <text id="a2">We can't stay here!</text>
    <text id="a3">Not after what they did.</text>
  </page>
  <page id="FILE-2">
    <text id="00a4">Then go.</text>
    <text id="a4">A copy.</text>
    <text id="b0">Cut.</text>
  </page>
  <page id="file-3">
    <text kept-out="yes" id="a6"></text>
  </page>
  <page id="file-gone">
    <text id="a7">Waiting.</text>
  </page>
</script>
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

    // An emoji is two UTF-16 units: a run over it keeps it whole when it changes, and one beside it stays put.
    const QString smile = QStringLiteral("Go 😀 now.");
    TextProperties over = boldOver(smile, 3, 2);
    Script::retext(over, QStringLiteral("Go 😃 now."));
    EXPECT_EQ(covered(over), QStringList{"😃"}) << "the emoji changed, whole";
    TextProperties second = boldOver(smile, 3, 2);
    Script::retext(second, QStringLiteral("Go 🈀 now."));   // its second unit shared with 😀, not its first
    EXPECT_EQ(covered(second), QStringList{"🈀"});
    TextProperties beside = boldOver(smile, 6, 3);
    Script::retext(beside, QStringLiteral("Go 😃 now."));
    EXPECT_EQ(covered(beside), QStringList{"now"});
    TextProperties han = boldOver(QStringLiteral("你好世界"), 2, 2);
    Script::retext(han, QStringLiteral("你们好世界"));
    EXPECT_EQ(covered(han), QStringList{"世界"}) << "moved by a character typed before it";

    TextProperties whole = boldOver(QStringLiteral("Go now."), 0, 2);
    Script::retext(whole, QStringLiteral("Go"));
    EXPECT_TRUE(whole.runs.isEmpty());
    EXPECT_TRUE(whole.bold) << "a run left over the whole text is the words' own lettering (tidyRuns)";
}

/**
 * \brief A text that differs shows the words the other side does not say, whole, neighbours as one span; a text the
 *        same, or only spaced otherwise, shows none.
 */
TEST(ScriptEngine, WhatATextSaysOtherwiseIsMarkedWordByWord)
{
    using Spans = QList<std::pair<qsizetype, qsizetype>>;
    const QString line = QStringLiteral("We can't stay here.");
    EXPECT_EQ(Script::changedWords(line, line), Spans{});
    EXPECT_EQ(Script::changedWords(line, QStringLiteral("We  can't\nstay here.")), Spans{}) << "spacing is no word";
    EXPECT_EQ(Script::changedWords(line, QStringLiteral("We can't stay there.")), (Spans{{14, 5}})) << "a word whole";
    EXPECT_EQ(Script::changedWords(line, QStringLiteral("We can stay there.")), (Spans{{3, 5}, {14, 5}}));
    EXPECT_EQ(Script::changedWords(QStringLiteral("We must not stay here."), line), (Spans{{3, 8}}))
        << "two words together: one span, the space between them with them";
    EXPECT_EQ(Script::changedWords(QString(), line), Spans{});
    EXPECT_EQ(Script::changedWords(line, QString()), (Spans{{0, 19}}));
    EXPECT_EQ(Script::changedWords(QStringLiteral("We 😃 here."), QStringLiteral("We 😀 here.")), (Spans{{3, 2}}))
        << "an emoji is a word of two UTF-16 units, marked whole";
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
 * \brief → makes a text-box what the strip says, or removes one with no words to say it; ← asks the strip for the
 *        script's text and page, or for a balloon on its page-box's page when it has no words and that page-box is
 *        bound; a strip-only words gets a text-box (→), or one keeping it out (←), in its page's page-box in reading
 *        order. An arrow with nothing to do changes nothing.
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

    // A text-box with no words: a balloon on its page-box's page, made by the window; its words' id then written in.
    EXPECT_EQ(balloonPage(script, k_strip, 0, 1), QStringLiteral("file-1")) << "the script's own";
    EXPECT_EQ(balloonPage(script, k_strip, 1, 1), QStringLiteral("file-2")) << "a copy of another's id";
    EXPECT_EQ(balloonPage(script, k_strip, 1, 2), QStringLiteral("file-2")) << "gone";
    for (const auto& [p, t] : {std::pair{0, 0}, {0, 2}, {2, 0}, {3, 0}, {4, 0}})
        EXPECT_FALSE(balloonPage(script, k_strip, p, t)) << p << "/" << t << ": words, excluded, waiting, or none";
    const Document free = read(R"(<script>
  <page id="file-1">
    <text>Bound.</text>
    <text kept-out="yes" id="c1"></text>
  </page>
  <page>
    <text>Free.</text>
  </page>
</script>
)").document;
    ASSERT_EQ(compare(free, k_strip).pages[1].binding, PageState::Binding::Tentative);
    EXPECT_EQ(balloonPage(free, k_strip, 0, 0), QStringLiteral("file-1"));
    EXPECT_FALSE(balloonPage(free, k_strip, 1, 0)) << "a free page-box waits for its page";
    EXPECT_FALSE(balloonPage(free, k_strip, 0, 1)) << "kept out, its words gone: nothing to say";

    Strip made = k_strip;
    made.words << words(0xb1, "Whispers.", "file-1") << words(0xb2, "A copy.", "file-2");
    d = script;
    setId(d, 0, 1, ElementId(0xb1));
    setId(d, 1, 1, ElementId(0xb2));
    EXPECT_EQ(compare(d, made).texts[0][1], (TextState{k_inStep, 7})) << "bound to its balloon's words at once";
    EXPECT_EQ(compare(d, made).texts[1][1], (TextState{k_inStep, 8}));
    EXPECT_EQ(d.pages[1].texts[1].meta.size(), script.pages[1].texts[1].meta.size()) << "an id replaced, not added";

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
    Document d = read(R"(<script>
  <page>
    <text>A free page first.</text>
  </page>
  <page id="file-2">
    <text id="a4">Then go.</text>
    <text>Whispers.</text>
    <text id="a3">Not after.</text>
  </page>
  <page>
    <text>A free page after file-2.</text>
  </page>
  <page id="file-1"/>
</script>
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

    Document bound = read(R"(<script><page id="file-1"/><page id="file-2"/></script>)").document;
    follow(bound, Strip{{"file-0", "file-1", "file-2"}, {}});
    ASSERT_EQ(bound.pages.size(), 3);
    EXPECT_EQ(valueOf(bound.pages[0].meta, k_pageId), QStringLiteral("file-0"));

    // Whoever shows the script is told how tall the pages are; it is no part of it.
    const Document told = bound;
    follow(bound, Strip{{"file-0", "file-1", "file-2"}, {}, {6.4, std::nullopt, 4.8}});
    EXPECT_EQ(bound.pages[0].drawn, 6.4);
    EXPECT_FALSE(bound.pages[1].drawn) << "its picture cannot be read";
    EXPECT_EQ(bound.pages[2].drawn, 4.8);
    EXPECT_EQ(bound, told);
    EXPECT_EQ(write(bound), write(told));
    follow(bound, Strip{{"file-0", "file-1"}, {}, {6.4, 5}});
    EXPECT_FALSE(bound.pages[2].drawn) << "it is not on the strip any more";
    follow(bound, Strip{{"file-0", "file-1"}, {}});
    EXPECT_FALSE(bound.pages[0].drawn) << "nobody said";

    const Document  more  = read(R"(<script><page><text>More script than art.</text></page><page id="file-1"/></script>)").document;
    const Comparison spare = compare(more, Strip{{"file-1", "file-2"}, {}});
    EXPECT_EQ(spare.pages, (QList<PageState>{{B::Unplaced, -1}, {B::Bound, 0}}))
        << "a free page-box takes no page past the bound one after it";
}

/**
 * \brief A free page-box lined up with a strip page is a hint: nothing in it is compared, and → on that page's words
 *        makes the page its own bound page-box. Only the author binds a free page-box, to a page with no page-box
 *        or an empty one, from either side; it then takes that empty page-box's place.
 */
TEST(ScriptEngine, AFreePageBoxIsBoundOnlyByTheAuthor)
{
    const Document script = read(R"(<script>
  <page id="file-1"/>
  <page>
    <text id="a3">Not after what they did.</text>
  </page>
  <page id="file-3"/>
</script>
)").document;
    using B = PageState::Binding;
    const Comparison c = compare(script, k_strip);
    ASSERT_EQ(c.pages, (QList<PageState>{{B::Bound, 0}, {B::Tentative, 1}, {B::Bound, 2}}));
    EXPECT_EQ(c.texts[1][0].flags, unsigned(Waiting)) << "lined up with file-2, not compared with it";

    Document d = script;
    EXPECT_TRUE(addToScript(d, k_strip, 3)) << "Then go., on file-2";
    ASSERT_EQ(d.pages.size(), 4);
    EXPECT_EQ(valueOf(d.pages[2].meta, k_pageId), QStringLiteral("file-2")) << "a page-box of its own, in its place";
    EXPECT_EQ(textsOf(d, 2), QStringList{"Then go."});
    EXPECT_EQ(compare(d, k_strip).pages[1].binding, B::Unplaced) << "the free one left free";

    EXPECT_EQ(pagesToBind(script, k_strip, 1), (QList<int>{1, 0, 2})) << "the page it lines up with first; empty ones";
    EXPECT_TRUE(pagesToBind(script, k_strip, 0).isEmpty()) << "a bound page-box";
    EXPECT_EQ(boxesToBind(script, k_strip, 0), QList<int>{1}) << "from the page's side";
    EXPECT_EQ(boxesToBind(d, k_strip, 1), QList<int>{}) << "a page whose page-box has text takes none";

    d = script;
    EXPECT_FALSE(bind(d, k_strip, 0, 1));
    EXPECT_TRUE(bind(d, k_strip, 1, 0));
    EXPECT_EQ(compare(d, k_strip).pages, (QList<PageState>{{B::Bound, 0}, {B::Bound, 2}}))
        << "in the empty page-box's place";
    EXPECT_EQ(compare(d, k_strip).texts[0][0].flags, unsigned(PageDiffers)) << "now compared: its words are on file-2";
}

/**
 * \brief labelled(): the chapter's name and each page-box's page number and file, for a reader of the file: replaced
 *        where they stand, first where they are new, gone from a page-box with no page.
 */
TEST(ScriptEngine, AFileTellsItsReaderEachPagesNumberAndFile)
{
    const Strip    strip{{"file-1", "file-2"}, {}};
    const Document d = labelled(read(R"(<script chapter="Old name">
  <note>the author's</note>
  <page number="1" file="p1.png">
    <text>A free page lined up with page 1.</text>
  </page>
  <page number="7" id="file-2"/>
  <page number="9" file="old.png">
    <text>Free, after the last page.</text>
  </page>
</script>
)").document,
                                strip, QStringLiteral("The Bridge"), {QStringLiteral("p1.png"), QStringLiteral("p2.png")});

    EXPECT_EQ(d.chapter, (Entries{{Entry::Kind::Pair, "chapter", "The Bridge"}, {Entry::Kind::Comment, {}, "the author's"}}))
        << "replaced where it stood";
    EXPECT_TRUE(d.pages[0].meta.isEmpty()) << "lined up with page 1, a hint: no page chosen, none written";
    EXPECT_EQ(d.pages[1].meta, (Entries{{Entry::Kind::Pair, "number", "2"},
                                        {Entry::Kind::Pair, "file", "p2.png"},
                                        {Entry::Kind::Pair, "id", "file-2"}}))
        << "the number replaced, the file right after it";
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
    const Document project = read(R"(<script><page id="a"><text id="1">Hello.</text><text>Whispers.</text><text id="2">Bye.</text></page><page id="b"><text id="3">Go.</text><text>Only here.</text></page></script>)")
                                 .document;
    const Document imported = read(R"(<script><page id="a"><text id="1">Hello!</text><text>Whispers.</text><text>New line.</text></page><page id="B"><text id="2">Bye!</text><text id="3">Go.</text></page></script>)")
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
    EXPECT_EQ(takeAll(d, imported), 3) << "Hello!, Bye! (text and page) and New line. taken";
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Hello!", "Whispers.", "New line."}));
    EXPECT_EQ(textsOf(d, 1), (QStringList{"Bye!", "Go.", "Only here."})) << "only the project has it: it stays";
    EXPECT_EQ(idOf(d.pages[1].texts[0]), ElementId(2)) << "the project's text-box kept, its id with it";
    EXPECT_EQ(takeAll(d, imported), 0) << "nothing left to take";

    const Document before = read(R"(<script><page id="a"><text id="1">X.</text><text id="2">Y.</text></page><page id="b"/></script>)")
                                .document;
    const Document after  = read(R"(<script><page id="a"/><page id="b"><text id="1">X.</text><text id="2">Y.</text></page></script>)")
                               .document;
    d = before;
    EXPECT_EQ(takeAll(d, after), 2);
    EXPECT_EQ(textsOf(d, 1), (QStringList{"X.", "Y."}))
        << "X. may move only once Y., after it, stands on page b: a second pass";

    const Document mine  = read(R"(<script><page id="a"><text id="1">Hello.</text><text>Bye.</text></page></script>)").document;
    const Document theirs = read(R"(<script><page id="a"><text id="1">Hello.</text><text>Bye now.</text></page></script>)").document;
    EXPECT_EQ(compareImport(mine, theirs).texts[0][1], (ImportPair{{0, 1}, true, false}))
        << "in order, after a pair: rewritten, one of its two words in the other";
    const Document other    = read(R"(<script><page id="a"><text id="1">Hello.</text><text>Ciao.</text></page></script>)").document;
    const ImportComparison replaced = compareImport(mine, other);
    EXPECT_TRUE(replaced.texts[0][1].project.isNull()) << "replaced, no word shared: only the file has Ciao.";
    EXPECT_TRUE(replaced.project[0][1].isNull()) << "and only the project has Bye.";

    const Document stay  = read(R"(<script><page id="a"><text id="1">Hello.</text><text>Stay.</text></page><page id="b"/></script>)")
                              .document;
    const Document leave = read(R"(<script><page id="a"><text id="1">Hello.</text></page><page id="b"><text>Leave.</text></page></script>)")
                               .document;
    EXPECT_TRUE(compareImport(stay, leave).texts[1][0].project.isNull()) << "in order only within its page's pair";
    d = stay;
    EXPECT_TRUE(take(d, leave, 1, 0));
    EXPECT_EQ(textsOf(d, 1), QStringList{"Leave."}) << "on its page's pair, the order allowing it";

    const Document brought = read(R"(<script><page id="a"><text id="1">Hello.</text><text>Brought.</text></page></script>)").document;
    EXPECT_EQ(landsAt(stay, brought, 0, 1), (Address{0, 2})) << "past the script's own text alone there";
    EXPECT_TRUE(landsAt(stay, brought, 0, 0).isNull()) << "Hello. has a pair";
    d = stay;
    EXPECT_TRUE(take(d, brought, 0, 1));
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Hello.", "Stay.", "Brought."}));
    d = stay;
    EXPECT_TRUE(takeOnto(d, brought, 0, 1, 0, 1));
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Hello.", "Brought.", "Stay."})) << "dropped where it was let go";
    d = stay;
    EXPECT_TRUE(takeOnto(d, brought, 0, 1, 0, 0));
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Hello.", "Brought.", "Stay."})) << "no higher than after Hello.'s pair";
    d = stay;
    EXPECT_TRUE(takeOnto(d, brought, 0, 1, 0, 9));
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Hello.", "Stay.", "Brought."})) << "no lower than the page-box's end";
    const Document between = read(R"(<script><page id="a"><text id="1">Hello.</text><text>Stay.</text><text id="7">Last.</text></page></script>)")
                                 .document;
    const Document around  = read(R"(<script><page id="a"><text id="1">Hello.</text><text>Brought.</text><text id="7">Last.</text></page></script>)")
                                .document;
    d = between;
    EXPECT_TRUE(takeOnto(d, around, 0, 1, 0, 3));
    EXPECT_EQ(textsOf(d, 0), (QStringList{"Hello.", "Stay.", "Brought.", "Last."})) << "no lower than Last.'s pair";

    const Document pages = read("<script><page><text>One.</text></page><page><text>Two.</text></page></script>").document;
    const Document plain = read("<script><page><text>One!</text><text>Two!</text></page></script>").document;
    const ImportComparison across = compareImport(pages, plain);
    EXPECT_EQ(across.pages, QList<int>{-1}) << "no page separators: no page";
    EXPECT_EQ(across.texts[0], (QList<ImportPair>{{{0, 0}, true, false}, {{1, 0}, true, false}}))
        << "paired in order across the pages";
}

/**
 * \brief The author's chapter case: the next chapter's script, its pages without `page-id`, pairs with no page by
 *        order. Its page-boxes are placed whole, at the end, in order, and then pair by their texts: with the
 *        page-box holding most of them, unless another file page-box has as many there.
 */
TEST(ScriptEngine, AFilesPageBoxIsPlacedWholeAndPairsByItsTexts)
{
    const Document project  = read(R"(<script><page id="a"><text>A1.</text></page><page id="b"><text>B1.</text></page></script>)")
                                 .document;
    const Document imported = read(R"(<script><page><text>C1.</text><text>C2.</text><text>C3.</text></page><page id="elsewhere"><text>D1.</text></page></script>)")
                                  .document;
    EXPECT_EQ(compareImport(project, imported).pages, (QList<int>{-1, -1})) << "never by order";
    EXPECT_EQ(pageRows(project, imported), (QList<PageRow>{{0, -1}, {1, -1}, {-1, 0}, {-1, 1}}))
        << "laid out where they land: at the end";

    Document merged = project;
    EXPECT_FALSE(take(merged, imported, 0, 0)) << "no ← of its own: its page-box is placed whole";
    EXPECT_TRUE(takeOnto(merged, imported, 0, 1, 1)) << "dragged onto a page-box: the two merge";
    EXPECT_EQ(textsOf(merged, 1), (QStringList{"B1.", "C2."}));
    const ImportComparison joined = compareImport(merged, imported);
    EXPECT_EQ(joined.pages, (QList<int>{1, -1})) << "paired by the text they share";
    EXPECT_TRUE(take(merged, imported, 0, 2)) << "the rest then has its ←";
    EXPECT_EQ(textsOf(merged, 1), (QStringList{"B1.", "C2.", "C3."}));

    EXPECT_EQ(pageLandsAt(project, imported, 0), 2) << "none has a pair: at the end";
    EXPECT_EQ(pageLandsAt(merged, imported, 1), 2) << "after the pair of the one before it";
    EXPECT_EQ(pageLandsAt(merged, imported, 0), -1) << "paired: nothing to place";

    Document d = project;
    EXPECT_TRUE(takePage(d, imported, 0)) << "none before it has a pair: at the end";
    EXPECT_TRUE(takePage(d, imported, 1)) << "after the pair of the one before it";
    EXPECT_EQ(textsOf(d, 2), (QStringList{"C1.", "C2.", "C3."}));
    EXPECT_EQ(textsOf(d, 3), QStringList{"D1."});
    EXPECT_TRUE(valueOf(d.pages[3].meta, k_pageId).isEmpty()) << "taken free";
    EXPECT_EQ(compareImport(d, imported).pages, (QList<int>{2, 3})) << "paired by their texts";
    EXPECT_FALSE(takePage(d, imported, 0)) << "never twice";
    EXPECT_EQ(pageRows(d, imported), (QList<PageRow>{{0, -1}, {1, -1}, {2, 0}, {3, 1}}));

    Document moved = d;
    moved.pages[3].texts.prepend(moved.pages[2].texts.takeLast());   // the file's order kept: it still pairs
    const ImportComparison most = compareImport(moved, imported);
    EXPECT_EQ(most.pages, (QList<int>{2, 3})) << "two of three texts still on page-box 3";
    EXPECT_TRUE(most.texts[0][2].pageDiffers) << "the one moved: on another page";

    Document front = project;
    EXPECT_TRUE(takePage(front, imported, 0, 0));
    EXPECT_EQ(textsOf(front, 0), (QStringList{"C1.", "C2.", "C3."})) << "dragged before the first page-box";
    EXPECT_TRUE(takePage(front, imported, 1));
    EXPECT_EQ(textsOf(front, 1), QStringList{"D1."}) << "right after its previous one's pair, not at the end";

    // A file's page-box before its first pair lands before that pair, after the project's page-boxes alone there.
    const Document later = read(R"(<script><page><text>E1.</text></page><page id="b"><text>B1.</text></page></script>)").document;
    EXPECT_EQ(pageRows(project, later), (QList<PageRow>{{0, -1}, {-1, 0}, {1, 1}}));
    Document next = project;
    EXPECT_TRUE(takePage(next, later, 0));
    EXPECT_EQ(textsOf(next, 1), QStringList{"E1."}) << "before the pair of the one after it";
    // Then, after a pair: right after it, before the project's page-boxes alone; a pair out of order is two rows.
    const Document three = read(R"(<script><page id="a"/><page id="b"/><page id="c"><text>C.</text></page></script>)").document;
    EXPECT_EQ(pageRows(three, read(R"(<script><page id="b"/><page><text>New.</text></page></script>)").document),
              (QList<PageRow>{{0, -1}, {1, 0}, {-1, 1}, {2, -1}}));
    EXPECT_EQ(pageRows(project, read(R"(<script><page id="b"/><page id="a"/></script>)").document),
              (QList<PageRow>{{0, -1}, {1, 0}, {-1, 1}}));
    EXPECT_EQ(pageRows(project, read("<script><page><text>One.</text></page></script>").document), (QList<PageRow>{{0, -1}, {1, -1}}))
        << "a file with no pages: the project's alone";
    EXPECT_TRUE(noPages(read("<script><page><text>One.</text></page></script>").document));
    EXPECT_EQ(pageRows(project, read(R"(<script><page id="zz"/></script>)").document), (QList<PageRow>{{0, -1}, {1, -1}, {-1, 0}}))
        << "one page-box with a page-id is a page";
    EXPECT_FALSE(noPages(read(R"(<script><page id="zz"/></script>)").document));

    const Document shared = read(R"(<script><page id="a"><text>C1.</text><text>D1.</text></page></script>)").document;
    EXPECT_EQ(compareImport(shared, imported).pages, (QList<int>{-1, -1}))
        << "two file page-boxes with as many texts on one page-box: neither pairs";
    const Document split = read(R"(<script><page id="a"><text>C1.</text></page><page id="b"><text>C2.</text></page></script>)").document;
    const Document halves = read(R"(<script><page><text>C1.</text><text>C2.</text></page><page id="zz"/></script>)").document;
    EXPECT_EQ(compareImport(split, halves).pages, (QList<int>{-1, -1})) << "as many texts on two page-boxes: no pair";
    const Document holds = read(R"(<script><page id="a"><text>X.</text><text>Y.</text></page></script>)").document;
    const Document byId  = read(R"(<script><page id="a"><text>X.</text></page><page><text>Y.</text></page></script>)").document;
    EXPECT_EQ(compareImport(holds, byId).pages, (QList<int>{0, -1}))
        << "a page-box paired by page-id pairs with no other file page-box";

    d = project;
    EXPECT_EQ(takeAll(d, imported), 4) << "four texts come with two page-boxes; A1. and B1. stay";
    EXPECT_EQ(textsOf(d, 2), (QStringList{"C1.", "C2.", "C3."}));
    EXPECT_EQ(textsOf(d, 3), QStringList{"D1."});
    EXPECT_EQ(takeAll(d, imported), 0) << "nothing left to take";
}

/**
 * \brief Pages drawn before anything was written for them: the file's pages, level with them, fill them in order, whichever is taken
 *        first; only what is left over is placed as pages of its own. A page filled stays the strip's.
 */
TEST(ScriptEngine, AFilesPagesFillThePagesDrawnInOrder)
{
    const Document drawn = read(R"(<script><page id="a"/><page id="b"><note>rain</note></page><page id="c"/></script>)").document;
    const Document file  = read(R"(<script><page><panel>One.</panel><text>Hey.</text></page><page/>
        <page cut="40%"><note>slow</note><text>Two.</text></page><page><text>Three.</text></page><page><text>Four.</text></page></script>)").document;
    EXPECT_EQ(pageRows(drawn, file), (QList<PageRow>{{0, 0}, {-1, 1}, {1, 2}, {2, 3}, {-1, 4}}));
    EXPECT_EQ(pageFills(drawn, file, 2), 1);
    EXPECT_EQ(pageFills(drawn, file, 1), -1) << "a page with no texts fills none";
    EXPECT_EQ(pageFills(drawn, file, 4), -1);

    Document d = drawn;
    EXPECT_TRUE(takePage(d, file, 2)) << "the second before the first";
    EXPECT_EQ(textsOf(d, 1), QStringList{"Two."});
    EXPECT_EQ(valueOf(d.pages[1].meta, k_pageId), "b");
    EXPECT_EQ(commentsOf(d.pages[1].meta), (QStringList{"rain", "slow"}));
    EXPECT_EQ(valueOf(d.pages[1].meta, k_cut), "40%");
    EXPECT_EQ(read(write(d)).document, d) << "in the order it is read back in";
    EXPECT_TRUE(takePage(d, file, 0));
    EXPECT_EQ(textsOf(d, 0), (QStringList{"One.", "Hey."}));
    EXPECT_TRUE(takePage(d, file, 3));
    EXPECT_EQ(d.pages.size(), 3);
    EXPECT_TRUE(takePage(d, file, 4)) << "no empty one left: a page of its own";
    EXPECT_EQ(d.pages.size(), 4);
    EXPECT_EQ(compareImport(d, file).pages, (QList<int>{0, -1, 1, 2, 3}));

    d = read(R"(<script><page id="a"/><page id="b"/><page id="c"/><page id="d"/><page id="e"/></script>)").document;
    const Document five = read(R"(<script><page><text>1</text></page><page><text>2</text></page><page><text>3</text></page><page><text>4</text></page><page><text>5</text></page></script>)").document;
    EXPECT_EQ(takeAll(d, five), 5);
    ASSERT_EQ(d.pages.size(), 5);
    for (int p = 0; p < 5; ++p)
        EXPECT_EQ(textsOf(d, p), QStringList{QString::number(p + 1)});
    EXPECT_EQ(takeAll(d, five), 0);

    // In the middle of a chapter: only between the pages those around it pair with.
    const Document chapter = read(R"(<script><page id="a"/><page id="b"><text>B.</text></page><page id="c"/><page id="d"><text>D.</text></page><page id="e"/></script>)").document;
    const Document middle  = read(R"(<script><page><text>B.</text></page><page><text>C.</text></page><page><text>C2.</text></page><page><text>D.</text></page></script>)").document;
    EXPECT_EQ(pageFills(chapter, middle, 1), 2);
    EXPECT_EQ(pageFills(chapter, middle, 2), -1) << "not past the next pair";
    // Two of the file's pages merged into one: the second is taken, though it pairs with none, and those between them have no page left.
    Document two = read(R"(<script><page id="a"/><page id="b"/><page id="c"/></script>)").document;
    EXPECT_EQ(mergePage(two, five, 0, 1), -1);
    EXPECT_EQ(mergePage(two, five, 2, 1), -1);
    EXPECT_EQ(textsOf(two, 1), (QStringList{"1", "3"}));
    EXPECT_EQ(pageFills(two, five, 1), -1);
    EXPECT_FALSE(takePage(two, five, 2)) << "never twice";
    EXPECT_EQ(pageFills(two, five, 3), 2);
    // A free page-box, planned and empty, is not one drawn.
    EXPECT_EQ(pageFills(read(R"(<script><page/></script>)").document, five, 0), -1);
}

/**
 * \brief A page of the file merged into one of the script comes whole, below what the script has there of its own, or not at all
 *        when the file's order keeps one of its texts off; the script's page keeps its id, its cut and its file.
 */
TEST(ScriptEngine, AFilesPageMergesIntoAPageWholeOrNotAtAll)
{
    const Document script = read(R"(<script><page id="a"><text>A.</text></page>
        <page id="b" cut="30%" template="Chapter/Chapter_002.psd"><panel>Mine.</panel><text>Said.</text><panel>Mine too.</panel></page>
        <page id="c"><text>C.</text></page></script>)").document;
    const Document file   = read(R"(<script><page><text>A.</text></page><page cut="5%"><note>slow</note><text>First.</text><panel>Theirs.</panel><text>Last.</text></page>
        <page><text>C.</text></page></script>)").document;
    Document d = script;
    EXPECT_EQ(mergePage(d, file, 1, 1), -1);
    EXPECT_EQ(textsOf(d, 1), (QStringList{"Mine.", "Said.", "Mine too.", "First.", "Theirs.", "Last."}));
    EXPECT_EQ(valueOf(d.pages[1].meta, k_pageId), "b");
    EXPECT_EQ(valueOf(d.pages[1].meta, k_cut), "30%");
    EXPECT_EQ(valueOf(d.pages[1].meta, k_template), "Chapter/Chapter_002.psd");
    EXPECT_EQ(commentsOf(d.pages[1].meta), QStringList{"slow"});
    EXPECT_EQ(compareImport(d, file).pages, (QList<int>{0, 1, 2})) << "they are one now";
    const Document once = d;
    EXPECT_EQ(mergePage(d, file, 1, 1), -1);
    EXPECT_EQ(d, once) << "merged again, nothing changes";

    // A page the script has text of already: its words are the file's then, and it comes along.
    Document pair = read(R"(<script><page id="a"><text>A.</text></page><page id="b"><text id="5">Frist.</text></page><page id="c"/></script>)").document;
    const Document byId = read(R"(<script><page><text>A.</text></page><page><text id="5">First.</text><text>Last.</text></page></script>)").document;
    EXPECT_EQ(mergePage(pair, byId, 1, 2), -1);
    EXPECT_EQ(textsOf(pair, 1), QStringList{});
    EXPECT_EQ(textsOf(pair, 2), (QStringList{"First.", "Last."}));
    EXPECT_EQ(idOf(pair.pages[2].texts[0]), ElementId(5));

    d = script;
    EXPECT_EQ(mergePage(d, file, 2, 0), -1) << "a page after its own is no order broken: nothing of the file is between";
    d = script;
    EXPECT_EQ(mergePage(d, file, 0, 2), -1);
    d = script;
    ASSERT_EQ(mergePage(d, file, 1, 1), -1);
    const Document whole = d;
    EXPECT_EQ(mergePage(d, file, 0, 2), 0) << "the first page past the second";
    EXPECT_EQ(d, whole) << "refused, nothing is half done";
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
        read(R"(<script><page><text>One.</text><text>Two.</text><text>Three.</text><text>Four.</text><text>Five.</text><text id="6">Six.</text></page></script>)")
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

/**
 * \brief A panel is the script's alone: nothing on the strip is compared with it, no arrow changes it, and the texts
 *        said in it stay in it when the strip's order sorts them.
 */
TEST(ScriptEngine, APanelIsNeverComparedAndKeepsItsTexts)
{
    const Strip strip{{"p"}, {words(1, "one", "p"), words(2, "two", "p"), words(3, "three", "p")}};
    Document    d = read(R"(<script><page id="p">
        <panel>First</panel><text id="2">two</text><text>own</text><text id="1">one</text>
        <panel>Second</panel><text id="3">three!</text>
        <panel>Third</panel></page></script>)").document;
    follow(d, strip);
    EXPECT_EQ(textsOf(d, 0), (QStringList{"First", "one", "two", "own", "Second", "three!", "Third"}));

    const Comparison c = compare(d, strip);
    EXPECT_EQ(c.texts[0][0], (TextState{Panel, -1}));
    EXPECT_TRUE(c.stripOnly.isEmpty());
    EXPECT_TRUE(settled(c.texts[0][0].flags) && settled(k_inStep) && settled(Excluded));
    EXPECT_FALSE(settled(c.texts[0][5].flags)) << "three!";
    Document same = d;
    EXPECT_FALSE(toScript(same, strip, 0, 0));
    EXPECT_FALSE(toStrip(d, strip, 0, 0)) << "nothing to give the strip";
    EXPECT_FALSE(balloonPage(d, strip, 0, 0)) << "and no balloon to make";
    EXPECT_EQ(same, d);

    EXPECT_EQ(allToScript(same, strip), 2) << "the text that differs, and the script's own";
    EXPECT_EQ(textsOf(same, 0), (QStringList{"First", "one", "two", "Second", "three", "Third"}));

    // The strip's order against the panels': each text stays where it is said.
    const Strip turned{{"p"}, {words(3, "three", "p"), words(1, "one", "p"), words(2, "two", "p")}};
    follow(same, turned);
    EXPECT_EQ(textsOf(same, 0), (QStringList{"First", "one", "two", "Second", "three", "Third"}));
    // A page-box with a panel alone is the author's work: no other page takes its place.
    const Document alone = read(R"(<script><page id="p"><panel>A</panel></page><page/></script>)").document;
    EXPECT_TRUE(pagesToBind(alone, strip, 1).isEmpty());
}

/**
 * \brief An imported file's panels are taken as its texts are, paired with panels only, and what lands without a pair
 *        is said in the panel of the text before it, not in one only the project has.
 */
TEST(ScriptEngine, AnImportsPanelsPairWithPanelsOnly)
{
    const Document file = read(R"(<script><page><panel>The kitchen at dawn</panel><text>Hello.</text><text>New.</text>
        <panel>The cup</panel><text>Bye.</text></page></script>)").document;
    Document words = read("<script><page><text>Hello.</text><text>The cup</text><text>Bye.</text></page></script>").document;
    ImportComparison c = compareImport(words, file);
    EXPECT_TRUE(c.texts[0][3].project.isNull()) << "a text saying the same is no panel";
    EXPECT_EQ(takeAll(words, file), 3);
    EXPECT_EQ(textsOf(words, 0), (QStringList{"The kitchen at dawn", "Hello.", "The cup", "New.", "The cup", "Bye."}));
    EXPECT_TRUE(words.pages[0].texts[4].panel);

    Document staged = read(R"(<script><page><panel>The kitchen, at dusk</panel><text>Hello.</text>
        <panel>Her hands</panel><text>Bye.</text></page></script>)").document;
    c = compareImport(staged, file);
    EXPECT_EQ(c.texts[0][0].project, (Address{0, 0}));
    EXPECT_TRUE(c.texts[0][0].textDiffers) << "a description rewritten";
    EXPECT_TRUE(take(staged, file, 0, 2));
    EXPECT_EQ(textsOf(staged, 0), (QStringList{"The kitchen, at dusk", "Hello.", "New.", "Her hands", "Bye."}))
        << "said after Hello., so in its panel";
}
