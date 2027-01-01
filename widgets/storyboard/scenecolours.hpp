/**
 * \file widgets/storyboard/scenecolours.hpp
 * \brief The colours a storyboard is drawn in, and what a scene's file says of its things: who is a character, what shines.
 */
#pragma once

#include "scriptfile.hpp"

#include <glbsketch/scene.hpp>

#include <QByteArray>
#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>

namespace Storyboard {

/**
 * \brief The colours of the guide, on the Storyboard page and in a page's file alike.
 *
 * They are the chapter's, in its script, so that a character is the same in every panel; only what is behind a scene is the
 * panel's own. Characters are said by name, whether a scene has them or not.
 */
struct Colours
{
    struct Person
    {
        QString name;
        QColor  line = QColor(Qt::black);
        QColor  fill = QColor(Qt::white);   //!< None: what is behind shows through.

        [[nodiscard]] bool operator==(const Person& o) const = default;
    };

    QColor        guide = QColor(Qt::black);   //!< The frames and their numbers.
    QColor        place = QColor(Qt::black);   //!< A scene's lines, but for its characters'.
    QList<Person> people;                      //!< Those of other colours than usual.
    QColor        background;                  //!< The panel's; none: paper.

    [[nodiscard]] Person personOf(const QString& name) const;   //!< The usual colours for one not said.
    [[nodiscard]] bool   operator==(const Colours& o) const = default;
};

//! The colours @p script says, with the background of its panel @p panel.
[[nodiscard]] Colours coloursOf(const Script::Document& script, const Script::Text* panel = nullptr);
//! All of @p colours that decides a scene's picture, for one who keeps pictures: the guide is not in it.
[[nodiscard]] QString describe(const Colours& colours);

// Each says a colour in the script; the usual one is left out of it.
void setGuideColours(Script::Document& script, const QColor& guide, const QColor& place);
void setPerson(Script::Document& script, const Colours::Person& person);
void setBackground(Script::Text& panel, const QColor& background);

/**
 * \brief What a thing of a scene is, besides a thing: its node says it in the file, in its extras.
 *
 * A Character by `"kind": "character"`, a Light, one that shines, by `"light": true`. Nothing else is taken for a sign of one.
 */
enum class Mark { Character, Light };

//! The things of @p model that are @p mark, by name. Of a thing with versions it is enough that one says it.
[[nodiscard]] QStringList marked(const glbsketch::Scene& model, Mark mark);

//! What a scene may hold. A scene takes some 150 bytes of memory for each triangle, and its file as much again while it is read: at these, 3 GB and 2 GB.
inline constexpr glbsketch::Limits k_sceneLimits{.bytes = std::size_t{2} << 30, .triangles = 20'000'000};

//! The scene in the bytes of a GLB file, read within k_sceneLimits. @throws as glbsketch::Scene::read().
[[nodiscard]] glbsketch::Scene readScene(const QByteArray& glb);

/**
 * \brief The scene file @p glb with its thing @p thing made a @p mark, in all of its versions, or none any more. All else in the
 *        file stays as it is.
 * @param read The scene in it, when that is there already: a large one takes seconds to read.
 * @throws std::exception when the file cannot be read or written so; its what() is for the author.
 */
[[nodiscard]] QByteArray withMark(const QByteArray& glb, const QString& thing, Mark mark, bool is, const glbsketch::Scene* read = nullptr);

}  // namespace Storyboard
