// The manuscript's file: what each element of it is, what is not a script at all, the problems an author is shown,
// that what is written reads back as itself, and where each project's file is kept.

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

// The author's example as written: notes, attributes in any order, a text indented with the file.
const QByteArray k_example = R"(<?xml version="1.0" encoding="UTF-8"?>
<script xmlns="https://github.com/ShadobaDev/Platemaker-qt/script" chapter="The Bridge — chapter 12">
  <note>rather depressing chapter</note>
  <page number="3" file="p003.png" id="file-9a2c">
    <text id="7f1">Three days later.</text>
    <text id="7f3">
      <note>out of breath after the climb</note>
      We can't
      *stay* here.
    </text>
    <text id="7f4">
      Not after
      what they did.
    </text>
  </page>
  <page id="file-1b07" file="p004.png" number="4">
    <text id="7f5">Then go.</text>
  </page>
</script>
)";

// A file in many scripts: Chinese, Japanese, Arabic and Hebrew; a letter with a combining accent; emoji made of
// several code points; full-width look-alikes of markup, which are text; a no-break space, a tab and a zero-width
// space inside a line.
const QByteArray k_world = "<script chapter=\"第十二章 — Most / جسر\">\n"
                           "  <note>🙂 ąęłńóśźż ĄĘŁ</note>\n"
                           "  <page number=\"1\" file=\"strona_ą.png\">\n"
                           "    <text speaker=\"李雷\">\n"
                           "      你好！我们走吧。\n"
                           "      ここは危ない…\n"
                           "    </text>\n"
                           "    <text speaker=\"Zoë\">cafe\u0301 👨\u200D👩\u200D👧 🇵🇱</text>\n"
                           "    <text>\n"
                           "      ＜text＞\n"
                           "      ＃＃＃＃＃\n"
                           "      مرحبا بالعالم\n"
                           "      שלום\n"
                           "      a\u00A0b\tc\u200Bd\n"
                           "    </text>\n"
                           "  </page>\n"
                           "</script>\n";

// Every element in its place: notes at each level, the schema's own attributes, an XML comment, a text indented
// with the file and one whose lines start differently, an empty text, markup written as text.
const QByteArray k_everyPlace = R"(<?xml version="1.0" encoding="UTF-8"?>
<!-- an XML comment is no note -->
<script xmlns="https://github.com/ShadobaDev/Platemaker-qt/script"
        xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
        xsi:schemaLocation="https://github.com/ShadobaDev/Platemaker-qt/script script.xsd">
  <note>
    On the chapter,
    over two lines.
  </note>
  <page>
    <note>First</note>
    <note>Second</note>
    <text speaker="Mara">
      Hi

      there
    </text>
    <text>
Literal first line
   and an indented one
    </text>
    <text>   BLAM</text>
    <text kept-out="yes" id="ab12"/>
    <text/>
    <text><![CDATA[<b> & </b>]]> &amp; &#x263A;</text>
  </page>
  <page id="p1"/>
</script>
)";

