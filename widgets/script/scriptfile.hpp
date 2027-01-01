#pragma once

#include "elementid.hpp"

#include <QByteArray>
#include <QLatin1StringView>
#include <QList>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <utility>

/**
 * \brief The chapter's manuscript as a file: its text page by page and text by text, each with the metadata that
 *        binds it to the strip.
 *
 * Pure: bytes in, a Document out, and back. The file is XML, its schema `docs/script.xsd`:
 * - `<script>` holds `<note>`s, then `<character>`s, then `<page>`s; a `<page>` holds `<note>`s, then `<panel>`s and `<text>`s; each of
 *   those holds `<note>`s, then its words. A note is the author's comment.
 * - A `<panel>` stands before the texts said in it, not around them: a Platemaker that does not know it passes over it
 *   and still reads them.
 * - A `<panel>` may hold one `<scene>` after its notes: the 3D scene it shows, and from where. It holds `<version>`s and
 *   `<hidden>`s, each a name.
 * - The keys below are the attributes of their element. Anything else (another attribute or element, words outside a
 *   `<text>` or a `<panel>`) is a Problem::Kind::Unknown: told, and left out.
 * - A `<text>`'s words, a `<panel>`'s and a `<note>`'s text keep their line breaks. Blank lines at either end are
 *   dropped; then, when every other line starts with the same spaces, those spaces are dropped (the file's indentation), and when the
 *   lines start differently, every space is kept as written. A text whose lines all start with the same spaces
 *   therefore loses them: they move no line against another.
 */
namespace Script {

// The keys Platemaker reads and writes, as the attributes of their element.
inline constexpr QLatin1StringView k_chapter{"chapter"};   //!< script: the project's name, for the reader.
// What the chapter's pages are drawn on (Storyboard::Shape), when it is not the project's first canvas profile.
inline constexpr QLatin1StringView k_pageSize{"page-size"};         //!< script: without margins, `1600x7680`.
inline constexpr QLatin1StringView k_pageMargins{"page-margins"};   //!< script: top, right, bottom, left: `300 300 300 300`.
inline constexpr QLatin1StringView k_pageDpi{"page-dpi"};           //!< script: its resolution, `300`.
// What the storyboard is drawn in (Storyboard::Colours): `#1f6fc4`. None for black.
inline constexpr QLatin1StringView k_guideColour{"guide-colour"};   //!< script: the frames and their numbers.
inline constexpr QLatin1StringView k_placeColour{"place-colour"};   //!< script: the scenes' lines, but for their characters'.
inline constexpr QLatin1StringView k_name{"name"};         //!< character: the thing it is in the scenes.
inline constexpr QLatin1StringView k_line{"line"};         //!< character: its lines' colour; none for black.
inline constexpr QLatin1StringView k_fill{"fill"};         //!< character: what it is filled with, k_no for nothing; none for white.
inline constexpr QLatin1StringView k_page{"number"};       //!< page: its number in the strip, for the reader.
inline constexpr QLatin1StringView k_file{"file"};         //!< page: its file's name, for the reader.
inline constexpr QLatin1StringView k_pageId{"id"};         //!< page: the strip page it is bound to.
inline constexpr QLatin1StringView k_speaker{"speaker"};   //!< text: who says it.
inline constexpr QLatin1StringView k_keptOut{"kept-out"};  //!< text: k_yes for words kept out of the script.
inline constexpr QLatin1StringView k_id{"id"};             //!< text: the words it is bound to, in hex.
inline constexpr QLatin1StringView k_yes{"yes"};           //!< The value of k_keptOut that keeps words out.
//! page: where it ends on the storyboard, below the lowest edge of its panels; none while it is not cut there. A
//! measure as the panels'.
inline constexpr QLatin1StringView k_cut{"cut"};
//! page: the PSD made of it to draw on, under the workspace's `templates` folder: `Chapter 02/Chapter 02_003.psd`.
inline constexpr QLatin1StringView k_template{"template"};
// A panel's frame on the storyboard (Storyboard::Frame), in per cent of the strip's width: `30%`, `-12.5%`.
inline constexpr QLatin1StringView k_gap{"gap"};           //!< panel: its top below the lowest edge above it.
//! panel: the gap the author gave it, where a cut changed k_gap: the next cut begins from it. None where it is k_gap.
inline constexpr QLatin1StringView k_ownGap{"own-gap"};
inline constexpr QLatin1StringView k_left{"left"};         //!< panel: its left edge from the strip's.
inline constexpr QLatin1StringView k_width{"width"};       //!< panel.
inline constexpr QLatin1StringView k_height{"height"};     //!< panel.
inline constexpr QLatin1StringView k_border{"border"};     //!< panel: k_no for a frame with no line drawn round it.
inline constexpr QLatin1StringView k_no{"no"};             //!< The value of k_border that draws none.
//! panel: where its frame lies among those it overlaps, a whole number: more is over, and of two the same the later one.
//! None for 0.
inline constexpr QLatin1StringView k_stack{"stack"};
inline constexpr QLatin1StringView k_background{"background"};   //!< panel: the colour behind what it shows; none for paper.
// A panel's 3D scene (Storyboard::shotOf()): its k_file, under the workspace's `scenes` folder, and the shot of it. Metres
// and degrees; the scene's z is up. All but the file may be left out.
inline constexpr QLatin1StringView k_start{"start"};          //!< scene: a shot to begin from, a word of k_starts, while there is no k_at.
inline constexpr QLatin1StringView k_at{"at"};                //!< scene: where the camera stands: `2.79 0.84 1.55`.
inline constexpr QLatin1StringView k_yaw{"yaw"};              //!< scene: which way it looks: 0 along y, 90 along x.
inline constexpr QLatin1StringView k_pitch{"pitch"};          //!< scene: above level is more.
inline constexpr QLatin1StringView k_roll{"roll"};            //!< scene.
inline constexpr QLatin1StringView k_lens{"lens"};            //!< scene: a word of k_lenses.
inline constexpr QLatin1StringView k_takesIn{"takes-in"};     //!< scene: how wide it sees, along its longer side.
inline constexpr QLatin1StringView k_verticals{"verticals"};  //!< scene: k_yes for walls that stay upright.
inline constexpr QLatin1StringView k_sun{"sun"};              //!< scene: where the sun stands and how high: `-15 38`; k_no: none.
inline constexpr QLatin1StringView k_occlusion{"occlusion"};  //!< scene: how strongly what is shut in is darkened, 1 to 100; none without it.
inline constexpr double            k_mostOcclusion = 100.0;
inline constexpr QLatin1StringView k_grid{"grid"};            //!< scene: the perspective grid drawn on it, metres to a square: `0.5`; none without it.
//! scene: what the camera takes in, on the strip: left and top from the frame's corner, width, height, each a measure as the
//! panel's. None while that is the frame.
inline constexpr QLatin1StringView k_area{"area"};
inline constexpr QLatin1StringView k_of{"of"};                //!< version: the thing it is of.
inline constexpr std::array<QLatin1StringView, 4> k_starts{QLatin1StringView("whole"), QLatin1StringView("eye"), QLatin1StringView("low"),
                                                           QLatin1StringView("above")};
inline constexpr std::array<QLatin1StringView, 3> k_lenses{QLatin1StringView("straight"), QLatin1StringView("panorama"),
                                                           QLatin1StringView("fisheye")};

//! The script's XML namespace, and where its schema is published for an editor to fetch.
inline constexpr QLatin1StringView k_namespace{"https://github.com/ShadobaDev/Platemaker-qt/script"};
inline constexpr QLatin1StringView k_schemaUrl{"https://raw.githubusercontent.com/ShadobaDev/Platemaker-qt/main/docs/script.xsd"};

//! One piece of metadata: a key's value (an attribute), or a comment (a `<note>`).
struct Entry
{
    enum class Kind { Pair, Comment };

