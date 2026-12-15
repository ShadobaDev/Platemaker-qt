// What is selected: objects in pick order, a balloon's tails by their element ids, and what each makes the
// selection. QtCore only, so tested without a scene.

#include <gtest/gtest.h>

#include "objects/selection.hpp"

using StripEdit::ElementRef;
using StripEdit::SelectionModel;
using StripEdit::Subject;

namespace {

//! Element @p value: a selection only compares ids, so small fixed ones read best.
ElementId e(qint64 value)
{
    return ElementId(value);
}

//! Two balloons, "a" with tails 3 and 4 and words 5, "b" with tail 7; and a picture "p" with none.
bool exists(const QString& object, ElementId element)
{
    if (element.isNull())
        return object == "a" || object == "b" || object == "p";
    return (object == "a" && (element == e(3) || element == e(4) || element == e(5))) || (object == "b" && element == e(7));
}

} // namespace

TEST(Selection, ObjectsKeepTheirPickOrderAndTheLastIsThePrimary)
{
    SelectionModel s;
    s.select({"b", "a", "b", "gone"}, {}, exists);
    EXPECT_EQ(s.objects(), (QStringList{"b", "a"}));
    EXPECT_EQ(s.primary(), "a");
    EXPECT_EQ(s.subject(), Subject::Overlay);
    EXPECT_EQ(s.subjectCount(), 2);
}

TEST(Selection, OneTailAloneIsATailAndItsBalloonOnlyCarriesIt)
{
    SelectionModel s;
    s.select({}, {{"a", e(4)}}, exists);
    EXPECT_EQ(s.subject(), Subject::Tail);
    EXPECT_EQ(s.single(), (ElementRef{"a", e(4)}));
    EXPECT_EQ(s.objects(), QStringList{"a"});   // on the canvas, for its handles
    EXPECT_EQ(s.carriers(), QStringList{"a"});  // but not a subject
    EXPECT_EQ(s.subjectCount(), 1);
}

TEST(Selection, ATailWithAnythingElseIsASet)
{
    SelectionModel s;
    s.select({"a"}, {{"a", e(3)}}, exists);   // its own balloon picked too: still the one tail, carried by nothing
    EXPECT_EQ(s.subject(), Subject::Tail);
    EXPECT_TRUE(s.carriers().isEmpty());

    s.select({"b"}, {{"a", e(3)}}, exists);   // another object
    EXPECT_EQ(s.subject(), Subject::Overlay);
    EXPECT_EQ(s.single(), ElementRef());
    EXPECT_EQ(s.subjectCount(), 2);

    s.select({}, {{"a", e(3)}, {"b", e(7)}}, exists);   // two tails
    EXPECT_EQ(s.subject(), Subject::Overlay);
    EXPECT_EQ(s.carriers(), (QStringList{"a", "b"}));
    EXPECT_EQ(s.subjectCount(), 2);
}

TEST(Selection, WhatIsGoneDropsOutAndTheRestStays)
{
    SelectionModel s;
    s.select({"p"}, {{"a", e(3)}, {"a", e(9)}, {"a", e(3)}, {"c", e(1)}}, exists);
    EXPECT_EQ(s.elements(), QList<ElementRef>{(ElementRef{"a", e(3)})});
    EXPECT_EQ(s.objects(), (QStringList{"p", "a"}));

    // Selecting what was picked again keeps it, the carrier still only a carrier.
    s.select(s.picked(), s.elements(), exists);
    EXPECT_EQ(s.elements(), QList<ElementRef>{(ElementRef{"a", e(3)})});
    EXPECT_EQ(s.objects(), (QStringList{"p", "a"}));
    EXPECT_EQ(s.carriers(), QStringList{"a"});
}

TEST(Selection, TheStripOrAPageIsOneOfAKind)
{
    SelectionModel s;
    s.select({"a"}, {{"b", e(7)}}, exists);
    s.selectPage("page-2");
    EXPECT_EQ(s.subject(), Subject::Page);
    EXPECT_EQ(s.page(), "page-2");
    EXPECT_TRUE(s.objects().isEmpty());
    EXPECT_TRUE(s.elements().isEmpty());

    s.selectStrip();
    EXPECT_EQ(s.subject(), Subject::Strip);
    EXPECT_TRUE(s.page().isEmpty());

    s.select({}, {}, exists);
    EXPECT_EQ(s.subject(), Subject::None);
}

TEST(Selection, WordsArePickedAloneTheirObjectCarryingThem)
{
    SelectionModel s;
    s.selectWords({"a", e(5)}, exists);
    EXPECT_EQ(s.subject(), Subject::Words);
    EXPECT_EQ(s.words(), (ElementRef{"a", e(5)}));
    EXPECT_EQ(s.objects(), QStringList{"a"});   // on the canvas, its grips and its frames
    EXPECT_EQ(s.carriers(), QStringList{"a"});  // but not a subject: Delete takes the words
    EXPECT_TRUE(s.elements().isEmpty());
    EXPECT_EQ(s.primary(), "a");
    EXPECT_EQ(s.subjectCount(), 1);

    s.select({"a"}, {}, exists);   // anything else picked: no words
    EXPECT_EQ(s.subject(), Subject::Overlay);
    EXPECT_EQ(s.words(), ElementRef());

    s.selectWords({"a", e(9)}, exists);   // gone: nothing
    EXPECT_EQ(s.subject(), Subject::None);
    EXPECT_TRUE(s.objects().isEmpty());

    // A body is picked alone the same way, and is not taken for words.
    s.selectBody({"a", e(5)}, exists);
    EXPECT_EQ(s.subject(), Subject::Body);
    EXPECT_EQ(s.body(), (ElementRef{"a", e(5)}));
    EXPECT_EQ(s.words(), ElementRef());
    EXPECT_EQ(s.carriers(), QStringList{"a"});
    EXPECT_EQ(s.subjectCount(), 1);
    s.selectWords({"a", e(5)}, exists);
    EXPECT_EQ(s.body(), ElementRef());

    // ...and a mask, which is neither.
    s.selectMask({"a", e(5)}, exists);
    EXPECT_EQ(s.subject(), Subject::Mask);
    EXPECT_EQ(s.mask(), (ElementRef{"a", e(5)}));
    EXPECT_EQ(s.body(), ElementRef());
    EXPECT_EQ(s.carriers(), QStringList{"a"});
    EXPECT_EQ(s.subjectCount(), 1);
    s.selectBody({"a", e(5)}, exists);
    EXPECT_EQ(s.mask(), ElementRef());
}
