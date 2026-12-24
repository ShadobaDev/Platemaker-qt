#include "properties/censoreditor.hpp"

#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>

namespace StripEdit {

namespace {

constexpr int k_sizeDecimals = 1;   //!< A blur's sigma need not be whole; a block is rounded by the library.

} // namespace

CensorEditor::CensorEditor(QWidget* parent)
    : PropertyGroupEditor(parent)
{
    m_form = new QFormLayout(this);
    m_form->setContentsMargins(0, 0, 0, 0);

    m_effect = new QComboBox(this);
    m_effect->setObjectName(QStringLiteral("effect"));
    for (const Censor::Effect e : {Censor::Effect::Solid, Censor::Effect::Pixelate, Censor::Effect::Blur})
        m_effect->addItem(censorEffectTitle(e), int(e));
    m_effect->setToolTip(tr("What it does to everything below it in the stack, the pages and the objects: covers it "
                            "with a colour, or breaks it into blocks, or blurs it."));
    m_form->addRow(tr("Effect:"), m_effect);

    m_size = new QDoubleSpinBox(this);
    m_size->setObjectName(QStringLiteral("size"));
    m_size->setRange(Censor::k_minSize, Censor::k_maxSize);
    m_size->setDecimals(k_sizeDecimals);
    m_size->setSuffix(tr(" px"));
    m_form->addRow(tr("Block:"), m_size);

    m_swatch = new QPushButton(tr("Colour"), this);
    m_swatch->setObjectName(QStringLiteral("swatch"));
    m_swatch->setToolTip(tr("The colour it covers with."));
    m_form->addRow(tr("Colour:"), m_swatch);

    connect(m_effect, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (m_populating || i < 0)
            return;
        const Censor::Effect was = m_censor.effect;
        m_censor.effect          = static_cast<Censor::Effect>(m_effect->currentData().toInt());
        // A size left at the last effect's start takes this one's: a 16 px block is not a 16 px blur.
        if (qFuzzyCompare(m_censor.size, Censor::defaultSize(was))) {
            m_censor.size = Censor::defaultSize(m_censor.effect);
            const QSignalBlocker block(m_size);
            m_size->setValue(m_censor.size);
        }
        showRows();
        emit changed();
        emit committed();   // a pick is discrete
    });
    connect(m_size, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (m_populating)
            return;
        m_censor.size = v;
        emit changed();
    });
    connect(m_size, &QDoubleSpinBox::editingFinished, this, [this] {
        if (!m_populating)
            emit committed();
    });
    connect(m_swatch, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_colour, this, m_swatch->text(), QColorDialog::ShowAlphaChannel);
        if (!c.isValid())
            return;
        m_colour = c;
        paintColourSwatch(m_swatch, c);
        emit changed();
        emit committed();
    });
    showRows();
}

void CensorEditor::bind(const Subjects& subjects)
{
    if (subjects.isEmpty() || !isCensor(*subjects.first()))
        return;   // a censor is one subject: OBJECT STATE shows no Effect section for a set
    const Composition& c = *subjects.first();
    m_censor             = *c.censor;
    m_colour             = c.balloon->style.fill.fill.colour;
    m_populating         = true;
    m_effect->setCurrentIndex(m_effect->findData(int(m_censor.effect)));
    m_size->setValue(m_censor.size);
    paintColourSwatch(m_swatch, m_colour);
    m_populating = false;
    showRows();
}

void CensorEditor::applyTo(Composition& target) const
{
    if (!isCensor(target))
        return;
    target.censor                            = m_censor;
    target.balloon->style.fill.fill.colour = m_colour;
}

void CensorEditor::showRows()
{
    const bool solid = m_censor.effect == Censor::Effect::Solid;
    m_form->setRowVisible(m_size, !solid);
    m_form->setRowVisible(m_swatch, solid);
    // A block's side, or a blur's sigma: what the one number is, named.
    if (auto* label = qobject_cast<QLabel*>(m_form->labelForField(m_size)))
        label->setText(m_censor.effect == Censor::Effect::Blur ? tr("Radius:") : tr("Block:"));
    m_size->setToolTip(m_censor.effect == Censor::Effect::Blur
                           ? tr("How far the blur reaches: its Gaussian's deviation, in the object's pixels.")
                           : tr("A block's side, in the object's pixels. The blocks lie on the strip's grid, so moving "
                                "the censor does not move them."));
}

}  // namespace StripEdit
