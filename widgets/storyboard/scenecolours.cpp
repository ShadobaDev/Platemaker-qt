#include "scenecolours.hpp"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <span>
#include <stdexcept>
#include <vector>

namespace Storyboard {

namespace {

// What a thing's node says of itself in the file.
constexpr QLatin1StringView k_kind("kind"), k_character("character"), k_light("light");

QJsonObject extrasOf(const glbsketch::Object& thing)
{
    return QJsonDocument::fromJson(QByteArray::fromStdString(thing.extras)).object();
}

bool says(const QJsonObject& extras, Mark mark)
{
    return mark == Mark::Light ? extras.value(k_light).toVariant().toBool()   // an older Blender writes 1 for true
                               : extras.value(k_kind).toString() == k_character;
}

QColor colourOr(const QString& said, const QColor& usual)
{
    return said.isEmpty() ? usual : QColor(said);
}

//! @p colour as the script has it: nothing for the usual one, Script::k_no for none.
QString saying(const QColor& colour, const QColor& usual)
{
    return colour == usual ? QString() : colour.isValid() ? colour.name() : QString(Script::k_no);
}

//! Sets @p key among the attributes, before the notes.
void say(Script::Entries& entries, QLatin1StringView key, const QString& value)
{
    Script::setValue(entries, key, value, entries.size() - Script::commentsOf(entries).size());
}

}  // namespace

Colours::Person Colours::personOf(const QString& name) const
{
    const auto it = std::ranges::find(people, name, &Person::name);
    return it != people.end() ? *it : Person{name};
}

Colours coloursOf(const Script::Document& script, const Script::Text* panel)
{
    Colours out;
    out.guide = colourOr(Script::valueOf(script.chapter, Script::k_guideColour), out.guide);
    out.place = colourOr(Script::valueOf(script.chapter, Script::k_placeColour), out.place);
    for (const Script::Character& c : script.characters) {
        Colours::Person person{c.name};
        person.line = colourOr(c.line, person.line);
        person.fill = c.fill.compare(Script::k_no, Qt::CaseInsensitive) == 0 ? QColor() : colourOr(c.fill, person.fill);
        out.people.append(person);
    }
    if (panel)
        out.background = colourOr(Script::valueOf(panel->meta, Script::k_background), {});
    return out;
}

QString describe(const Colours& colours)
{
    const auto  told = [](const QColor& c) { return c.isValid() ? c.name() : QString(Script::k_no); };
    QStringList parts{told(colours.place), told(colours.background)};
    for (const Colours::Person& p : colours.people)
        parts << told(p.line) + u' ' + told(p.fill) + u' ' + p.name;
    return parts.join(u'\n');
}

void setGuideColours(Script::Document& script, const QColor& guide, const QColor& place)
{
    // Both anew, so that they stand in the order a file has them in.
    for (const QLatin1StringView key : {Script::k_guideColour, Script::k_placeColour})
        say(script.chapter, key, {});
    say(script.chapter, Script::k_guideColour, saying(guide, Colours{}.guide));
    say(script.chapter, Script::k_placeColour, saying(place, Colours{}.place));
}

void setPerson(Script::Document& script, const Colours::Person& person)
{
    const Colours::Person   usual{person.name};
    const Script::Character said{person.name, saying(person.line, usual.line), saying(person.fill, usual.fill)};
    const auto              at   = std::ranges::find(script.characters, person.name, &Script::Character::name);
    const bool              none = said.line.isEmpty() && said.fill.isEmpty();
    if (at != script.characters.end() && none)
        script.characters.erase(at);
    else if (at != script.characters.end())
        *at = said;
    else if (!none)
        script.characters.append(said);
}

void setBackground(Script::Text& panel, const QColor& background)
{
    say(panel.meta, Script::k_background, background.isValid() ? background.name() : QString());
}

QStringList marked(const glbsketch::Scene& model, Mark mark)
{
    QStringList   out;
    QSet<QString> told;
    for (const glbsketch::Object& thing : model.objects()) {
        if (thing.extras.empty() || !says(extrasOf(thing), mark))
            continue;
        const QString name = QString::fromStdString(thing.name);
        if (!told.contains(name))
            out << name;
        told.insert(name);
    }
    return out;
}

glbsketch::Scene readScene(const QByteArray& glb)
{
    return glbsketch::Scene::read(std::as_bytes(std::span(glb.constData(), std::size_t(glb.size()))), k_sceneLimits);
}

QByteArray withMark(const QByteArray& glb, const QString& thing, Mark mark, bool is, const glbsketch::Scene* read)
{
    const auto             given = std::as_bytes(std::span(glb.constData(), std::size_t(glb.size())));
    std::vector<std::byte> bytes(given.begin(), given.end());
    const glbsketch::Scene model = read ? *read : readScene(glb);
    const std::string      name  = thing.toStdString();
    for (const glbsketch::Object& version : model.objects()) {
        if (version.name != name)
            continue;
        QJsonObject extras = extrasOf(version);
        if (extras.isEmpty() && !version.extras.empty() && !QJsonDocument::fromJson(QByteArray::fromStdString(version.extras)).isObject())
            throw std::runtime_error(QCoreApplication::translate("Storyboard", "The file keeps something else there, and it would be lost.").toStdString());
        if (is)
            extras.insert(mark == Mark::Light ? k_light : k_kind, mark == Mark::Light ? QJsonValue(true) : QJsonValue(k_character));
        else if (says(extras, mark))
            extras.remove(mark == Mark::Light ? k_light : k_kind);
        bytes = glbsketch::withExtras(bytes, version.node, extras.isEmpty() ? std::string() : QJsonDocument(extras).toJson(QJsonDocument::Compact).toStdString(), k_sceneLimits);
    }
    return {reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())};
}

}  // namespace Storyboard
