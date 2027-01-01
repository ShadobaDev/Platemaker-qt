#pragma once

#include "scriptfile.hpp"

#include <QList>

#include <utility>

/**
 * \brief An imported manuscript against the project's: what of it the project's script takes, and where.
 *
 * The imported file is only read; every arrow changes the project's script. Its text-boxes pair with the project's
 * in one sequence, in order: by `id` where both carry the same one, otherwise by an equal text; what stands between
 * two pairs is then paired in order, but only a text rewritten (its text differs, sharing at least half its words
 * with the other's); a text replaced by another is two texts, each only on its side. Page-boxes pair by their `id`,
 * and one without a pair by its texts: with the project's page-box that holds the most of them (paired by `id` or
 * an equal text), when no other holds as many; never by order, which would guess. A text-box pairs in order only
 * within its page's pair. A file with one page-box and no `id` has no page: its text-boxes
 * pair across the whole script. A page-box only in the file is placed whole (takePage()) before its texts can land: into a page of
 * the strip nobody wrote for yet, where there is one (pageFills()), else as a page-box of its own; or merged into one the author says (mergePage()).
 *
 * A text-box the project takes keeps the import's order: it lands after the project's text-box paired with the last
 * one before it, past the project's text-boxes alone there (the script's own stay above what the file brings), and
 * before the one paired with the next. Only a copy goes anywhere.
 *
 * A panel is one of the text-boxes, paired with a panel only. A text that lands does not pass into a panel only the
 * project has: it is said in the panel of the text before it.
 *
 * Pure, like the file it reads.
 */
namespace Script {

//! A text-box: its page-box and its place in it.
struct Address
{
    int page = -1;
    int text = -1;

    [[nodiscard]] bool isNull() const { return page < 0; }
    [[nodiscard]] bool operator==(const Address& o) const { return page == o.page && text == o.text; }
};

//! Where an imported text-box stands against the project's script.
struct ImportPair
{
    Address project;               //!< The text-box it pairs with; null when only the import has it.
    bool    textDiffers = false;
    bool    pageDiffers = false;   //!< Its pair stands on another page than its page-box's pair.

    [[nodiscard]] bool operator==(const ImportPair& o) const
    {
        return project == o.project && textDiffers == o.textDiffers && pageDiffers == o.pageDiffers;
    }
};

//! The import against the project's script.
struct ImportComparison
{
    QList<int>               pages;     //!< For each imported page-box, the project's it pairs with, or -1.
    QList<QList<ImportPair>> texts;     //!< For each imported text-box.
    QList<QList<Address>>    project;   //!< For each of the project's text-boxes, the imported one it pairs with:
                                        //!< null when only the project has it.
};

[[nodiscard]] ImportComparison compareImport(const Document& project, const Document& imported);

//! Whether @p imported has no pages of its own (one page-box, no `id`): its texts pair across the whole script.
[[nodiscard]] bool noPages(const Document& imported);

//! One row of the two sides laid level: a pair of page-boxes, or one side's page-box standing alone.
struct PageRow
{
    int project  = -1;   //!< The project's page-box, or -1: only the file has this row.
    int imported = -1;   //!< The file's page-box, or -1: only the project has this row.

