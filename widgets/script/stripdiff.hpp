#pragma once

#include "composition.hpp"
#include "elementid.hpp"
#include "scriptfile.hpp"

#include <platemaker/models/strip_overlay.hpp>

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

/**
 * \brief The manuscript against the strip: where each page-box and text-box stands, and what an arrow does.
 *
 * The strip is the source of truth and the script its scenario. A text-box pairs with the words whose id it carries,
 * and with nothing else: no text is matched by likeness, so nothing is guessed. A page-box is bound to the strip page
 * its `page-id` names; one without a `page-id` is free, and lines up by order with the pages around it that have no
 * page-box.
 *
 * Pure: the strip comes in as a Strip, made by whoever holds the project (its words by wordsOf()).
 */
namespace Script {

//! One words on the strip, as the script sees it.
struct StripWords
{
    ElementId id;
    QString   text;   //!< Its plain text.
    QString   page;   //!< The uid of the page its object is anchored to: a removed page's while the object waits.
    QString   object;   //!< The uid of the object it is on: where the strip shows it.
};

//! The strip as the script sees it.
struct Strip
{
    QStringList       pages;   //!< Its pages' uids, in order.
    QList<StripWords> words;   //!< Every words, in reading order.
    //! How tall each page is, in widths of the strip; none for a picture that cannot be read. Empty when it was not asked.
    QList<std::optional<double>> heights = {};
};

/**
 * \brief The words of @p overlays, in reading order: page by page in @p pages' order, then the objects waiting on a
 *        removed page; on a page, object by object from the top, then from the left; in an object, wordsInOrder().
 *        An object with no composition (a raster) has none.
 */
[[nodiscard]] QList<StripWords> wordsOf(const QStringList&                                   pages,
                                        const std::vector<Platemaker::Models::StripOverlay>& overlays,
                                        const Composition::Map&                              compositions);

//! Where a page-box stands.
struct PageState
{
    enum class Binding {
        Bound,       //!< Its `page-id` names a strip page.
        Waiting,     //!< Its `page-id` names a removed page: it waits, as the page's objects do.
        Tentative,   //!< Free, lined up by order with a strip page that has no page-box: a hint, nothing compared.
        Unplaced,    //!< Free, with no such page left for it: more pages in the script than in the art.
    };

    Binding binding = Binding::Unplaced;
    int     page    = -1;   //!< In Strip::pages, when Bound or Tentative.

    [[nodiscard]] bool operator==(const PageState& o) const { return binding == o.binding && page == o.page; }
};

//! What sets a text-box apart from its words; none of it is *in step*, nor is there anything to settle (settled()).
enum TextFlag : unsigned {
    ScriptOnly  = 1U << 0,   //!< It carries no id, or one an earlier text-box has: the script's alone.
    Gone        = 1U << 1,   //!< Its id is on no words of the strip.
    Excluded    = 1U << 2,   //!< `script: no`: its words are kept out of the script.
    TextDiffers = 1U << 3,
    PageDiffers = 1U << 4,   //!< Its words' page is on the strip, and its page-box is another page's.
    Waiting     = 1U << 5,   //!< Its words wait on a removed page, or its page-box has no page: not compared.
    Panel       = 1U << 6,   //!< A panel: the script's alone, never compared.
};

//! Whether a text-box with these TextFlag asks nothing of the author: in step, kept out on purpose, or a panel.
[[nodiscard]] constexpr bool settled(unsigned flags) { return (flags & ~unsigned(Excluded | Panel)) == 0; }

//! Where a text-box stands.
struct TextState
{
    unsigned flags = 0;    //!< TextFlag; 0 is in step.
    int      words = -1;   //!< In Strip::words, when paired.

