#pragma once

#include "elementid.hpp"

#include <QByteArray>
#include <QLatin1StringView>
#include <QList>
#include <QString>

#include <utility>

/**
 * \brief The chapter's manuscript as a file: its text page by page and text-box by text-box, each with the metadata
 *        that binds it to the strip.
 *
 * Pure: bytes in, a Document out, and back. What a page-box or a text-box is bound to (a strip page, a words) is
 * decided by whoever reads their keys; this file keeps every metadata line it does not know, in its place, so the
 * author's own notes and a later version's keys survive a save.
 *
 * The grammar, one line at a time:
 * - Five or more `#` and nothing else start a page-box; `+`, three or more `-` and `+` start a text-box. Only such a
 *   line can never be text.
 * - The lines right after one, up to the first blank line, are its metadata: `##` lines for a page, `+` lines for a
 *   text, and `#` lines for the chapter (the file's own first lines). Each is `key: value`, `[[comment]]`, or a note
 *   of neither form, kept as written. A line of another kind ends the block, and is text.
 * - A comment of several lines opens with the block's prefix and `[[` alone (`## [[`) and closes with the prefix and
 *   `]]` alone (`## ]]`). The lines between are the comment as written, blank ones too; only a separator ends it
 *   unclosed.
 * - Everything else is text: its line breaks and inner blank lines kept, blank lines at either end dropped. Text
 *   before any page separator is a first page-box's; text before any text separator, its page's first text-box's.
 *   A text line starting with k_textEscape is text whatever it looks like, read without it.
 * - A text-box with neither metadata nor text is dropped, so a closing separator is harmless.
 */
namespace Script {

// The keys Platemaker reads and writes, by where they stand. Keys are case-insensitive; these are read in lower case.
inline constexpr QLatin1StringView k_chapter{"chapter"};   //!< chapter: the project's name, for the reader.
inline constexpr QLatin1StringView k_page{"page"};         //!< page: its number in the strip.
inline constexpr QLatin1StringView k_file{"file"};         //!< page: its file's name.
inline constexpr QLatin1StringView k_pageId{"page-id"};    //!< page: the strip page it is bound to.
inline constexpr QLatin1StringView k_id{"id"};             //!< text: the words it is bound to, in hex.
inline constexpr QLatin1StringView k_speaker{"speaker"};   //!< text: who says it.
inline constexpr QLatin1StringView k_script{"script"};     //!< text: k_no for words kept out of the script.
inline constexpr QLatin1StringView k_no{"no"};             //!< The value of k_script that keeps words out.

//! Starts a text line that must stay text: `%t:#####` is the text `#####`, not a page separator.
inline constexpr QLatin1StringView k_textEscape{"%t:"};

//! One metadata line: a `key: value`, a `[[comment]]`, or a note (a line of neither form, kept as written).
struct Entry
{
    enum class Kind { Pair, Comment, Note };

    Kind    kind = Kind::Pair;
    QString key;     //!< A Pair's: one of the keys above in lower case, any other as written.
    QString value;   //!< A Pair's value, a Comment's text inside its brackets, a Note's line: trimmed. A
                     //!< comment of several lines keeps them as written, joined by '\n'.

    [[nodiscard]] bool operator==(const Entry& o) const { return kind == o.kind && key == o.key && value == o.value; }
};

using Entries = QList<Entry>;

//! The value of @p entries' Pair @p key (case-insensitive), the first if there are two; empty when there is none.
[[nodiscard]] QString valueOf(const Entries& entries, QLatin1StringView key);

/**
 * \brief Sets @p entries' Pair @p key to @p value: in the place of the one there (the others of that key gone), else
 *        inserted at @p first (at most the end); @p value empty, every Pair @p key goes.
 */
void setValue(Entries& entries, QLatin1StringView key, const QString& value, qsizetype first);

/**
 * \brief Sets @p entries' Comment @p nth (counted among the comments) to @p value, trimmed: a new one after them all
 *        when @p nth is their count; @p value empty, that one goes. True when @p entries changed.
 */
bool setComment(Entries& entries, qsizetype nth, const QString& value);

//! The texts of @p entries' comments, in order.
[[nodiscard]] QStringList commentsOf(const Entries& entries);

//! A text-box: one words' text and its metadata.
struct Text
{
    Entries meta;
    QString text;   //!< Its lines joined by '\n', with no blank line at either end.

