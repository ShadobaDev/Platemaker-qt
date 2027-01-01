#ifndef MAINWINDOW_ASSISTANT_HPP
#define MAINWINDOW_ASSISTANT_HPP

// What the AI assistant's tools (mainwindow/assistant*.cpp) share that needs no window.

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1StringView>
#include <QStringList>

#include "elementid.hpp"
#include "presetstore.hpp"

namespace Assistant {

//! Said after an object or a page not found.
inline constexpr QLatin1StringView k_objectsHint("; the project tool lists them.");

//! @p o as one line of JSON: what a tool answers with.
inline QString compact(const QJsonObject& o)
{
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

//! Whether Blender and Sculta are on this computer, and where, to make a 3D scene with. Looked for by the program: an assistant
//! may not look about in the computer's folders, and has to know what to advise the user to install.
[[nodiscard]] QString sceneMakers();
//! How a 3D scene is made, with what this computer has for it: what the tool scene_guide answers. Empty when it is missing.
[[nodiscard]] QString sceneGuide();

//! The strings of the array @p v: the uids a tool is given.
inline QStringList uidsOf(const QJsonValue& v)
{
    QStringList uids;
    for (const QJsonValue& u : v.toArray())
        uids << u.toString();
    return uids;
}

//! @p into with @p part laid over it: an object in both is merged, anything else in @p part replaces.
inline QJsonObject merged(QJsonObject into, const QJsonObject& part)
{
    for (auto it = part.begin(); it != part.end(); ++it)
        into.insert(it.key(), it->isObject() && into.value(it.key()).isObject()
                                  ? QJsonValue(merged(into.value(it.key()).toObject(), it->toObject()))
                                  : QJsonValue(*it));
    return into;
}

//! @p content (toJson(Composition)) with its elements' ids as text (ElementId::toHex()), as an object is told.
inline QJsonValue withIdsAsText(const QJsonValue& content)
{
    static const QStringList k_idKeys{"id", "seat", "root", "to"};
    if (content.isArray()) {
        QJsonArray out;
        for (const QJsonValue& v : content.toArray())
            out.append(withIdsAsText(v));
        return out;
    }
    if (!content.isObject())
        return content;
    QJsonObject out = content.toObject();
    for (auto it = out.begin(); it != out.end(); ++it)
        *it = it->isDouble() && k_idKeys.contains(it.key()) ? QJsonValue(ElementId(it->toInteger()).toHex())
                                                            : withIdsAsText(*it);
    return out;
}

//! The content @p kept with what @p given holds put in its place: a part left out (the words, the balloon, the
//! balloon's tails) stays, one given empty goes. Each part given is taken whole: a style is not merged here.
inline QJsonObject withParts(QJsonObject kept, const QJsonObject& given)
{
    static const QString k_balloon = QStringLiteral("balloon");
    for (auto it = given.begin(); it != given.end(); ++it)
        kept.insert(it.key(), it.key() == k_balloon && it->isObject() && kept.contains(k_balloon)
                                  ? QJsonValue(withParts(kept.value(k_balloon).toObject(), it->toObject()))
                                  : QJsonValue(*it));
    return kept;
}

//! The keys of @p part, as `a.b`, that @p result does not hold as given: unknown, a value it cannot take, or a
//! section's default, which the content's form leaves out.
inline QStringList untaken(const QJsonObject& part, const QJsonObject& result, const QString& at = {})
{
    QStringList keys;
    for (auto it = part.begin(); it != part.end(); ++it) {
        const QString key = at.isEmpty() ? it.key() : at + QLatin1Char('.') + it.key();
        if (it->isObject() && result.value(it.key()).isObject())
            keys << untaken(it->toObject(), result.value(it.key()).toObject(), key);
        else if (result.value(it.key()) != *it)
            keys << key;
    }
    return keys;
}

//! The preset named @p name, case aside: the artist's own before a built-in of that name, as the pickers show it;
//! -1 for none.
inline int presetNamed(const StripEdit::PresetStore& store, const QString& name)
{
    int found = -1;
    for (int i = 0; i < store.presets().size(); ++i)   // the artist's own come after the built-ins
        if (store.presets().at(i).name.compare(name, Qt::CaseInsensitive) == 0)
            found = i;
    return found;
}

} // namespace Assistant

#endif // MAINWINDOW_ASSISTANT_HPP