    [[nodiscard]] bool operator==(const PageRow& o) const { return project == o.project && imported == o.imported; }
};

/**
 * \brief The page-boxes of @p project and @p imported in rows, top to bottom, each side in
 *        its order. A file's page-box with no pair stands where takePage() would put it: right after the row of its
 *        previous page-box once a pair stood above it, else after the project's page-boxes above the next pair (all
 *        of them, when no pair follows); one that would fill a page-box (pageFills()) is level with it. A pair out of order (its project page-box already passed) is two rows, each
 *        alone. A file with no pages has no page-box to lay level: the project's alone.
 */
[[nodiscard]] QList<PageRow> pageRows(const Document& project, const Document& imported);

/**
 * \brief The project's page-boxes the imported text-box @p text of page-box @p page may land on, first and last:
 *        from the page of the project's text-box paired with the last imported one before it, to the page of the one
 *        paired with the next. {-1, -1} for a text-box that has a pair, or a project with no page-box.
 */
[[nodiscard]] std::pair<int, int> landing(const Document& project, const Document& imported, int page, int text);

/**
 * \brief Where ← puts the imported text-box @p text of page-box @p page, which has no pair: the project's page-box,
 *        and the place in it. Null for one with a pair, or none allowed (landing()), or whose page-box is only in
 *        the file.
 */
[[nodiscard]] Address landsAt(const Document& project, const Document& imported, int page, int text);

/**
 * \brief ← on an imported text-box: the project's script takes it. One with a pair gives it its text, and, when the
 *        page differs, moves it to its page-box's pair if landing() allows. One without lands as a copy, its
 *        metadata with it, where landsAt() says. @return Whether the project's script changed.
 */
bool take(Document& project, const Document& imported, int page, int text);

/**
 * \brief The project's page-box ← fills with the imported page-box @p page, only in the file: an empty one that stands for a page of
 *        the strip, between the pairs of the file's page-boxes before it and after it. The file's page-boxes alone there fill them in order.
 *        -1 for none, for one with a pair or no texts, or a file with no pages.
 */
[[nodiscard]] int pageFills(const Document& project, const Document& imported, int page);

/**
 * \brief Where ← puts the imported page-box @p page, only in the file, when it fills none (pageFills()): before which of the project's page-boxes (its
 *        count: at the end). After the pair of the nearest imported page-box before it that has one, else before
 *        the pair of the nearest after it, else at the end (where pageRows() shows it). -1 for one with a pair, or
 *        whose texts the script has all, or a file with no pages.
 */
[[nodiscard]] int pageLandsAt(const Document& project, const Document& imported, int page);

/**
 * \brief ← on an imported page-box only in the file, or its drag: the project's script takes it whole, its texts
 *        with it, free (without its `id`), before the project's page-box @p before; by default (-1) into the one it fills
 *        (pageFills()), else where pageLandsAt() says. @return Whether it was taken.
 */
bool takePage(Document& project, const Document& imported, int page, int before = -1);

/**
 * \brief The imported page-box @p page merged into the project's @p onto, whole or not at all: its texts and panels land there in
 *        order, below what the script has of its own, those with a pair give it the file's text and come to it, and its notes come with
 *        it. The project's page-box stays what it is: its `id`, its file, and its cut when it has texts.
 * @return The first of its text-boxes the file's order lets not land there, the project's script then as it was; -1 when it is merged.
 */
int mergePage(Document& project, const Document& imported, int page, int onto);

/**
 * \brief *All ←*: all the file says, into the project's script, as far as the order allows; what only the project has
 *        stays. Every page-box only in the file is placed (takePage()), then every imported text-box is taken
 *        (take()), in order, again until nothing more changes: a pair moved to its page may let one before it move
 *        too. @return How many text-boxes changed: taken, given their text or page, or come with a page-box.
 */
int takeAll(Document& project, const Document& imported);

/**
 * \brief An imported text-box with no pair dropped onto the project's page-box @p onto: taken there, if landing()
 *        allows it, before the project's text-box @p before, moved as little as the order needs: no higher than
 *        right after the pair of the one before it, no lower than the next pair. With no place asked (-1), as low
 *        as that: past the project's text-boxes alone there. One whose page-box is only in the file merges its
 *        page-box into @p onto: the two pair by the texts they share (compareImport()).
 */
bool takeOnto(Document& project, const Document& imported, int page, int text, int onto, int before = -1);

/**
 * \brief Copy: an imported text-box's text and metadata, without its `id`, at the end of the project's page-box
 *        @p onto, whatever the order. It belongs to no words, so it may stand anywhere.
 */
bool copyOnto(Document& project, const Document& imported, int page, int text, int onto);

}  // namespace Script
