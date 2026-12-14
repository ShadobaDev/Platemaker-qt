// The manuscript's file: what each line of it is, what is kept of what Platemaker does not know, the problems an
// author is shown, that what is written reads back as itself, and where each project's file is kept.

#include <gtest/gtest.h>

#include "scriptfile.hpp"
#include "scriptstore.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <limits>

using namespace Script;

namespace {

Entry pair(const QString& key, const QString& value)
{
    return {Entry::Kind::Pair, key, value};
}

Entry comment(const QString& text)
{
    return {Entry::Kind::Comment, {}, text};
}

Entry note(const QString& text)
{
    return {Entry::Kind::Note, {}, text};
}

// The author's example as written: a key of their own (object-id), comments, spaces after values, a closing
// separator.
const QByteArray k_example = R"(# chapter: The Bridge — chapter 12
# [[rather depressing chapter]]

####################################
## page:3
## file: p003.png
## page-id:file-9a2c

+----------------------------------+
+ object-id:k7f1

Three days later.

+----------------------------------+
+ object-id:k7f3
+ [[out of breath after the climb]]

We can't
*stay* here.

+----------------------------------+
+ object-id:k7f4

Not after
what they did.

####################################
## page:4
## file:p004.png
## page-id:file-1b07

+----------------------------------+
+ object-id:k7f4

Then go.

+----------------------------------+
)";

// Files an author writes by hand: a plain text, texts apart, texts and pages apart.
const QByteArray k_plain = R"(
Three days later.

We can't
*stay* here.

Not after
what they did.

Then go.
)";

const QByteArray k_texts = R"(
Three days later.

+----------------------------------+

We can't
*stay* here.

+----------------------------------+

Not after
what they did.

+----------------------------------+

Then go.
)";

const QByteArray k_pages = R"(# The Bridge — chapter 12

####################################

Three days later.

+----------------------------------+

We can't
*stay* here.

+----------------------------------+

Not after
what they did.

####################################

Then go.
)";

// A file in many scripts: Chinese, Japanese, Arabic and Hebrew; a letter with a combining accent; emoji made of
// several code points; full-width look-alikes of the separators, which are text; a no-break space, a tab and a
// zero-width space inside a line.
const QByteArray k_world = "# chapter: 第十二章 — Most / جسر\n"
                           "# [[🙂 ąęłńóśźż ĄĘŁ]]\n"
                           "\n"
                           "#####\n"
                           "## page: 1\n"
                           "## file: strona_ą.png\n"
                           "\n"
                           "+---+\n"
                           "+ speaker: 李雷\n"
                           "\n"
                           "你好！我们走吧。\n"
                           "ここは危ない…\n"
                           "\n"
                           "+---+\n"
                           "+ speaker: Zoë\n"
                           "\n"
                           "cafe\u0301 👨\u200D👩\u200D👧 🇵🇱\n"
                           "\n"
                           "+---+\n"
                           "\n"
                           "＃＃＃＃＃\n"
                           "＋---＋\n"
                           "مرحبا بالعالم\n"
                           "שלום\n"
                           "a\u00A0b\tc\u200Bd\n";

