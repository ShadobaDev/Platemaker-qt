// The manuscript against the strip: what an arrow does to either side.

#include <gtest/gtest.h>

#include "composition.hpp"
#include "retext.hpp"

namespace {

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
