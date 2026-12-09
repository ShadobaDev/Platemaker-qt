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
 * with the other's); a text replaced by another is two texts, each only on its side. Page-boxes pair the same way, by `page-id` and then in
 * order, and a text-box pairs in order only within its page's pair. A file with one page-box and no `page-id` (no
 * page separators) has no page: its text-boxes pair across the whole script.
 *
 * A text-box the project takes keeps the import's order: it lands after the project's text-box paired with the last
 * one before it, and before the one paired with the next. Only a copy goes anywhere.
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

/**
 * \brief The project's page-boxes the imported text-box @p text of page-box @p page may land on, first and last:
 *        from the page of the project's text-box paired with the last imported one before it, to the page of the one
 *        paired with the next. {-1, -1} for a text-box that has a pair, or a project with no page-box.
 */
[[nodiscard]] std::pair<int, int> landing(const Document& project, const Document& imported, int page, int text);

/**
 * \brief ← on an imported text-box: the project's script takes it. One with a pair gives it its text, and, when the
 *        page differs, moves it to its page-box's pair if landing() allows. One without lands as a copy, its
 *        metadata with it, on its page-box's pair if landing() allows, otherwise on the first page landing() allows.
 *        @return Whether the project's script changed.
 */
bool take(Document& project, const Document& imported, int page, int text);

/**
 * \brief *All ←*: the project's script made the file's, as far as the order allows. Every text-box only the project
 *        has goes, then every imported one is taken (take()), in order, again until nothing more changes: a pair
 *        moved to its page may let one before it move too. @return How many text-boxes changed: taken, given
 *        their text or page, or removed.
 */
int takeAll(Document& project, const Document& imported);

/**
 * \brief An imported text-box with no pair dragged onto the project's page-box @p onto: taken there, if landing()
 *        allows it. On the page of the one before it, it lands right after that one; elsewhere, first in the page.
 */
bool takeOnto(Document& project, const Document& imported, int page, int text, int onto);

/**
 * \brief Copy: an imported text-box's text and metadata, without its `id`, at the end of the project's page-box
 *        @p onto, whatever the order. It belongs to no words, so it may stand anywhere.
 */
bool copyOnto(Document& project, const Document& imported, int page, int text, int onto);

}  // namespace Script