    Kind    kind = Kind::Pair;
    QString key;     //!< A Pair's: one of the keys above.
    QString value;   //!< A Pair's value; a Comment's text, its lines joined by '\n'.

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

//! @p value, a measure in per cent (`30%`), as a fraction (0.3); none when it is no such number.
[[nodiscard]] std::optional<double> measureOf(const QString& value);
//! @p fraction as measureOf() reads it, to a hundredth of a per cent: a sixth of a pixel at 1600 px.
[[nodiscard]] QString measured(double fraction);

//! @p value of @p key, one of k_pageSize, k_pageMargins and k_pageDpi, as its whole numbers in order; none when it is not
//! written as that key's is.
[[nodiscard]] std::optional<QList<int>> pageNumbersOf(QLatin1StringView key, const QString& value);

//! @p value of @p key, one of a scene's that are numbers (its k_area's as fractions), in order; none when it is not written
//! as that key's is. A k_sun of k_no has none.
[[nodiscard]] std::optional<QList<double>> sceneNumbersOf(QLatin1StringView key, const QString& value);
//! @p numbers as sceneNumbersOf() reads them: to a millimetre (a k_grid's to a centimetre), a hundredth of a degree.
[[nodiscard]] QString sceneNumbers(QLatin1StringView key, const QList<double>& numbers);

//! Whether @p value is a colour as the script has it, `#1f6fc4`.
[[nodiscard]] bool isColour(const QString& value);

//! The texts of @p entries' comments, in order.
[[nodiscard]] QStringList commentsOf(const Entries& entries);

//! The 3D scene a panel shows. What it says of a thing it says by name.
struct Scene
{
    struct Version
    {
        QString of, version;   //!< The thing, and which of its versions is shown.

        [[nodiscard]] bool operator==(const Version& o) const { return of == o.of && version == o.version; }
    };

    Entries        meta;       //!< Its k_file and its shot, as Pairs; with no k_file there is no scene.
    QList<Version> versions;
    QStringList    hidden;     //!< The things left out.
    QStringList    unlit;      //!< The things that shine, but not in this panel.

