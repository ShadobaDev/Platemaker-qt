#include "properties/nexttaileditor.hpp"
#include "numberbox.hpp"

#include <QCheckBox>
#include <QFormLayout>
#include <QSignalBlocker>
#include <QSize>
#include <QSpinBox>

#include "shapes.hpp"   // Geometry::shapeSpeaks()

namespace StripEdit {

NextTailEditor::NextTailEditor(QWidget* parent)
    : PropertyGroupEditor(parent)
{
    auto* form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);

    m_enabled = new QCheckBox(tr("Tail"), this);
    m_enabled->setObjectName(QStringLiteral("enabled"));
    m_enabled->setToolTip(tr("Drag the round handle on the bubble to aim it — including outside it."));
    form->addRow(QString(), m_enabled);

    // Aiming is a drag on the strip; these are the two things a drag cannot say.
    m_width = new QSpinBox(this);
    m_width->setObjectName(QStringLiteral("width"));
    m_width->setRange(k_tailWidthMinPx, k_tailWidthMaxPx);
    m_width->setProperty(NumberBox::k_barMaxProperty, k_tailWidthBarMaxPx);
    m_width->setSuffix(tr(" px"));
    m_width->setToolTip(tr("How wide the tail is where it leaves the bubble."));
    form->addRow(tr("Tail width:"), m_width);

    m_bend = new QSpinBox(this);
    m_bend->setObjectName(QStringLiteral("bend"));
    m_bend->setRange(-k_tailBendPercent, k_tailBendPercent);
    m_bend->setSuffix(tr(" %"));
    m_bend->setToolTip(tr("Curves the tail sideways. 0 is straight."));
    form->addRow(tr("Tail bend:"), m_bend);

    const auto controlMoved = [this] {
        if (m_populating)
            return;
        syncEnabled();
        emit changed();
    };
    connect(m_enabled, &QCheckBox::toggled,     this, controlMoved);
    connect(m_width,   &QSpinBox::valueChanged, this, controlMoved);
    connect(m_bend,    &QSpinBox::valueChanged, this, controlMoved);

    syncEnabled();
}

void NextTailEditor::bind(const Subjects& subjects)
{
    if (subjects.isEmpty())
        return;
    const Composition& a = *subjects.first();
    m_values        = TailsProperties::from(a);
    m_box           = sizeOf(a);
    m_shapeCanSpeak = a.balloon.has_value();

    m_populating = true;
    {
        const QSignalBlocker b1(m_enabled), b2(m_width), b3(m_bend);
        const bool has = !m_values.items.isEmpty();
        m_enabled->setChecked(has);
        if (has) {
            m_width->setValue(qRound(m_values.items.first().baseWidth));
            m_bend->setValue(qRound(m_values.items.first().bend * 100.0));
        }
    }
    m_populating = false;
    syncEnabled();
}

void NextTailEditor::applyTo(Composition& target) const
{
    TailsProperties next = m_values;

    // An object with no balloon has nothing to grow a tail from, whatever the checkbox says.
    const bool want = m_enabled->isChecked() && target.balloon.has_value();
    if (!want) {
        next.items.clear();
    } else {
        if (next.items.isEmpty()) {
            Tail t;
            t.tip = firstTailTip(sizeOf(target));
            next.items.append(t);
        }
        for (Tail& t : next.items) {
            t.baseWidth = m_width->value();
            t.bend      = m_bend->value() / 100.0;
        }
    }
    next.applyTo(target);
}

void NextTailEditor::applyToNew(Composition& target) const
{
    TailsProperties next;
    if (m_enabled->isChecked() && target.balloon.has_value()) {
        Tail t;
        t.tip       = firstTailTip(sizeOf(target));
        t.baseWidth = m_width->value();
        t.bend      = m_bend->value() / 100.0;
        next.items  = {t};
    }
    next.applyTo(target);
}

void NextTailEditor::updateRows()
{
    auto* form = static_cast<QFormLayout*>(layout());
    form->setRowVisible(m_enabled, shows(Row::TailOn));
    form->setRowVisible(m_width, shows(Row::TailShape));
    form->setRowVisible(m_bend, shows(Row::TailShape));
}

void NextTailEditor::shapeChanged(const ShapeProperties& shape)
{
    m_shapeCanSpeak = shape.kind != ShapeProperties::Kind::None;
    const QSignalBlocker block(m_enabled);
    m_enabled->setChecked(Geometry::shapeSpeaks(shape));
    syncEnabled();
}

void NextTailEditor::syncEnabled()
{
    const bool want = m_enabled->isChecked() && m_shapeCanSpeak;
    m_width->setEnabled(want);
    m_bend->setEnabled(want);
}

}  // namespace StripEdit
