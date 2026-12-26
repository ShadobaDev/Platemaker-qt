#pragma once

#include "cutting.hpp"

#include <QFont>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QSize>
#include <QString>
#include <QStringList>

#include <utility>

/**
 * \brief The PSD files a chapter's pages are drawn on: which file is whose, what each was made from, and the guide in it.
 *
 * A page-box says which file is its own (Script::k_template). What the file was made from is kept beside it, in
 * k_records, so that one made from another storyboard than there is now can say what changed. Lost, it costs only that:
 * nothing is read back from it into the storyboard.
 */
namespace Storyboard {

//! The files' folder in the workspace's, one folder a chapter in it.
inline constexpr QLatin1StringView k_templatesFolder{"templates"};
//! In each chapter's folder: what its files were made from.
inline constexpr QLatin1StringView k_records{"made-from.json"};

/**
 * \brief The file of each page of pagesOf(@p script), under the templates folder: the one it has, or the one it would get,
 *        `<stem>/<stem>_003.psd`.
 *
 * Numbered on from the page before. One put in between two that have theirs is `_003b`: a file already in a drawing
 * program keeps its name.
 */
[[nodiscard]] QStringList templatesFor(const Script::Document& script, const QString& stem);

//! What @p page's file shows, its sizes in pixels of a strip @p width wide: @p canvas, which says everything of the canvas
//! itself, and the panels with their words. Their numbers are not in it: a panel added on an earlier page changes nothing here.
[[nodiscard]] QJsonObject contentsOf(const Script::Document& script, const Page& page, int width, const QString& canvas);

//! How two of contentsOf() differ.
struct Changes
{
    bool       canvas = false;
    bool       count  = false;   //!< There are more panels, or fewer.
    QList<int> panels;           //!< Those that changed, counted on the page from 0.

    [[nodiscard]] bool any() const { return canvas || count || !panels.isEmpty(); }
};
[[nodiscard]] Changes changesOf(const QJsonObject& was, const QJsonObject& now);

//! What is known of a file made: whose it is, its bytes then, what they show.
struct Record
{
    QString     project;   //!< Its uid.
    QString     sha256;
    QJsonObject contents;
};
using Records = QHash<QString, Record>;   //!< By the file's name.
[[nodiscard]] Records readRecords(const QString& folder);   //!< Empty when there are none, or they cannot be read.
[[nodiscard]] bool    writeRecords(const QString& folder, const Records& records);

//! @p path in @p folder, or the first beside it no file has: `name (2).psd`.
[[nodiscard]] QString freeBeside(const QString& folder, const QString& path);

//! A page's file as the Storyboard page tells of it.
struct PageFile
{
    enum class State {
        NotMade,
        UpToDate,
        Outdated,   //!< Made from another storyboard than there is now, or from one not known.
        Missing,    //!< Made, and not there any more.
        Drawn,      //!< The page is in the strip.
    };
    State   state = State::NotMade;
    QString why;       //!< Outdated: what changed.
    QString path;      //!< Under the templates folder.
    QString profile;   //!< The canvas profile it is made with; empty when that is made with it.

    //! Whether it is made unless the author says otherwise.
    [[nodiscard]] bool wanted() const { return state != State::UpToDate && state != State::Drawn; }
};

//! The guide on @p page: its panels as the Storyboard page draws them, on a canvas of @p shape's margins, transparent but
//! for them. RGBA, alpha not premultiplied. @p page is cut.
[[nodiscard]] QImage guideOf(const Script::Document& script, const Page& page, const Shape& shape, const QFont& font);

//! Pages of the strip that are none of the storyboard's.
struct Misfits
{
    int        tooMany = 0;   //!< How many pages more there are.
    QList<int> sizes;         //!< Those of a size no page of the storyboard has.

    [[nodiscard]] bool any() const { return tooMany > 0 || !sizes.isEmpty(); }
};
/**
 * \brief Compares the pages drawn (@p strip: each page's id and its picture's size) with the storyboard's, by their number
 *        and sizes alone. Which is which is the author's to say.
 *
 * Fewer pages are no misfit: a chapter is drawn a page at a time. A page whose texts are in no panel was never in the
 * storyboard and is not compared, nor is anything while a page is not cut.
 */
[[nodiscard]] Misfits misfitsOf(const Script::Document& script, const Shape& shape, const QList<std::pair<QString, QSize>>& strip);

}  // namespace Storyboard
