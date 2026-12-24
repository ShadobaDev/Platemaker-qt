#include "properties/propertygroupset.hpp"

#include "properties/effectseditor.hpp"
#include "properties/shapeeditor.hpp"
#include "properties/skineditor.hpp"
#include "properties/styleeditor.hpp"
#include "properties/texteditor.hpp"
#include "properties/textureeditor.hpp"

#include <utility>

namespace StripEdit {

PropertyGroupSet::PropertyGroupSet(QWidget* host)
    : m_shape(new ShapeEditor(host))
    , m_skin(new SkinEditor(host))
    , m_style(new StyleEditor(host))
    , m_texture(new TextureEditor(host))
    , m_effects(new EffectsEditor(host))
    , m_text(new TextEditor(host))
{
}

QList<PropertyGroupEditor*> PropertyGroupSet::all() const
{
    // The order the balloon is drawn in: its shape, its fill, its line, the texture over
    // them, the effects about it; then the words.
    return {m_shape, m_skin, m_style, m_texture, m_effects, m_text};
}

void PropertyGroupSet::nameParts() const
{
    const std::pair<PropertyGroupEditor*, QString> parts[] = {
        {m_skin, QObject::tr("Fill")},       {m_style, QObject::tr("Line")}, {m_texture, QObject::tr("Texture")},
        {m_effects, QObject::tr("Effects")}, {m_text, QObject::tr("Text")},
    };
    for (const auto& [editor, title] : parts) {
        editor->setObjectName(QLatin1String(groupName(editor->group())));
        editor->setAccessibleName(title);
    }
}

void PropertyGroupSet::bind(const Composition& a) const
{
    for (PropertyGroupEditor* e : all())
        e->bindOne(a);
}

void PropertyGroupSet::collect(Composition& a, const PropertyGroupEditor* tails) const
{
    m_shape->applyTo(a);
    m_skin->applyTo(a);
    m_style->applyTo(a);
    m_texture->applyTo(a);
    m_effects->applyTo(a);
    m_text->applyTo(a);
    if (tails)
        tails->applyTo(a);   // last: it reads the shape that was just written

    topUpStyleSeed(a);
}

}  // namespace StripEdit
