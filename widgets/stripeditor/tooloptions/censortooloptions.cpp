#include "tooloptions/censortooloptions.hpp"

#include <QGroupBox>
#include <QVBoxLayout>

#include "properties/censoreditor.hpp"
#include "properties/shapeeditor.hpp"

namespace StripEdit {

CensorToolOptions::CensorToolOptions(QWidget* parent)
    : QWidget(parent)
{
    auto* lay = new QVBoxLayout(this);

    auto* shapeGroup = new QGroupBox(tr("Shape"), this);
    shapeGroup->setObjectName(QStringLiteral("censorShapeGroup"));
    auto* shapeLay   = new QVBoxLayout(shapeGroup);
    m_shape          = new ShapeEditor(shapeGroup);
    m_shape->setTailless(true);
    shapeLay->addWidget(m_shape);
    shapeLay->addWidget(m_shape->parameters());
    lay->addWidget(shapeGroup);

    auto* effectGroup = new QGroupBox(tr("Effect"), this);
    effectGroup->setObjectName(QStringLiteral("censorEffectGroup"));
    auto* effectLay   = new QVBoxLayout(effectGroup);
    m_effect          = new CensorEditor(effectGroup);
    effectLay->addWidget(m_effect);
    lay->addWidget(effectGroup);
    lay->addStretch(1);

    // Both start from the censor the tool places by default: a sharp box, pixelated.
    const Composition start = censorObject(k_defaultObjectSize, Censor{});
    m_shape->bindOne(start);
    m_effect->bindOne(start);
}

Composition CensorToolOptions::prototype() const
{
    Composition c = censorObject(k_defaultObjectSize, m_effect->censor());
    m_shape->applyTo(c);
    m_effect->applyTo(c);   // Solid's colour
    topUpStyleSeed(c);      // an irregular edge rolls its wobble
    return c;
}

}  // namespace StripEdit