//! The format's own example and description, given to whoever writes a script by hand or by a language model.
QByteArray formatExample()
{
    QFile file(QStringLiteral(PLATEMAKER_DOCS_DIR "/script-format.pmscript.txt"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

TEST(Script, TheAuthorsExampleIsReadAsWritten)
{
    const Reading r = read(k_example);
    EXPECT_TRUE(r.problems.isEmpty());
    const Document& d = r.document;
    EXPECT_EQ(d.chapter, (Entries{pair("chapter", "The Bridge — chapter 12"), comment("rather depressing chapter")}));
    ASSERT_EQ(d.pages.size(), 2);
    EXPECT_EQ(d.pages[0].meta, (Entries{pair("page", "3"), pair("file", "p003.png"), pair("page-id", "file-9a2c")}));
    ASSERT_EQ(d.pages[0].texts.size(), 3);
    EXPECT_EQ(d.pages[0].texts[0].text, QStringLiteral("Three days later."));
    EXPECT_EQ(d.pages[0].texts[1].meta,
              (Entries{pair("object-id", "k7f3"), comment("out of breath after the climb")}))
        << "a key of the author's own, kept in its place";
    EXPECT_EQ(d.pages[0].texts[1].text, QStringLiteral("We can't\n*stay* here.")) << "plain: an asterisk is one";
    EXPECT_EQ(valueOf(d.pages[1].meta, k_pageId), QStringLiteral("file-1b07"));
    ASSERT_EQ(d.pages[1].texts.size(), 1) << "the closing separator holds nothing, and is no text-box";
    EXPECT_EQ(d.pages[1].texts[0].text, QStringLiteral("Then go."));

    // The format's own example says what it shows: read without a problem, it holds what its comments say it does.
    const Reading format = read(formatExample());
    ASSERT_FALSE(format.document.pages.isEmpty()) << "docs/script-format.pmscript.txt is there";
    EXPECT_TRUE(format.problems.isEmpty());
    EXPECT_EQ(valueOf(format.document.chapter, k_chapter), QStringLiteral("The Bridge — chapter 12"));
    ASSERT_EQ(format.document.pages.size(), 2);
    const QList<Text>& shown = format.document.pages[0].texts;
    EXPECT_TRUE(valueOf(format.document.pages[0].meta, k_pageId).isEmpty()) << "a page written ahead of the art";
    ASSERT_EQ(shown.size(), 5);
    EXPECT_EQ(valueOf(shown[0].meta, k_speaker), QStringLiteral("Mara"));
    EXPECT_EQ(shown[1].text, QStringLiteral("We can't\nstay here."));
    EXPECT_EQ(valueOf(shown[2].meta, QLatin1StringView("todo")), QStringLiteral("check the name"));
    EXPECT_EQ(valueOf(shown[3].meta, k_script), k_no);
    EXPECT_EQ(shown[4].text, QStringLiteral("##########\n+5 HP, a sound effect."));
    for (const Text& t : shown)
        EXPECT_TRUE(idOf(t).isNull()) << "no id written by hand";
    ASSERT_EQ(format.document.pages[1].texts.size(), 2);
    EXPECT_TRUE(format.document.pages[1].texts[1].text.startsWith(u"[["));
}

TEST(Script, TheAuthorsImportsAreReadWithoutAQuestionWhereTheyCanBe)
{
    // No separator: one text, its blank lines kept, for the import's question to divide.
    const Reading one = read(k_plain);
    EXPECT_TRUE(one.problems.isEmpty());
    ASSERT_EQ(one.document.pages.size(), 1);
    EXPECT_TRUE(one.document.pages[0].meta.isEmpty()) << "a free page-box";
    ASSERT_EQ(one.document.pages[0].texts.size(), 1);
    EXPECT_EQ(one.document.pages[0].texts[0].text,
              QStringLiteral("Three days later.\n\nWe can't\n*stay* here.\n\nNot after\nwhat they did.\n\nThen go."));

    // Texts apart: four on one free page.
    const Reading two = read(k_texts);
    EXPECT_TRUE(two.problems.isEmpty());
    ASSERT_EQ(two.document.pages.size(), 1);
    ASSERT_EQ(two.document.pages[0].texts.size(), 4);
    EXPECT_EQ(two.document.pages[0].texts[0].text, QStringLiteral("Three days later."));
    EXPECT_EQ(two.document.pages[0].texts[3].text, QStringLiteral("Then go."));

    // Texts and pages apart: the title a note of the chapter's, then two free pages; a page's first text needs no
    // separator.
    const Reading three = read(k_pages);
    EXPECT_TRUE(three.problems.isEmpty());
    EXPECT_EQ(three.document.chapter, Entries{note("The Bridge — chapter 12")});
    ASSERT_EQ(three.document.pages.size(), 2);
    ASSERT_EQ(three.document.pages[0].texts.size(), 3);
    EXPECT_EQ(three.document.pages[0].texts[0].text, QStringLiteral("Three days later."));
    ASSERT_EQ(three.document.pages[1].texts.size(), 1);
    EXPECT_EQ(three.document.pages[1].texts[0].text, QStringLiteral("Then go."));

    // Only the first is asked how it is divided; dividing it as the author answered gives the second.
    EXPECT_TRUE(divisible(one.document));
    EXPECT_FALSE(divisible(two.document));
    EXPECT_FALSE(divisible(three.document));
    EXPECT_FALSE(divisible(read("One line.\n").document)) << "nothing to divide";
    EXPECT_FALSE(divisible(read("+---+\n+ speaker: Ann\n\nOne.\n\nTwo.\n").document)) << "a text-box the file made";
    Document byParagraph = one.document;
    divide(byParagraph, Division::BlankLine);
    EXPECT_EQ(byParagraph, two.document);
    Document byLine = one.document;
    divide(byLine, Division::EachLine);
    ASSERT_EQ(byLine.pages[0].texts.size(), 6) << "a blank line is no text-box";
    EXPECT_EQ(byLine.pages[0].texts[2].text, QStringLiteral("*stay* here."));
    Document whole = one.document;
    divide(whole, Division::Whole);
    EXPECT_EQ(whole, one.document);
    Document spaced = read("A.\n  \nB.\n").document;
    divide(spaced, Division::BlankLine);
    EXPECT_EQ(spaced.pages[0].texts.size(), 2) << "a line of spaces is blank";
}

/**
 * \brief Every row of the grammar: a separator is only a line made of one (spaces after it allowed); a metadata
 *        block ends at its first blank line, after which a line starting with `#` or `+` is text; a comment of
 *        several lines holds blank and metadata lines as written; the escape makes any line text, once; keys are
 *        case-insensitive, an unknown one kept as written; a text-box with metadata and no text stays, one with
 *        neither does not; a BOM and CRLF read as nothing. Any line ending reads alike (LF, CRLF, a lone CR, mixed,
 *        none at the end), and so does UTF-16 with its BOM; a file in any script is read as written.
 */
TEST(Script, EachLineIsWhatItsPlaceMakesIt)
{
    const QByteArray file = "##### \n"
                            "## Page-ID: p1\n"
                            "## [[\n"
                            "the name is\n"
                            "\n"
                            "## page: no key in a comment\n"
                            "## ]]\n"
                            "## todo: check the name\n"
                            "\n"
                            "#1 fan!\n"
                            "+5 HP\n"
                            "####\n"
                            "+--+\n"
                            "###### not a separator\n"
                            "%t:#####\n"
                            "%t:%t: once\n"
                            "+------+\n"
                            "+ ID: ab12\n"
                            "+ speaker: Mara\n"
                            "\n"
                            "+------+\n"
                            "+ id: AB13\n"
                            "+ script: no\n"
                            "+------+\n"
                            "+------+\n";
    const Reading r = read(file);
    EXPECT_TRUE(r.problems.isEmpty());
    ASSERT_EQ(r.document.pages.size(), 1);
    const Page& page = r.document.pages[0];
    EXPECT_EQ(page.meta, (Entries{pair("page-id", "p1"), comment("the name is\n\n## page: no key in a comment"),
                                  pair("todo", "check the name")}));
    ASSERT_EQ(page.texts.size(), 3);
    EXPECT_EQ(page.texts[0].text,
              QStringLiteral("#1 fan!\n+5 HP\n####\n+--+\n###### not a separator\n#####\n%t: once"));
    EXPECT_EQ(page.texts[1].meta, (Entries{pair("id", "ab12"), pair("speaker", "Mara")}));
    EXPECT_TRUE(page.texts[1].text.isEmpty());
    EXPECT_EQ(page.texts[2].meta, (Entries{pair("id", "AB13"), pair("script", "no")}));
    EXPECT_EQ(valueOf(page.texts[2].meta, QLatin1StringView("SCRIPT")), QStringLiteral("no"));

    QByteArray windows = "\xEF\xBB\xBF" + file;
    windows.replace("\n", "\r\n");
    const Reading again = read(windows);
    EXPECT_EQ(again.document, r.document);
    EXPECT_TRUE(again.problems.isEmpty());

    // Every line ending an editor writes, and UTF-16 as Notepad's "Unicode" writes it.
    const auto utf16 = [](const QByteArray& utf8) {
        const QString text = QString::fromUtf8(utf8);
        return QByteArray("\xFF\xFE") + QByteArray(reinterpret_cast<const char*>(text.utf16()), text.size() * 2);
    };
    for (const QByteArray& source : {file, k_world}) {
        const Document expected = read(source).document;
        QByteArray mac = source;
        mac.replace('\n', '\r');
        QByteArray mixed;
        for (const QByteArray& line : source.split('\n'))
            mixed += line + (mixed.size() % 3 == 0 ? "\r\n" : mixed.size() % 3 == 1 ? "\r" : "\n");
        for (const auto& [name, bytes] : {std::pair{"a lone CR", mac}, std::pair{"mixed", mixed},
                                          std::pair{"no newline at the end", source.chopped(1)},
                                          std::pair{"UTF-16 with its BOM", utf16(source)}}) {
            const Reading other = read(bytes);
            EXPECT_EQ(other.document, expected) << name;
            EXPECT_TRUE(other.problems.isEmpty()) << name;
        }
    }

    // Any script is text as written; a full-width ＃ or ＋ is no separator, an invisible space no blank.
    const Reading world = read(k_world);
    EXPECT_TRUE(world.problems.isEmpty());
    EXPECT_EQ(world.document.chapter,
              (Entries{pair("chapter", "第十二章 — Most / جسر"), comment("🙂 ąęłńóśźż ĄĘŁ")}));
    ASSERT_EQ(world.document.pages.size(), 1);
    EXPECT_EQ(valueOf(world.document.pages[0].meta, k_file), QStringLiteral("strona_ą.png"));
    ASSERT_EQ(world.document.pages[0].texts.size(), 3);
    const QList<Text>& said = world.document.pages[0].texts;
    EXPECT_EQ(valueOf(said[0].meta, k_speaker), QStringLiteral("李雷"));
    EXPECT_EQ(said[0].text, QStringLiteral("你好！我们走吧。\nここは危ない…"));
    EXPECT_EQ(said[1].text, QStringLiteral("cafe\u0301 👨\u200D👩\u200D👧 🇵🇱"));
    EXPECT_EQ(said[2].text, QStringLiteral("＃＃＃＃＃\n＋---＋\nمرحبا بالعالم\nשלום\na\u00A0b\tc\u200Bd"));
}

//! What the author should look at is told with its line, and the file is read all the same.
TEST(Script, ProblemsAreToldWithTheirLines)
{
    const QByteArray file = "####################\n"   // 1
                            "## page-id: a\n"           // 2
                            "## page: 1\n"              // 3
                            "## page: 2\n"              // 4  a key twice
                            "\n"                        // 5
                            "+------+\n"                // 6
                            "## page: 3\n"              // 7  a page's line under a text separator
                            "\n"                        // 8
                            "+------+\n"                // 9
                            "+ id: 00ff\n"              // 10
                            "\n"                        // 11
                            "+------+\n"                // 12
                            "+ id: FF\n"                // 13 another text's id: the same number
                            "+ id: 0abc\n"              // 14 a key twice
                            "\n"                        // 15
                            "+------+\n"                // 16
                            "+ id: k7f1\n"              // 17 not hexadecimal
                            "#####\n"                   // 18
                            "## page-id: A\n"           // 19 another page's
                            "\n"                        // 20
                            "Not after\n"               // 21
                            "+------+\n"                // 22 text right above and below
                            "what they did.\n"          // 23
                            "+------+\n"                // 24 its own metadata below: a box
                            "+ [[\n"                    // 25 never closed
                            "lost?\n"                   // 26
                            "+------+\n"                // 27
                            "+ [[\n"                    // 28 never closed
                            "\n"                        // 29
                            "kept\n";                   // 30
    const Reading r = read(file);
    using K = Problem::Kind;
    EXPECT_EQ(r.problems, (QList<Problem>{{4, K::DuplicateKey},
                                          {7, K::MisplacedMetadata},
                                          {13, K::DuplicateId},
                                          {14, K::DuplicateKey},
                                          {17, K::NotAnId},
                                          {19, K::DuplicatePageId},
                                          {22, K::SeparatorInText},
                                          {25, K::UnclosedComment},
                                          {28, K::UnclosedComment}}));
    ASSERT_EQ(r.document.pages.size(), 2);
    ASSERT_EQ(r.document.pages[1].texts.size(), 4);
    EXPECT_EQ(r.document.pages[1].texts[1].text, QStringLiteral("what they did.")) << "a separator all the same";
    const Reading asked = read(asText(file, {22}));
    EXPECT_EQ(asked.document.pages[1].texts[0].text, QStringLiteral("Not after\n+------+\nwhat they did."))
        << "the author said it is text";
    EXPECT_FALSE(asked.problems.contains(Problem{22, K::SeparatorInText}));
    EXPECT_EQ(asked.problems.size(), r.problems.size() - 1) << "the other lines as they were";
    QByteArray mac = file;
    mac.replace('\n', '\r');
    EXPECT_EQ(read(asText(mac, {22})).document, asked.document) << "a line counted as read() counts it, any ending";
    EXPECT_EQ(r.document.pages[1].texts[2].meta, Entries{comment("lost?")}) << "ended by the separator";
    EXPECT_EQ(r.document.pages[1].texts[3].meta, Entries{comment("kept")}) << "ended by the file";
    EXPECT_EQ(valueOf(r.document.pages[0].meta, k_page), QStringLiteral("1")) << "the first is the one read";
    ASSERT_EQ(r.document.pages[0].texts.size(), 4);
    EXPECT_EQ(r.document.pages[0].texts[0].text, QStringLiteral("## page: 3")) << "read as text, nothing lost";
    EXPECT_EQ(valueOf(r.document.pages[0].texts[2].meta, k_id), QStringLiteral("FF"));
    EXPECT_EQ(idOf(r.document.pages[0].texts[2]), ElementId(0xff));

    for (const char* id : {"0", "-1", "0x7f", "8000000000000000"}) {
        const QByteArray one = QByteArray("+------+\n+ id: ") + id + '\n';
        EXPECT_EQ(read(one).problems, (QList<Problem>{{2, K::NotAnId}})) << id << ": not a positive 63-bit number";
    }
    const ElementId largest(std::numeric_limits<qint64>::max());
    const QByteArray written = "+------+\n+ id: " + idValue(largest).toUtf8() + '\n';
    EXPECT_EQ(idOf(read(written).document.pages[0].texts[0]), largest) << "the whole id, read back as itself";
}

//! A file Platemaker writes reads back as the document it was written from, and is written again unchanged.
TEST(Script, WhatIsWrittenReadsBackAsItself)
{
    for (const QByteArray& file : {k_example, k_plain, k_texts, k_pages, k_world, formatExample()}) {
        const Document   first   = read(file).document;
        const QByteArray written = write(first);
        const Reading    back    = read(written);
        EXPECT_EQ(back.document, first) << written.toStdString();
        EXPECT_TRUE(back.problems.isEmpty());
        EXPECT_EQ(write(back.document), written);
    }
    EXPECT_TRUE(write(Document{}).isEmpty());

    Document added = read(k_pages).document;
    added.pages.insert(1, Page{});
    EXPECT_EQ(read(write(added)).document, added) << "a page-box added empty and free is kept";

    // Comments as the editor sets them: added, one of several lines, changed, emptied.
    Document noted = read(k_pages).document;
    EXPECT_TRUE(setComment(noted.chapter, 0, QStringLiteral(" On the chapter ")));
    EXPECT_FALSE(setComment(noted.chapter, 0, QStringLiteral("On the chapter"))) << "the same said again: no change";
    EXPECT_FALSE(setComment(noted.chapter, 2, QStringLiteral("Too far"))) << "past the next one: nothing";
    EXPECT_TRUE(setComment(noted.pages[0].meta, 0, QStringLiteral("First line\nsecond line")));
    Entries& text = noted.pages[0].texts[0].meta;
    EXPECT_TRUE(setComment(text, 0, QStringLiteral("One")));
    EXPECT_TRUE(setComment(text, 1, QStringLiteral("Two")));
    EXPECT_TRUE(setComment(text, 0, QStringLiteral("Un")));
    EXPECT_EQ(commentsOf(text), (QStringList{QStringLiteral("Un"), QStringLiteral("Two")}));
    EXPECT_EQ(read(write(noted)).document, noted) << write(noted).toStdString();
    EXPECT_TRUE(setComment(text, 0, QStringLiteral("  ")));
    EXPECT_EQ(commentsOf(text), QStringList{QStringLiteral("Two")}) << "emptied, it goes";
    EXPECT_FALSE(setComment(text, 1, {})) << "a new one left empty: nothing";
}

//! A page-box or a text-box dragged stands where it was dropped: before the one under the drop, or last. A text-box
//! stepped one place goes past its page-box's end into the next.
TEST(Script, ADraggedBoxStandsWhereItWasDropped)
{
    const auto textsOf = [](const Page& page) {
        QStringList out;
        for (const Text& t : page.texts)
            out << t.text;
        return out;
    };
    Document doc;
    for (const QString& word : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}) {
        Page page;
        page.meta.append(note(word));
        page.texts.append({{}, word + QLatin1Char('1')});
        page.texts.append({{}, word + QLatin1Char('2')});
        doc.pages.append(page);
    }
    const auto pagesOf = [](const Document& d) {
        QStringList out;
        for (const Page& p : d.pages)
            out << p.meta[0].value;
        return out;
    };

    Document d = doc;
    EXPECT_FALSE(movePage(d, 0, 0)) << "onto itself";
    EXPECT_FALSE(movePage(d, 0, 1)) << "before the next one: still in its place";
    EXPECT_FALSE(movePage(d, 0, 4)) << "out of range";
    EXPECT_TRUE(movePage(d, 0, 3));
    EXPECT_EQ(pagesOf(d), QStringList({"b", "c", "a"})) << "last";
    EXPECT_TRUE(movePage(d, 2, 0));
    EXPECT_EQ(pagesOf(d), QStringList({"a", "b", "c"})) << "first";
    EXPECT_TRUE(movePage(d, 0, 2));
    EXPECT_EQ(pagesOf(d), QStringList({"b", "a", "c"})) << "down, before the third";

    d = doc;
    EXPECT_FALSE(moveText(d, 0, 0, 0, 1)) << "before the next one: still in its place";
    EXPECT_TRUE(moveText(d, 0, 0, 0, 2));
    EXPECT_EQ(textsOf(d.pages[0]), QStringList({"a2", "a1"}));
    EXPECT_TRUE(moveText(d, 0, 0, 2, 1));
    EXPECT_EQ(textsOf(d.pages[0]), QStringList({"a1"}));
    EXPECT_EQ(textsOf(d.pages[2]), QStringList({"c1", "a2", "c2"})) << "into another page-box, before the one dropped on";
    EXPECT_TRUE(moveText(d, 2, 1, 1, 2));
    EXPECT_EQ(textsOf(d.pages[1]), QStringList({"b1", "b2", "a2"})) << "last of another page-box";
    EXPECT_FALSE(moveText(d, 0, 0, 1, 4)) << "out of range";
    EXPECT_FALSE(moveText(d, 0, 0, 3, 0)) << "no such page-box";

    d = doc;
    using At = std::pair<int, int>;
    EXPECT_EQ(stepText(d, 0, 0, true), At(0, 1));
    EXPECT_EQ(textsOf(d.pages[0]), QStringList({"a2", "a1"})) << "down within its page-box";
    EXPECT_EQ(stepText(d, 0, 1, true), At(1, 0));
    EXPECT_EQ(textsOf(d.pages[1]), QStringList({"a1", "b1", "b2"})) << "past its page-box's end: the next one's first";
    EXPECT_EQ(stepText(d, 1, 0, false), At(0, 1));
    EXPECT_EQ(textsOf(d.pages[0]), QStringList({"a2", "a1"})) << "up past its start: the previous one's last";
    EXPECT_EQ(stepText(d, 0, 1, false), At(0, 0));
    EXPECT_EQ(textsOf(d.pages[0]), QStringList({"a1", "a2"})) << "up within its page-box";
    EXPECT_EQ(stepText(d, 0, 0, false), At(-1, -1)) << "the script's first text";
    const int last = int(d.pages[2].texts.size()) - 1;
    EXPECT_EQ(stepText(d, 2, last, true), At(-1, -1)) << "the script's last text";
}

/**
 * \brief The writer's layout: separators of one width, each block closed by a blank line, a comment with a line break
 *        over several lines, the escape before a text line only where it is needed, an empty text-box left out.
 */
TEST(Script, TheWriterLaysItOut)
{
    Document d;
    d.chapter = {pair("chapter", "Ch")};
    Page bound;
    bound.meta  = {pair("page", "1"), comment("one\n\ntwo")};
    bound.texts = {Text{{pair("id", "ab12")}, QStringLiteral("Hi\n\nthere")}, Text{},
                   Text{{}, QStringLiteral("Bye #####\n#####\n+---+  \n%t:x")}};
    d.pages     = {bound, Page{}};

    const QByteArray page = QByteArray(k_separatorWidth, '#');
    const QByteArray text = '+' + QByteArray(k_separatorWidth - 2, '-') + '+';
    EXPECT_EQ(write(d), "# chapter: Ch\n\n" + page + "\n## page: 1\n## [[\none\n\ntwo\n## ]]\n\n" + text
                            + "\n+ id: ab12\n\nHi\n\nthere\n\n" + text + "\n\nBye #####\n%t:#####\n%t:+---+  \n%t:%t:x\n\n"
                            + page + "\n");   // the file ends with its last line's newline

    Document kept = d;
    kept.pages[0].texts.removeAt(1);
    EXPECT_EQ(read(write(d)).document, kept);
}

namespace {

QByteArray contentsOf(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void put(const QString& path, const QByteArray& bytes)
{
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(bytes);
}

}  // namespace

/**
 * \brief A project's script lives in `scripts/<name> [<uid>].pmscript.txt`: found by its uid, left as its author
 *        wrote it until it changes, written under the project's new name after a rename (the old file removed), and
 *        a change on disk told apart from our own save and from a conflict with unsaved edits.
 */
TEST(Script, TheStoreKeepsEachScriptInItsProjectsFile)
{
    EXPECT_EQ(fileName(QStringLiteral("Chapter 1: \"The\" Bridge?\t"), QStringLiteral("proj-9a2c")),
              QStringLiteral("Chapter 1_ _The_ Bridge__ [proj-9a2c].pmscript.txt"));
    EXPECT_EQ(exportName(QStringLiteral("Chapter 1: \"The\" Bridge?\t")),
              QStringLiteral("Chapter 1_ _The_ Bridge__.pmscript.txt"));

    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString workspace = tmp.filePath(QStringLiteral("w.platemaker.json"));
    const QDir    scripts(scriptsDir(workspace));
    ASSERT_TRUE(scripts.mkpath(QStringLiteral(".")));
    const QByteArray byHand = "# chapter: Chapter 1\r\n\r\n+---+\r\n\r\nHello.\r\n";   // its label current
    put(scripts.filePath(QStringLiteral("Chapter 1 [proj-a].pmscript.txt")), byHand);
    put(scripts.filePath(QStringLiteral("Chapter 1 [proj-a] (2026-12-07).pmscript.txt")), "A copy.\n");

    Store store;
    QList<Store::Project> projects{{QStringLiteral("proj-a"), QStringLiteral("Chapter 1")},
                                   {QStringLiteral("proj-c"), QStringLiteral("Empty")}};
    EXPECT_TRUE(store.load(workspace, projects).isEmpty());
    ASSERT_TRUE(store.has(QStringLiteral("proj-a")));
    EXPECT_FALSE(store.has(QStringLiteral("proj-c"))) << "no file, no script";
    Document created;
    created.pages.append(Page{});
    store.setDocument(QStringLiteral("proj-c"), created);
    EXPECT_TRUE(store.has(QStringLiteral("proj-c"))) << "created by the author";
    store.setDocument(QStringLiteral("proj-c"), Document{});
    EXPECT_FALSE(store.has(QStringLiteral("proj-c"))) << "its creation undone: still no script";
    EXPECT_FALSE(store.modified()) << "and nothing to write";
    EXPECT_EQ(store.document(QStringLiteral("proj-a")).pages[0].texts[0].text, QStringLiteral("Hello.")) << "not the copy";
    EXPECT_FALSE(store.modified()) << "a file Platemaker would write otherwise is not a change";

    Store byUid;
    byUid.load(workspace, {{QStringLiteral("proj-a"), QStringLiteral("Renamed by the CLI")}});
    EXPECT_EQ(byUid.document(QStringLiteral("proj-a")).pages[0].texts[0].text, QStringLiteral("Hello."))
        << "found by its uid under its old name, and still not the copy";

    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    EXPECT_EQ(contentsOf(scripts.filePath(QStringLiteral("Chapter 1 [proj-a].pmscript.txt"))), byHand)
        << "an untouched file stays as its author wrote it";

    using D = Store::OnDisk;
    const QString a = QStringLiteral("proj-a");
    EXPECT_EQ(store.onDisk(a, byHand), D::Same);
    EXPECT_EQ(store.onDisk(a, "Bye.\n"), D::Reload);
    Document edited = store.document(a);
    edited.pages[0].texts[0].text = QStringLiteral("Hello!");
    store.setDocument(a, edited);
    EXPECT_TRUE(store.modified());
    EXPECT_EQ(store.onDisk(a, "Bye.\n"), D::Conflict);
    store.acknowledge(a, "Bye.\n");
    EXPECT_EQ(store.onDisk(a, "Bye.\n"), D::Same) << "the author kept theirs: that file is known";

    projects[0].name = QStringLiteral("Prologue");
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    const QString renamed = scripts.filePath(QStringLiteral("Prologue [proj-a].pmscript.txt"));
    edited.chapter    = {pair("chapter", "Prologue")};
    EXPECT_EQ(contentsOf(renamed), write(edited)) << "its label follows the name";
    EXPECT_FALSE(QFile::exists(scripts.filePath(QStringLiteral("Chapter 1 [proj-a].pmscript.txt"))));
    EXPECT_TRUE(QFile::exists(scripts.filePath(QStringLiteral("Chapter 1 [proj-a] (2026-12-07).pmscript.txt"))))
        << "a copy is the author's";
    EXPECT_FALSE(store.modified());
    EXPECT_EQ(store.onDisk(a, write(edited)), D::Same) << "our own save";
    EXPECT_EQ(store.pathOf(workspace, a), renamed);

    // A page the strip gains is in the file at the next save; the text did not change, so nothing was edited. Its
    // page-box names it already (bound to a page the strip does not have yet): a free one would get no labels.
    edited.pages[0].meta = {pair("page-id", "file-1")};
    store.setDocument(a, edited);
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    projects[0].strip = Strip{{QStringLiteral("file-1")}, {}};
    projects[0].files = {QStringLiteral("p1.png")};
    EXPECT_FALSE(store.modified());
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    Document numbered = edited;
    numbered.pages[0].meta = {pair("page", "1"), pair("file", "p1.png"), pair("page-id", "file-1")};
    EXPECT_EQ(contentsOf(renamed), write(numbered)) << "its page-box bound to page 1";
    Document unnumbered = store.document(a);
    unnumbered.pages[0].meta = {pair("page-id", "file-1")};
    store.setDocument(a, unnumbered);
    EXPECT_FALSE(store.modified()) << "the labels are no edit: undoing across a save takes them away";
    EXPECT_EQ(store.onDisk(a, "Bye.\n"), D::Reload) << "nor a conflict";

    projects[0].name = QStringLiteral("Epilogue");
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    EXPECT_TRUE(QFile::exists(scripts.filePath(QStringLiteral("Epilogue [proj-a].pmscript.txt")))) << "a rename alone";
    EXPECT_FALSE(QFile::exists(renamed));

    store.reload(a, QStringLiteral("Epilogue [proj-a].pmscript.txt"), "Reloaded.\n");
    EXPECT_EQ(store.document(a).pages[0].texts[0].text, QStringLiteral("Reloaded."));
    EXPECT_FALSE(store.modified());

    QTemporaryDir fresh;
    const QString elsewhere = fresh.filePath(QStringLiteral("w.platemaker.json"));
    Store         added;
    added.setDocument(QStringLiteral("proj-c"), Document{});
    EXPECT_TRUE(added.save(elsewhere, {projects[1]}).isEmpty());
    EXPECT_FALSE(QFileInfo::exists(scriptsDir(elsewhere))) << "an empty script never on disk is not written";
    added.setDocument(QStringLiteral("proj-c"), edited);
    EXPECT_TRUE(added.save(elsewhere, {projects[1]}).isEmpty()) << "the folder made when first needed";
    edited.chapter = {pair("chapter", "Empty")};
    EXPECT_EQ(contentsOf(QDir(scriptsDir(elsewhere)).filePath(QStringLiteral("Empty [proj-c].pmscript.txt"))),
              write(edited));
    EXPECT_EQ(findFile(scriptsDir(workspace), QStringLiteral("proj-zz")), QString());
    EXPECT_EQ(copyName(QStringLiteral("Epilogue [proj-a].pmscript.txt"), QStringLiteral("x")),
              QStringLiteral("Epilogue [proj-a] (x).pmscript.txt"));
}
