/**
 * \file widgets/storyboard/scenecolours.hpp
 * \brief The colours a storyboard is drawn in, and which things of its scenes are characters.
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
 * \brief The things of @p model that are characters, by name: those whose node says so in the file, `"kind": "character"` in
 *        its extras. Nothing else is taken for a sign of one.
 *
 * Of a thing with versions it is enough that one says it.
 */
[[nodiscard]] QStringList charactersOf(const glbsketch::Scene& model);

/**
 * \brief The scene file @p glb with its thing @p thing made a character, in all of its versions, or no character any more.
 *        All else in the file stays as it is.
 * @throws std::exception when the file cannot be read or written so; its what() is for the author.
 */
[[nodiscard]] QByteArray withCharacter(const QByteArray& glb, const QString& thing, bool is);

}  // namespace Storyboard