    [[nodiscard]] bool operator==(const Text& o) const { return meta == o.meta && text == o.text; }
};

//! The words @p text is bound to: its `id`, a positive number in hex; none when it has no such `id`.
[[nodiscard]] ElementId idOf(const Text& text);

//! @p id as an `id` value: the whole number, in hex.
[[nodiscard]] QString idValue(ElementId id);

//! A page-box: its metadata (none for a free one, bound to no strip page yet) and its text-boxes in order.
struct Page
{
    Entries     meta;
    QList<Text> texts;

    [[nodiscard]] bool operator==(const Page& o) const { return meta == o.meta && texts == o.texts; }
};

//! A whole manuscript: the chapter's metadata, then its page-boxes.
struct Document
{
    Entries     chapter;
    QList<Page> pages;

    [[nodiscard]] bool operator==(const Document& o) const { return chapter == o.chapter && pages == o.pages; }
};

//! Something in a file the author should look at. It is read all the same.
struct Problem
{
    enum class Kind {
        MisplacedMetadata,   //!< A metadata line of another kind in a block (`##` under a text separator): read as text.
        DuplicateKey,        //!< A known key a second time in one block: the first is the one read.
        DuplicateId,         //!< A text's `id` another text has already (the same number).
        DuplicatePageId,     //!< A page's `page-id` another page has already.
        NotAnId,             //!< An `id` that is not a positive 63-bit number in hex.
        UnclosedComment,     //!< A comment's `[[` with no `]]` before the next separator: told at its `[[`.
        SeparatorInText,     //!< A separator with text right above and right below it, perhaps meant as text.
    };

    int  line = 0;   //!< In the file, from 1.
    Kind kind = Kind::MisplacedMetadata;

    [[nodiscard]] bool operator==(const Problem& o) const { return line == o.line && kind == o.kind; }
};

//! What read() makes of a file.
struct Reading
{
    Document       document;
    QList<Problem> problems;   //!< In the order of their lines.
};

//! @p bytes as a manuscript: UTF-8, or UTF-16 or UTF-32 with their BOM; any line ending (LF, CRLF, a lone CR).
[[nodiscard]] Reading read(const QByteArray& bytes);

/**
 * \brief @p document as a file: UTF-8, LF. Its entries in their order, each block closed by a blank line, separators
 *        k_separatorWidth wide; a text-box with neither metadata nor text left out. read() gives @p document back.
 *
 * A text line that would read as a separator, or starts with k_textEscape, is written after k_textEscape. A comment
 * with a line break is written over several lines; one of its lines that is a separator or its closing `]]` line
 * cannot be written, and ends it.
 */
[[nodiscard]] QByteArray write(const Document& document);

//! How wide write() makes a separator.
inline constexpr int k_separatorWidth = 36;

/**
 * \brief Moves page-box @p from to stand before the one now at @p before (after the last when @p before is the count).
 * @return Whether it moved: false for an index out of range or a drop onto its own place.
 */
bool movePage(Document& document, int from, int before);

//! Moves text-box @p text of page-box @p page into page-box @p toPage, before its text-box now at @p before, as
//! movePage() does.
bool moveText(Document& document, int page, int text, int toPage, int before);

/**
 * \brief Moves text-box @p text of page-box @p page one place @p down or up: past its page-box's end, to the nearer end
 *        of the next page-box that way.
 * @return Where it now stands (page-box, text-box); {-1, -1} when it did not move: the script's first or last text.
 */
std::pair<int, int> stepText(Document& document, int page, int text, bool down);

//! How an imported file with no text separators is divided into text-boxes.
enum class Division {
    BlankLine,   //!< At each blank line: a paragraph is a text-box.
    EachLine,    //!< At each line break: a line is a text-box.
    Whole,       //!< Not at all: each page-box's text is one text-box.
};

/**
 * \brief Whether @p document, as read, could be divided otherwise than its file says: it has no text separator (no
 *        page-box holds more than one text-box, none with metadata) and some text has a line break.
 */
[[nodiscard]] bool divisible(const Document& document);

//! Divides each text-box of @p document as @p how says; a part that is blank is no text-box.
void divide(Document& document, Division how);

//! @p bytes with each of their @p lines (counted from 1, as read() counts them) read as text: written after
//! k_textEscape. In UTF-8, with LF.
[[nodiscard]] QByteArray asText(const QByteArray& bytes, const QList<int>& lines);

}  // namespace Script