//! The format's own example and description, given to whoever writes a script by hand or by a language model.
QByteArray formatExample()
{
    QFile file(QStringLiteral(PLATEMAKER_DOCS_DIR "/script-format.pmscript.xml"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

TEST(Script, TheAuthorsExampleIsReadAsWritten)
{
    const Reading r = read(k_example);
    EXPECT_TRUE(r.error.isEmpty()) << r.error.toStdString();
    EXPECT_TRUE(r.problems.isEmpty());
    const Document& d = r.document;
    EXPECT_EQ(d.chapter, (Entries{pair("chapter", "The Bridge — chapter 12"), comment("rather depressing chapter")}));
    ASSERT_EQ(d.pages.size(), 2);
    EXPECT_EQ(d.pages[0].meta, (Entries{pair("number", "3"), pair("file", "p003.png"), pair("id", "file-9a2c")}));
    ASSERT_EQ(d.pages[0].texts.size(), 3);
    EXPECT_EQ(d.pages[0].texts[0].text, QStringLiteral("Three days later."));
    EXPECT_EQ(d.pages[0].texts[1].meta, (Entries{pair("id", "7f3"), comment("out of breath after the climb")}));
    EXPECT_EQ(d.pages[0].texts[1].text, QStringLiteral("We can't\n*stay* here.")) << "the file's indentation dropped";
    EXPECT_EQ(d.pages[1].meta, (Entries{pair("number", "4"), pair("file", "p004.png"), pair("id", "file-1b07")}))
        << "the keys in their own order, whatever the file's";
    ASSERT_EQ(d.pages[1].texts.size(), 1);
    EXPECT_EQ(d.pages[1].texts[0].text, QStringLiteral("Then go."));

    // The format's own example says what it shows: read without a problem, it holds what its notes say it does.
    const Reading format = read(formatExample());
    EXPECT_TRUE(format.error.isEmpty()) << format.error.toStdString();
    ASSERT_FALSE(format.document.pages.isEmpty()) << "docs/script-format.pmscript.xml is there";
    EXPECT_TRUE(format.problems.isEmpty());
    EXPECT_EQ(valueOf(format.document.chapter, k_chapter), QStringLiteral("The Bridge — chapter 12"));
    ASSERT_EQ(format.document.pages.size(), 2);
    const QList<Text>& shown = format.document.pages[0].texts;
    EXPECT_TRUE(valueOf(format.document.pages[0].meta, k_pageId).isEmpty()) << "a page written ahead of the art";
    ASSERT_EQ(shown.size(), 5);
    EXPECT_EQ(valueOf(shown[0].meta, k_speaker), QStringLiteral("Mara"));
    EXPECT_EQ(shown[1].text, QStringLiteral("We can't\nstay here."));
    ASSERT_EQ(commentsOf(shown[2].meta).size(), 1);
    EXPECT_TRUE(commentsOf(shown[2].meta)[0].startsWith(u"todo: check the name"));
    EXPECT_EQ(valueOf(shown[3].meta, k_keptOut), k_yes);
    EXPECT_EQ(shown[4].text, QStringLiteral("##########\n  +5 HP, a sound effect & a <beep>."));
    for (const Text& t : shown)
        EXPECT_TRUE(idOf(t).isNull()) << "no id written by hand";
    const QList<Text>& staged = format.document.pages[1].texts;
    ASSERT_EQ(staged.size(), 4);
    EXPECT_TRUE(staged[0].panel && !staged[1].panel && staged[2].panel && staged[3].panel);
    EXPECT_EQ(staged[2].scene.file(), "bridge.glb");
    EXPECT_EQ(staged[0].text, QStringLiteral("Mara in the doorway, seen from the bridge below. Rain."));
}

//! Bytes that are not XML, or not a script, are not read at all: why, and at which line.
TEST(Script, WhatIsNotAScriptIsNotRead)
{
    for (const auto& [name, bytes, line] :
         {std::tuple{"plain text", QByteArray("Three days later.\n\nWe can't stay here.\n"), 1},
          std::tuple{"nothing", QByteArray(), 1},
          std::tuple{"another document", QByteArray("<?xml version=\"1.0\"?>\n<manuscript/>\n"), 2},
          std::tuple{"an element left open", QByteArray("<script>\n  <page>\n</script>\n"), 3},
          std::tuple{"two scripts", QByteArray("<script/>\n<script/>\n"), 2}}) {
        const Reading r = read(bytes);
        EXPECT_FALSE(r.error.isEmpty()) << name;
        EXPECT_EQ(r.errorLine, line) << name << ": " << r.error.toStdString();
        EXPECT_EQ(r.document, Document{}) << name << ": nothing read up to the error";
        EXPECT_TRUE(r.problems.isEmpty()) << name;
    }
    const Reading empty = read("<script/>");
    EXPECT_TRUE(empty.error.isEmpty()) << "an empty script is a script";
    EXPECT_EQ(empty.document, Document{});
}

/**
 * \brief Every place of the format: notes at each level, in order; the schema's own attributes and XML comments are
 *        nothing; a text's indentation shared by its lines dropped, lines that start differently kept as written; a
 *        text with neither metadata nor words is none; markup written as text is text. A BOM, CRLF, a lone CR and
 *        UTF-16 with its BOM read alike; a file in any script is read as written.
 */
TEST(Script, EachElementIsWhatItsPlaceMakesIt)
{
    const Reading r = read(k_everyPlace);
    EXPECT_TRUE(r.error.isEmpty()) << r.error.toStdString();
    EXPECT_TRUE(r.problems.isEmpty());
    EXPECT_EQ(r.document.chapter, Entries{comment("On the chapter,\nover two lines.")});
    ASSERT_EQ(r.document.pages.size(), 2);
    const Page& page = r.document.pages[0];
    EXPECT_EQ(page.meta, (Entries{comment("First"), comment("Second")}));
    ASSERT_EQ(page.texts.size(), 5);
    EXPECT_EQ(page.texts[0].text, QStringLiteral("Hi\n\nthere"));
    EXPECT_EQ(page.texts[1].text, QStringLiteral("Literal first line\n   and an indented one"));
    EXPECT_EQ(page.texts[2].text, QStringLiteral("BLAM")) << "one line's spaces are all its lines'";
    EXPECT_EQ(page.texts[3].meta, (Entries{pair("kept-out", "yes"), pair("id", "ab12")}));
    EXPECT_TRUE(page.texts[3].text.isEmpty());
    EXPECT_EQ(page.texts[4].text, QStringLiteral("<b> & </b> & ☺"));
    EXPECT_EQ(r.document.pages[1].meta, Entries{pair("id", "p1")});

    QByteArray windows = "\xEF\xBB\xBF" + k_everyPlace;
    windows.replace("\n", "\r\n");
    QByteArray mac = k_everyPlace;
    mac.replace('\n', '\r');
    for (const auto& [name, bytes] : {std::pair{"a BOM and CRLF", windows}, std::pair{"a lone CR", mac}}) {
        const Reading other = read(bytes);
        EXPECT_EQ(other.document, r.document) << name;
        EXPECT_TRUE(other.problems.isEmpty()) << name;
    }

    // Any script is text as written; a full-width ＜ is no markup, an invisible space no blank. UTF-16 as Notepad's
    // "Unicode" writes it.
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
    EXPECT_EQ(said[2].text, QStringLiteral("＜text＞\n＃＃＃＃＃\nمرحبا بالعالم\nשלום\na\u00A0b\tc\u200Bd"));
    const QString text = QString::fromUtf8(k_world);
    const QByteArray utf16 =
        QByteArray("\xFF\xFE") + QByteArray(reinterpret_cast<const char*>(text.utf16()), text.size() * 2);
    EXPECT_EQ(read(utf16).document, world.document) << "UTF-16 with its BOM";
}

//! What the author should look at is told with its line, and the file is read all the same.
TEST(Script, ProblemsAreToldWithTheirLines)
{
    const QByteArray file = "<script>\n"                                  // 1
                            "  <page id=\"a\">\n"                         // 2
                            "    <text id=\"00ff\">X</text>\n"            // 3
                            "    <text id=\"FF\">Y</text>\n"              // 4  another text's id: the same number
                            "    <text id=\"k7f1\">Z</text>\n"            // 5  not hexadecimal
                            "    <text speeker=\"Ann\">W</text>\n"        // 6  no such attribute
                            "  </page>\n"                                 // 7
                            "  <page id=\"A\">\n"                         // 8  another page's
                            "    stray words<text>V</text>\n"             // 9  words outside a text
                            "    <bold>V</bold>\n"                        // 10 no such element
                            "  </page>\n"                                 // 11
                            "  <text>Outside a page</text>\n"             // 12 a text outside a page
                            "</script>\n";                                // 13
    const Reading r = read(file);
    using K = Problem::Kind;
    EXPECT_EQ(r.problems, (QList<Problem>{{4, K::DuplicateId},
                                          {5, K::NotAnId},
                                          {6, K::Unknown},
                                          {8, K::DuplicatePageId},
                                          {9, K::Unknown},
                                          {10, K::Unknown},
                                          {12, K::Unknown}}));
    ASSERT_EQ(r.document.pages.size(), 2);
    ASSERT_EQ(r.document.pages[0].texts.size(), 4);
    EXPECT_EQ(idOf(r.document.pages[0].texts[1]), ElementId(0xff));
    EXPECT_TRUE(r.document.pages[0].texts[3].meta.isEmpty()) << "the unknown attribute left out";
    EXPECT_EQ(r.document.pages[0].texts[3].text, QStringLiteral("W")) << "its words read all the same";
    ASSERT_EQ(r.document.pages[1].texts.size(), 1) << "only the text: the unknown element and the stray words left out";
    EXPECT_EQ(r.document.pages[1].texts[0].text, QStringLiteral("V"));

    for (const char* id : {"0", "-1", "0x7f", "8000000000000000"}) {
        const QByteArray one = QByteArray("<script><page><text id=\"") + id + "\">x</text></page></script>";
        EXPECT_EQ(read(one).problems, (QList<Problem>{{1, K::NotAnId}})) << id << ": not a positive 63-bit number";
    }
    const ElementId  largest(std::numeric_limits<qint64>::max());
    const QByteArray written = "<script><page><text id=\"" + largest.toHex().toUtf8() + "\">x</text></page></script>";
    EXPECT_EQ(idOf(read(written).document.pages[0].texts[0]), largest) << "the whole id, read back as itself";
}

//! The storyboard's colours: the chapter's, its characters' and a panel's are kept as they are written, and what is no colour is told.
TEST(Script, TheColoursAreKept)
{
    const Reading r = read(R"(<script guide-colour="#1f6fc4" place-colour="#808080"><note>n</note><character name="Mara" line="#c02020"/><character name="Tom" fill="no"/>
                              <page><panel background="#dfe8f0"/></page></script>)");
    EXPECT_TRUE(r.problems.isEmpty());
    EXPECT_EQ(valueOf(r.document.chapter, k_guideColour), "#1f6fc4");
    EXPECT_EQ(r.document.characters, (QList<Character>{{"Mara", "#c02020", {}}, {"Tom", {}, "no"}}));
    EXPECT_EQ(valueOf(r.document.pages[0].texts[0].meta, k_background), "#dfe8f0");
    EXPECT_EQ(read(write(r.document)).document, r.document);

    const Reading wrong = read("<script place-colour='grey'>\n<character line='#c02020'/>\n<character name='Mara' line='red' fill='#fff'>\n<bold/></character>\n"
                               "<character name='Mara'/>\n<page><panel background='no'/></page></script>");
    using K = Problem::Kind;
    EXPECT_EQ(wrong.problems, (QList<Problem>{{1, K::NotAMeasure}, {2, K::Unknown}, {3, K::NotAMeasure}, {3, K::NotAMeasure}, {4, K::Unknown}, {5, K::Unknown}, {6, K::NotAMeasure}}));
    EXPECT_EQ(wrong.document.characters, (QList<Character>{{"Mara", {}, {}}}));
}

//! A file Platemaker writes reads back as the document it was written from, and is written again unchanged.
TEST(Script, WhatIsWrittenReadsBackAsItself)
{
    for (const QByteArray& file : {k_example, k_world, k_everyPlace, formatExample()}) {
        const Document   first   = read(file).document;
        const QByteArray written = write(first);
        const Reading    back    = read(written);
        EXPECT_TRUE(back.error.isEmpty()) << back.error.toStdString();
        EXPECT_EQ(back.document, first) << written.toStdString();
        EXPECT_TRUE(back.problems.isEmpty());
        EXPECT_EQ(write(back.document), written);
    }
    const Reading nothing = read(write(Document{}));
    EXPECT_TRUE(nothing.error.isEmpty());
    EXPECT_EQ(nothing.document, Document{});

    Document added = read(k_example).document;
    added.pages.insert(1, Page{});
    EXPECT_EQ(read(write(added)).document, added) << "a page-box added empty and free is kept";

    // Comments as the editor sets them: added, one of several lines, changed, emptied.
    Document noted = read(k_example).document;
    EXPECT_TRUE(setComment(noted.chapter, 1, QStringLiteral(" On the chapter ")));
    EXPECT_FALSE(setComment(noted.chapter, 1, QStringLiteral("On the chapter"))) << "the same said again: no change";
    EXPECT_FALSE(setComment(noted.chapter, 3, QStringLiteral("Too far"))) << "past the next one: nothing";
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
        page.meta.append(comment(word));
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
 * \brief A panel's scene: read and written as it is, with what it shows and hides; what it cannot have is told and left
 *        out, and one with no file is none. A panel is the same without a scene as before there were any.
 */
TEST(Script, APanelsSceneIsReadAndWritten)
{
    const QByteArray scene = "      <scene file=\"kitchen.glb\" at=\"2.79 0.84 1.55\" yaw=\"-24\" pitch=\"-9\" lens=\"panorama\" sun=\"no\" occlusion=\"60\" area=\"-10% 0% 120% 90.5%\">\n"
                             "        <version of=\"Mara\">sits &amp; waits</version>\n"
                             "        <hidden>front wall</hidden>\n"
                             "        <unlit>candle</unlit>\n"
                             "      </scene>\n";
    const Reading    read1 = read("<script><page><panel gap=\"20%\"><note>n</note>" + scene + "Mara.</panel><panel><scene file='a.glb'/></panel></page></script>");
    ASSERT_TRUE(read1.error.isEmpty() && read1.problems.isEmpty());
    const Text& panel = read1.document.pages[0].texts[0];
    EXPECT_EQ(panel.text, "Mara.");
    EXPECT_EQ(panel.scene.file(), "kitchen.glb");
    EXPECT_EQ(panel.scene.versions, (QList<Scene::Version>{{"Mara", "sits & waits"}}));
    EXPECT_EQ(panel.scene.hidden, QStringList{"front wall"});
    EXPECT_EQ(panel.scene.unlit, QStringList{"candle"});
    const QByteArray bytes = write(read1.document);
    EXPECT_TRUE(bytes.contains("<note>n</note>\n" + scene + "      Mara.\n")) << bytes.constData();
    EXPECT_TRUE(bytes.contains("    <panel>\n      <scene file=\"a.glb\"/>\n    </panel>\n")) << bytes.constData();
    EXPECT_EQ(read(bytes).document, read1.document);

    const Reading wrong = read("<script><page><panel><scene file='a.glb' at='1 2' start='nowhere' takes-in='wide' occlusion='101' grid='0' area='0% 0% 0% 5%' lens='fisheye' x='1'>"
                               "<version>of nothing</version><chair/></scene><scene file='b.glb'/>Words.</panel>"
                               "<panel><scene start='low'/></panel></page></script>");
    EXPECT_EQ(wrong.problems.size(), 11) << "six values, an attribute, a version of nothing, an element, a second scene, one with no file";
    const QList<Text>& texts = wrong.document.pages[0].texts;
    EXPECT_EQ(texts[0].scene.file(), "a.glb");
    EXPECT_EQ(texts[0].scene.meta.size(), 2);
    EXPECT_TRUE(texts[0].scene.versions.isEmpty());
    EXPECT_EQ(texts[0].text, "Words.");
    EXPECT_EQ(texts[1].scene, Scene{});

    EXPECT_EQ(sceneNumbers(k_at, {1.23456, -0.0001, 3}), "1.235 0 3");
    EXPECT_EQ(sceneNumbersOf(k_sun, " -15   38 "), (QList<double>{-15, 38}));
    EXPECT_FALSE(sceneNumbersOf(k_yaw, "1e9"));
}

/**
 * \brief A panel stands before the texts said in it, in the file and in the script: it is read and written in its place
 *        with its notes, empty or not, and goes with its texts wherever it is moved, always between two panels. A text
 *        moved alone goes from panel to panel.
 */
TEST(Script, APanelGoesWithTheTextsSaidInIt)
{
    const QByteArray bytes = write(read(R"(<script>
  <page>
    <text>before</text>
    <panel><note>low sun</note>
      Mara at the table,
      seen from the door.
    </panel>
    <text>a1</text>
    <text>a2</text>
    <panel/>
    <panel>The cup.</panel>
    <text>c1</text>
  </page>
  <page><panel>Outside.</panel></page>
</script>)").document);
    const Reading again = read(bytes);
    EXPECT_TRUE(again.problems.isEmpty());
    const Document doc = again.document;
    EXPECT_EQ(write(doc), bytes);
    ASSERT_EQ(doc.pages.size(), 2);
    const QList<Text>& texts = doc.pages[0].texts;
    ASSERT_EQ(texts.size(), 7) << "an empty panel stays: it parts the texts around it";
    EXPECT_EQ(texts[1], (Text{{comment("low sun")}, QStringLiteral("Mara at the table,\nseen from the door."), true}));
    EXPECT_EQ(texts[4], (Text{{}, {}, true}));
    EXPECT_FALSE(texts[0].panel);
    EXPECT_TRUE(bytes.contains("\n    <panel/>\n    <panel>The cup.</panel>\n")) << bytes.constData();
    EXPECT_EQ(read("<script><page><panel id=\"x\">A</panel></page></script>").problems.size(), 1) << "it has no keys yet";

    // By their first letters: A the first panel, B the empty one, C the cup, O outside.
    const auto shape = [](const Page& p) {
        QString s;
        for (const Text& t : p.texts)
            s += !t.panel ? t.text.first(1) + t.text.last(1) + u' ' : (t.text.isEmpty() ? QStringLiteral("B") : t.text.startsWith(u'M') ? QStringLiteral("A") : t.text.startsWith(u'T') ? QStringLiteral("C") : QStringLiteral("O")) + u' ';
        return s.trimmed();
    };
    EXPECT_EQ(shape(doc.pages[0]), "be A a1 a2 B C c1");
    EXPECT_EQ(panelSize(doc.pages[0], 1), 3);
    EXPECT_EQ(panelSize(doc.pages[0], 4), 1);

    Document d = doc;
    EXPECT_FALSE(moveText(d, 0, 1, 0, 3)) << "onto its own text";
    EXPECT_FALSE(moveText(d, 0, 1, 0, 0)) << "above every panel: its own place, under the texts of none";
    EXPECT_TRUE(moveText(d, 0, 1, 0, 6));
    EXPECT_EQ(shape(d.pages[0]), "be B C c1 A a1 a2") << "dropped among another's texts: after them";
    EXPECT_TRUE(moveText(d, 0, 2, 0, 0));
    EXPECT_EQ(shape(d.pages[0]), "be C c1 B A a1 a2");
    EXPECT_TRUE(moveText(d, 0, 4, 1, 0));
    EXPECT_EQ(shape(d.pages[0]), "be C c1 B");
    EXPECT_EQ(shape(d.pages[1]), "A a1 a2 O") << "to another page, whole";

    using At = std::pair<int, int>;
    d = doc;
    EXPECT_EQ(stepText(d, 0, 1, true), At(0, 2));
    EXPECT_EQ(shape(d.pages[0]), "be B A a1 a2 C c1") << "past a whole panel";
    EXPECT_EQ(stepText(d, 0, 2, true), At(0, 4));
    EXPECT_EQ(shape(d.pages[0]), "be B C c1 A a1 a2");
    EXPECT_EQ(stepText(d, 0, 4, true), At(1, 0));
    EXPECT_EQ(shape(d.pages[1]), "A a1 a2 O") << "to the next page's start";
    EXPECT_EQ(stepText(d, 1, 0, false), At(0, 4)) << "and back to the end of the one before";
    EXPECT_EQ(stepText(d, 0, 4, false), At(0, 2));
    EXPECT_EQ(shape(d.pages[0]), "be B A a1 a2 C c1");
    EXPECT_EQ(stepText(d, 0, 1, false), At(-1, -1)) << "the script's first panel";
    EXPECT_EQ(stepText(d, 1, 0, true), At(-1, -1)) << "its last";

    d = doc;
    EXPECT_EQ(stepText(d, 0, 3, true), At(0, 4));
    EXPECT_EQ(shape(d.pages[0]), "be A a1 B a2 C c1") << "a text goes into the next panel";
}

/**
 * \brief The writer's layout: the declaration, the namespace and schema, each level indented, a blank line before each
 *        page; an element on one line when it holds one line and no note; a text's lines indented with it when they
 *        start alike, at the line's start when not; markup escaped; an unknown key and an empty text left out.
 */
TEST(Script, TheWriterLaysItOut)
{
    Document d;
    d.chapter = {pair("chapter", "Ch & co")};
    Page bound;
    bound.meta  = {pair("number", "1"), comment("one\n\ntwo"), pair("id", "p<1>")};
    bound.texts = {Text{{pair("id", "ab12"), pair("speaker", "Ann \"A\"")}, QStringLiteral("Hi\n\nthere")}, Text{},
                   Text{{pair("todo", "x")}, {}}, Text{{pair("speaker", "Bo")}, QStringLiteral("Bye")},
                   Text{{}, QStringLiteral("Bye <b>\n  indented")}};
    d.pages     = {bound, Page{}};

    EXPECT_EQ(write(d), R"(<?xml version="1.0" encoding="UTF-8"?>
<script xmlns="https://github.com/ShadobaDev/Platemaker-qt/script"
        xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
        xsi:schemaLocation="https://github.com/ShadobaDev/Platemaker-qt/script https://raw.githubusercontent.com/ShadobaDev/Platemaker-qt/main/docs/script.xsd"
        chapter="Ch &amp; co">

  <page number="1" id="p&lt;1&gt;">
    <note>
      one

      two
    </note>
    <text speaker="Ann &quot;A&quot;" id="ab12">
      Hi

      there
    </text>
    <text speaker="Bo">Bye</text>
    <text>
Bye &lt;b&gt;
  indented
    </text>
  </page>

  <page/>
</script>
)");

    Document kept = d;
    kept.pages[0].texts.remove(1, 2);
    kept.pages[0].texts[0].meta = {pair("speaker", "Ann \"A\""), pair("id", "ab12")};
    kept.pages[0].meta          = {pair("number", "1"), pair("id", "p<1>"), comment("one\n\ntwo")};
    EXPECT_EQ(read(write(d)).document, kept) << "the keys in their order, then the notes";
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
 * \brief A project's script lives in `scripts/<name> [<uid>].pmscript.xml`: found by its uid, left as its author
 *        wrote it until it changes, written under the project's new name after a rename (the old file removed), and
 *        a change on disk told apart from our own save and from a conflict with unsaved edits.
 */
TEST(Script, TheStoreKeepsEachScriptInItsProjectsFile)
{
    EXPECT_EQ(fileName(QStringLiteral("Chapter 1: \"The\" Bridge?\t"), QStringLiteral("proj-9a2c")),
              QStringLiteral("Chapter 1_ _The_ Bridge__ [proj-9a2c].pmscript.xml"));
    EXPECT_EQ(exportName(QStringLiteral("Chapter 1: \"The\" Bridge?\t")),
              QStringLiteral("Chapter 1_ _The_ Bridge__.pmscript.xml"));

    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString workspace = tmp.filePath(QStringLiteral("w.platemaker.json"));
    const QDir    scripts(scriptsDir(workspace));
    ASSERT_TRUE(scripts.mkpath(QStringLiteral(".")));
    const QByteArray byHand = "<script chapter=\"Chapter 1\">\r\n  <page>\r\n    <text>Hello.</text>\r\n  </page>\r\n"
                              "</script>\r\n";   // its label current
    put(scripts.filePath(QStringLiteral("Chapter 1 [proj-a].pmscript.xml")), byHand);
    put(scripts.filePath(QStringLiteral("Chapter 1 [proj-a] (2026-12-07).pmscript.xml")), "A copy.\n");

    Store store;
    QList<Store::Project> projects{{QStringLiteral("proj-a"), QStringLiteral("Chapter 1")},
                                   {QStringLiteral("proj-c"), QStringLiteral("Empty")}};
    EXPECT_TRUE(store.load(workspace, projects).isEmpty());
    ASSERT_TRUE(store.has(QStringLiteral("proj-a")));
    EXPECT_FALSE(store.has(QStringLiteral("proj-c"))) << "no file, no script";
    Document created;
    created.pages.append(Page{});
    created.pages[0].drawn = 6.4;
    store.setDocument(QStringLiteral("proj-c"), created);
    EXPECT_FALSE(store.document(QStringLiteral("proj-c")).pages[0].drawn) << "it is the picture's, and asked anew";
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
    EXPECT_EQ(contentsOf(scripts.filePath(QStringLiteral("Chapter 1 [proj-a].pmscript.xml"))), byHand)
        << "an untouched file stays as its author wrote it";

    using D = Store::OnDisk;
    const QString a = QStringLiteral("proj-a");
    EXPECT_EQ(store.onDisk(a, byHand), D::Same);
    EXPECT_EQ(store.onDisk(a, "Bye.\n"), D::Reload);
    EXPECT_FALSE(store.fileOf(projects[1])) << "no script, no file";
    ASSERT_TRUE(store.fileOf(projects[0]));
    EXPECT_EQ(store.fileOf(projects[0])->bytes, byHand) << "unchanged, it goes as its author wrote it";
    Document edited = store.document(a);
    edited.pages[0].texts[0].text = QStringLiteral("Hello!");
    store.setDocument(a, edited);
    EXPECT_TRUE(store.modified());
    const auto unsaved = store.fileOf(projects[0]);
    ASSERT_TRUE(unsaved);
    EXPECT_EQ(unsaved->name, QStringLiteral("Chapter 1 [proj-a].pmscript.xml"));
    EXPECT_EQ(read(unsaved->bytes).document.pages[0].texts[0].text, QStringLiteral("Hello!")) << "as a save would write it";
    EXPECT_EQ(contentsOf(scripts.filePath(unsaved->name)), byHand) << "and nothing is written";
    EXPECT_EQ(store.onDisk(a, "Bye.\n"), D::Conflict);
    store.acknowledge(a, "Bye.\n");
    EXPECT_EQ(store.onDisk(a, "Bye.\n"), D::Same) << "the author kept theirs: that file is known";

    projects[0].name = QStringLiteral("Prologue");
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    const QString renamed = scripts.filePath(QStringLiteral("Prologue [proj-a].pmscript.xml"));
    edited.chapter    = {pair("chapter", "Prologue")};
    EXPECT_EQ(contentsOf(renamed), write(edited)) << "its label follows the name";
    EXPECT_FALSE(QFile::exists(scripts.filePath(QStringLiteral("Chapter 1 [proj-a].pmscript.xml"))));
    EXPECT_TRUE(QFile::exists(scripts.filePath(QStringLiteral("Chapter 1 [proj-a] (2026-12-07).pmscript.xml"))))
        << "a copy is the author's";
    EXPECT_FALSE(store.modified());
    EXPECT_EQ(store.onDisk(a, write(edited)), D::Same) << "our own save";
    EXPECT_EQ(store.pathOf(workspace, a), renamed);

    // A page the strip gains is in the file at the next save; the text did not change, so nothing was edited. Its
    // page-box names it already (bound to a page the strip does not have yet): a free one would get no labels.
    edited.pages[0].meta = {pair("id", "file-1")};
    store.setDocument(a, edited);
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    projects[0].strip = Strip{{QStringLiteral("file-1")}, {}};
    projects[0].files = {QStringLiteral("p1.png")};
    EXPECT_FALSE(store.modified());
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    Document numbered = edited;
    numbered.pages[0].meta = {pair("number", "1"), pair("file", "p1.png"), pair("id", "file-1")};
    EXPECT_EQ(contentsOf(renamed), write(numbered)) << "its page-box bound to page 1";
    Document unnumbered = store.document(a);
    unnumbered.pages[0].meta = {pair("id", "file-1")};
    store.setDocument(a, unnumbered);
    EXPECT_FALSE(store.modified()) << "the labels are no edit: undoing across a save takes them away";
    EXPECT_EQ(store.onDisk(a, "Bye.\n"), D::Reload) << "nor a conflict";

    projects[0].name = QStringLiteral("Epilogue");
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    EXPECT_TRUE(QFile::exists(scripts.filePath(QStringLiteral("Epilogue [proj-a].pmscript.xml")))) << "a rename alone";
    EXPECT_FALSE(QFile::exists(renamed));

    store.reload(a, QStringLiteral("Epilogue [proj-a].pmscript.xml"),
                 "<script><page><text>Reloaded.</text></page></script>\n");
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
    EXPECT_EQ(contentsOf(QDir(scriptsDir(elsewhere)).filePath(QStringLiteral("Empty [proj-c].pmscript.xml"))),
              write(edited));
    EXPECT_EQ(findFile(scriptsDir(workspace), QStringLiteral("proj-zz")), QString());
    EXPECT_EQ(copyName(QStringLiteral("Epilogue [proj-a].pmscript.xml"), QStringLiteral("x")),
              QStringLiteral("Epilogue [proj-a] (x).pmscript.xml"));
}

/**
 * \brief A file that is no script is not read and not written over: the script read before stays, until the author
 *        changes it here; then the file is first kept beside as a copy. Mended outside, it is read again.
 */
TEST(Script, AFileThatIsNoScriptIsKeptUntilTheAuthorWritesOverIt)
{
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString workspace = tmp.filePath(QStringLiteral("w.platemaker.json"));
    const QDir    scripts(scriptsDir(workspace));
    ASSERT_TRUE(scripts.mkpath(QStringLiteral(".")));
    const QString    file   = QStringLiteral("Chapter 1 [proj-a].pmscript.xml");
    const QByteArray broken = "<script chapter=\"Chapter 1\">\n  <page>\n    <text>Hello.\n</script>\n";
    put(scripts.filePath(file), broken);

    Store                       store;
    const QList<Store::Project> projects{{QStringLiteral("proj-a"), QStringLiteral("Chapter 1")}};
    const QString               a = QStringLiteral("proj-a");
    EXPECT_TRUE(store.load(workspace, projects).isEmpty());
    EXPECT_FALSE(store.error(a).first.isEmpty());
    EXPECT_EQ(store.error(a).second, 4) << "where the reader stopped";
    EXPECT_EQ(store.document(a), Document{}) << "nothing read up to the error";
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    EXPECT_EQ(contentsOf(scripts.filePath(file)), broken) << "the author's to mend: not written over";
    ASSERT_TRUE(store.fileOf(projects[0]));
    EXPECT_EQ(store.fileOf(projects[0])->bytes, broken) << "and packed as it is";

    const QByteArray good = "<script chapter=\"Chapter 1\"><page><text>Hello.</text></page></script>\n";
    EXPECT_EQ(store.onDisk(a, good), Store::OnDisk::Reload) << "mended outside";
    store.reload(a, file, good);
    EXPECT_TRUE(store.error(a).first.isEmpty());
    ASSERT_EQ(store.document(a).pages.size(), 1);

    EXPECT_EQ(store.onDisk(a, broken), Store::OnDisk::Reload);
    store.reload(a, file, broken);
    EXPECT_EQ(store.document(a).pages[0].texts[0].text, QStringLiteral("Hello.")) << "the script read before is kept";
    EXPECT_EQ(store.onDisk(a, broken), Store::OnDisk::Same) << "told once";
    EXPECT_FALSE(store.modified());

    Document edited = store.document(a);
    edited.pages[0].texts[0].text = QStringLiteral("Hello!");
    store.setDocument(a, edited);
    EXPECT_TRUE(store.save(workspace, projects).isEmpty());
    EXPECT_TRUE(read(contentsOf(scripts.filePath(file))).error.isEmpty()) << "written over once changed here";
    // Not named by its uid: a uid's brackets would read as a wildcard's.
    const QStringList copies = scripts.entryList({QStringLiteral("* (*).pmscript.xml")}, QDir::Files);
    ASSERT_EQ(copies.size(), 1);
    EXPECT_EQ(contentsOf(scripts.filePath(copies[0])), broken) << "the broken file kept beside as a copy";
    EXPECT_TRUE(store.error(a).first.isEmpty());
}
