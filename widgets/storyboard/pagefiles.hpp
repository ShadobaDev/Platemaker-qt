#pragma once

#include "cutting.hpp"
#include "sceneview.hpp"

#include <QFont>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>

#include <functional>
#include <utility>
#include <vector>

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
//! itself, and the panels with what they show and their scenes. Neither their words nor their numbers are in it: the words are not
//! on the file, and a panel added on an earlier page changes nothing here. @p bytesOf tells a scene's file from what it was before, by its name: its hash.
[[nodiscard]] QJsonObject contentsOf(const Script::Document& script, const Page& page, int width, const QString& canvas,
                                     const std::function<QString(const QString& scene)>& bytesOf = {});

//! How two of contentsOf() differ.
struct Changes
{
    bool       canvas = false;
    bool       colours = false;  //!< What the guide or the scenes are drawn in, but for a panel's own background.
    bool       count  = false;   //!< There are more panels, or fewer.
    bool       frames = false;   //!< A frame stands elsewhere on the page, or is of another size.
    QList<int>  panels;          //!< Those whose frame or description changed, counted on the page from 0,
    QList<int>  views;           //!< and those that only show their scene otherwise.
    QStringList scenes;          //!< The scenes whose files changed.

    [[nodiscard]] bool any() const { return canvas || colours || count || !panels.isEmpty() || !views.isEmpty() || !scenes.isEmpty(); }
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
    bool    reframed = false;   //!< Outdated, and by its frames: they may be better cut otherwise.
    QString path;      //!< Under the templates folder.
    QString profile;   //!< The canvas profile it is made with; empty when that is made with it.
    QString picture;   //!< Drawn: its file's name.

    //! Whether it is made unless the author says otherwise.
    [[nodiscard]] bool wanted() const { return state != State::UpToDate && state != State::Drawn; }
};

//! The pages of @p before, by their numbers there, that are no page of @p after: other panels, or another height.
[[nodiscard]] QList<int> pagesUnlike(const Script::Document& before, const Script::Document& after, int width);
//! The pages of @p before, by their numbers there, whose file is not what @p after has on its page, or has no page there.
[[nodiscard]] QList<int> filesUnlike(const Script::Document& before, const Script::Document& after, int width);

//! The guide on @p page: its panels as the Storyboard page draws them, on a canvas of @p shape's margins, transparent but
//! for them. RGBA, alpha not premultiplied. @p page is cut. Scenes are not on it but on layers of their own (sceneLayerOf());
//! a panel whose scene is among @p unread says in words what it shows. What is under another frame is not on it.
[[nodiscard]] QImage guideOf(const Script::Document& script, const Page& page, const Shape& shape, const QFont& font, const QStringList& unread = {});

/**
 * \brief A panel's scene on a page's file: more of it than the frame shows, for one who draws the frame otherwise, under a
 *        mask that leaves the frame of it.
 */
struct SceneLayer
{
    QRect              place;   //!< On the canvas.
    QImage             image;   //!< RGBA, alpha not premultiplied; of the place's size.
    QImage             characters;   //!< The same for another layer over it, under the same mask; null when there is none.
    std::vector<uchar> mask;    //!< A byte to a pixel of the image: 255 in the frame, 0 round it and where another frame is over it.
};
//! The scene of the panel @p placed on @p page, seen in @p model, on the panel's background; without a model that alone. @p page is cut.
//! With @p apart its characters are apart: partedPictureOf().
[[nodiscard]] SceneLayer sceneLayerOf(const Script::Document& script, const Placed& placed, const Page& page, const Shape& shape,
                                      const glbsketch::Scene* model, bool apart);

//! What a chapter's storyboard is drawn on: its page, and how tall each of the pages it is cut into is, without the margins.
struct Chapter
{
    Shape      page;
    QList<int> heights;
};
//! Whether the canvas @p canvas is one of a storyboard, as a cut makes them, that is not needed any more: @p chapters have its
//! width and margins, but neither they nor the pages of the strips (@p strip, margins included) have its size.
[[nodiscard]] bool isLeftOver(const Shape& canvas, const QList<Chapter>& chapters, const QList<QSize>& strip);

//! Pages of the strip that are none of the storyboard's.
struct Misfits
{
    int        tooMany = 0;   //!< How many pages more there are.
    QList<int> heights;       //!< Those as tall as no page of the storyboard.

    [[nodiscard]] bool any() const { return tooMany > 0 || !heights.isEmpty(); }
};
/**
 * \brief Compares the pages drawn (@p strip: each page's id and how tall it is without its margins, in widths of the strip) with the
 *        storyboard's, by their number and heights alone. Which is which is the author's to say, and so is the canvas each is drawn on.
 *
 * Fewer pages are no misfit: a chapter is drawn a page at a time. A page whose texts are in no panel was never in the
 * storyboard and is not compared, nor is one before the storyboard's first, drawn before it was begun. Nothing is while a page is
 * not cut. @p script follows the strip, its pages as tall as they were planned: not told how tall their pictures are.
 */
[[nodiscard]] Misfits misfitsOf(const Script::Document& script, const Shape& shape, const QList<std::pair<QString, std::optional<double>>>& strip);

}  // namespace Storyboard