    [[nodiscard]] bool operator==(const TextState& o) const { return flags == o.flags && words == o.words; }
};

//! The script against the strip, one entry for each of the script's page-boxes and text-boxes.
struct Comparison
{
    QList<PageState>        pages;       //!< As Document::pages.
    QList<QList<TextState>> texts;       //!< As each page's texts.
    QList<int>              stripOnly;   //!< The words no text-box carries, in Strip::words, in reading order.
};

[[nodiscard]] Comparison compare(const Document& script, const Strip& strip);

/**
 * \brief The text-boxes (page-box, text-box) of @p c that stand for what is picked on @p strip: the words @p words when
 *        picked alone (none: they are not), else every words of the objects @p objects.
 */
[[nodiscard]] QList<std::pair<int, int>> pickedTexts(const Comparison& c, const Strip& strip,
                                                     const QStringList& objects, ElementId words);

/**
 * \brief Makes @p script follow @p strip's pages, as the view always shows it: bound page-boxes in the strip's order,
 *        an empty bound page-box for every strip page no page-box is bound or lined up with (in its place among
 *        them; one lined up keeps its page open for bind()), and in every page-box the text-boxes whose words are on the
 *        strip in reading order, those of a panel among themselves: a text stays in its panel.
 *
 * What is bound to nothing (a free or waiting page-box, a text-box of the script's own) keeps its place after the one
 * it followed. Page numbers follow from the order and are not written here. Each page-box is told how tall its page is
 * (Page::drawn), or that nobody said.
 */
void follow(Document& script, const Strip& strip);

/**
 * \brief @p script with what a reader of its file is told and Platemaker never reads back: the chapter's name
 *        (`chapter`), and each page-box's page number and file name (`page`, `file`, from @p fileNames) while it is
 *        bound to a strip page; a free page-box has neither, lined up with a page or not.
 */
[[nodiscard]] Document labelled(Document script, const Strip& strip, const QString& chapter,
                                const QStringList& fileNames);

/**
 * \brief → on the text-box @p text of page-box @p page: the script takes what the strip says.
 *
 * A text-box of the script's own, gone or excluded is removed. Otherwise it takes its words' text and, when the page
 * differs, moves into the page-box bound to its words' page, in reading order: a new one in its place when none is
 * (a free page-box lined up with that page stays free). @return Whether the script changed.
 */
bool toScript(Document& script, const Strip& strip, int page, int text);

/**
 * \brief → on the strip's words @p words, which no text-box carries: a text-box for it, with its id and text, in its
 *        page's page-box in reading order, as toScript() finds or makes it. @return false when a text-box carries
 *        it already, or its page is gone from the strip and no page-box waits for it.
 */
bool addToScript(Document& script, const Strip& strip, int words);

/**
 * \brief ← on the strip's words @p words, which no text-box carries: kept out of the script, as a text-box with its
 *        id, `script: no` and no text, placed as addToScript() places one.
 */
bool keepOutOfScript(Document& script, const Strip& strip, int words);

//! What ← asks of the strip for one words: its text, its page, or both.
struct StripChange
{
    ElementId              words;
    std::optional<QString> text;   //!< Given by Script::retext(), so its lettering stays where its characters are.
    std::optional<QString> page;   //!< The uid of the page its object is anchored to.
};

/**
 * \brief ← on the text-box @p text of page-box @p page, when its text or its page differs: what the strip is to take.
 *        Nothing in any other state; a text-box with no words is given a balloon elsewhere. A page-box with no strip
 *        page (waiting) moves no object.
 */
[[nodiscard]] std::optional<StripChange> toStrip(const Document& script, const Strip& strip, int page, int text);

/**
 * \brief ← on the text-box @p text of page-box @p page that has no words on the strip (of its own, or gone): the uid of
 *        the page a new balloon for it goes on, its page-box's. None in any other state, for a text-box kept out of
 *        the script, or on a page-box not bound to a strip page: a free one waits for its page.
 */
[[nodiscard]] std::optional<QString> balloonPage(const Document& script, const Strip& strip, int page, int text);

//! The text-box @p text of page-box @p page carries @p id from now on: bound to those words.
void setId(Document& script, int page, int text, ElementId id);

/**
 * \brief The strip pages the free page-box @p box may be bound to: those no page-box is bound to, or only an empty one;
 *        the one it lines up with first. None for a page-box that is not free.
 */
[[nodiscard]] QList<int> pagesToBind(const Document& script, const Strip& strip, int box);

/**
 * \brief The free page-boxes strip page @p page may take (pagesToBind() seen from the page): the one lined up with it
 *        first. None for a page a page-box with text is bound to.
 */
[[nodiscard]] QList<int> boxesToBind(const Document& script, const Strip& strip, int page);

/**
 * \brief *Bind to page…* / *Bind a script page…*: the free page-box @p box bound to strip page @p page, taking the place
 *        of the empty page-box bound to it, if any. Only the author's act binds a free page-box. @return Whether
 *        pagesToBind() allowed it.
 */
bool bind(Document& script, const Strip& strip, int box, int page);

/**
 * \brief *All* into the script: every text-box whose text or page differs, of its own or gone, resolved by toScript(),
 *        and a text-box added for every strip-only words that has a page-box. @return How many it changed.
 */
int allToScript(Document& script, const Strip& strip);

//! *All* onto the strip: what toStrip() asks for every text-box whose text or page differs, in the script's order.
[[nodiscard]] QList<StripChange> allToStrip(const Document& script, const Strip& strip);

}  // namespace Script