    [[nodiscard]] QString file() const { return valueOf(meta, k_file); }
    [[nodiscard]] bool    operator==(const Scene& o) const { return meta == o.meta && versions == o.versions && hidden == o.hidden && unlit == o.unlit; }
};

/**
 * \brief A text-box: one words' text and its metadata. Or a panel: what the comic's panel shows, for the author and
 *        whoever draws or stages it, never lettered.
 *
 * The texts after a panel, to the next one or its page-box's end, are said in it. A panel is the script's alone: on the
 * strip it is drawn into its page, so nothing there is compared with it.
 */
struct Text
{
    Entries meta;
    QString text;            //!< Its lines joined by '\n', with no blank line at either end.
    bool    panel = false;   //!< A panel, its text what it shows.
    Scene   scene = {};      //!< A panel's; none in a text.

    [[nodiscard]] bool operator==(const Text& o) const
    {
        return meta == o.meta && text == o.text && panel == o.panel && scene == o.scene;
    }
};

//! The words @p text is bound to: its `id`, a positive number in hex; none when it has no such `id`.
[[nodiscard]] ElementId idOf(const Text& text);

//! A page-box: its metadata (none for a free one, bound to no strip page yet), its text-boxes and panels in order.
struct Page
{
    Entries     meta;
    QList<Text> texts;
    //! How tall the picture of the strip page it is bound to is, in widths of the strip: Script::follow() says it, for whoever
    //! shows the script now. It is the picture's, not the script's: never written to a file, and no difference between two.
    std::optional<double> drawn = std::nullopt;

    [[nodiscard]] bool operator==(const Page& o) const { return meta == o.meta && texts == o.texts; }
};

//! How a character is drawn on the storyboard, wherever a scene has it: values as the file has them, empty for the usual one.
struct Character
{
    QString name, line, fill;

    [[nodiscard]] bool operator==(const Character& o) const { return name == o.name && line == o.line && fill == o.fill; }
};

//! A whole manuscript: the chapter's metadata, its page-boxes, and how its characters are drawn.
struct Document
{
    Entries          chapter;
    QList<Page>      pages;
    QList<Character> characters = {};

    [[nodiscard]] bool operator==(const Document& o) const { return chapter == o.chapter && pages == o.pages && characters == o.characters; }
};

//! Something in a file the author should look at. It is read all the same.
struct Problem
{
    enum class Kind {
        Unknown,           //!< An element, an attribute or words the format does not have there: left out.
        DuplicateId,       //!< A text's `id` another text has already (the same number).
        DuplicatePageId,   //!< A page's `id` another page has already.
        NotAnId,           //!< A text's `id` that is not a positive 63-bit number in hex.
        NotAMeasure,       //!< A measure that measureOf(), pageNumbersOf() or sceneNumbersOf() does not read, a colour that is
                           //!< none, or a scene's word it does not have: left out.
    };

    int  line = 0;   //!< In the file, from 1.
    Kind kind = Kind::Unknown;

    [[nodiscard]] bool operator==(const Problem& o) const { return line == o.line && kind == o.kind; }
};

//! What read() makes of a file.
struct Reading
{
    Document       document;
    QList<Problem> problems;    //!< In the order of their lines.
    QString        error;       //!< Why the bytes are no script (not XML, or not a `<script>`); then nothing is read.
    int            errorLine = 0;
};

//! @p bytes as a manuscript: XML in the encoding its declaration or BOM gives, UTF-8 without either.
[[nodiscard]] Reading read(const QByteArray& bytes);

/**
 * \brief @p document as a file: UTF-8, LF, its namespace and schema named, indented by k_indent. The keys of each
 *        element in the order above, an unknown key left out; a text (not a panel) with neither metadata nor words left
 *        out.
 *        read() gives @p document back, but for the spaces every line of a text starts with (see the namespace).
 */
[[nodiscard]] QByteArray write(const Document& document);

//! How deep write() indents each level.
inline constexpr int k_indent = 2;

/**
 * \brief Moves page-box @p from to stand before the one now at @p before (after the last when @p before is the count).
 * @return Whether it moved: false for an index out of range or a drop onto its own place.
 */
bool movePage(Document& document, int from, int before);

//! How many of @p page's text-boxes from the panel at @p panel on are its: itself and the texts said in it.
[[nodiscard]] int panelSize(const Page& page, int panel);

//! Where a panel dropped before @p page's text-box @p before stands: before the next panel, or last, so that it comes
//! between two panels and takes no text of either.
[[nodiscard]] int panelPlace(const Page& page, int before);

//! Moves text-box @p text of page-box @p page into page-box @p toPage, before its text-box now at @p before, as
//! movePage() does. A panel goes with the texts said in it, to its panelPlace().
bool moveText(Document& document, int page, int text, int toPage, int before);

/**
 * \brief Moves text-box @p text of page-box @p page one place @p down or up: past its page-box's end, to the nearer end
 *        of the next page-box that way. A panel goes past a whole panel.
 * @return Where it now stands (page-box, text-box); {-1, -1} when it did not move: the script's first or last text.
 */
std::pair<int, int> stepText(Document& document, int page, int text, bool down);

}  // namespace Script
