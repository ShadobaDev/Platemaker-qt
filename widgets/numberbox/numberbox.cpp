#include "numberbox.hpp"

#include "barvalue.hpp"

#include <QApplication>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QMouseEvent>
#include <QSpinBox>

#include <algorithm>

namespace NumberBox {

std::optional<Bar> bar(const QWidget* widget)
{
    Bar b;
    bool special = false;
    if (const auto* s = qobject_cast<const QSpinBox*>(widget)) {
        b = {double(s->value()), double(s->minimum()), double(s->maximum()), double(s->singleStep())};
        special = !s->specialValueText().isEmpty();
    } else if (const auto* d = qobject_cast<const QDoubleSpinBox*>(widget)) {
        b = {d->value(), d->minimum(), d->maximum(), d->singleStep()};
        special = !d->specialValueText().isEmpty();
    } else {
        return std::nullopt;
    }
    // Mixed is the special text on a sentinel one step below the real minimum (showSpin()).
    if (special) {
        b.mixed = b.value <= b.low;
        b.low += b.step;
    }
    if (const QVariant barMax = widget->property(k_barMaxProperty); barMax.isValid())
        b.high = std::min(b.high, barMax.toDouble());
    if (b.high <= b.low)
        return std::nullopt;
    return b;
}

namespace {

//! Sets @p box to the value at @p fraction of its bar.
void setFromBar(QAbstractSpinBox* box, double fraction)
{
    const std::optional<Bar> b = bar(box);
    if (!b)
        return;
    const double value = barValue(fraction, b->low, b->high, b->step);
    if (auto* s = qobject_cast<QSpinBox*>(box))
        s->setValue(qRound(value));
    else if (auto* d = qobject_cast<QDoubleSpinBox*>(box))
        d->setValue(value);
}

}  // namespace

bool Filter::eventFilter(QObject* watched, QEvent* event)
{
    const QEvent::Type type = event->type();
    if (type == QEvent::Show) {
        if (auto* shown = qobject_cast<QAbstractSpinBox*>(watched); shown && isBarBox(shown))
            shown->setAlignment(Qt::AlignCenter);
        return false;
    }
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease)
        return false;
    // A box's text is a line edit inside it, and the line edit gets the mouse: the − and + zones are not in it.
    auto* edit = qobject_cast<QLineEdit*>(watched);
    auto* box  = edit ? qobject_cast<QAbstractSpinBox*>(edit->parentWidget()) : nullptr;
    auto* mouse = static_cast<QMouseEvent*>(event);

    if (type == QEvent::MouseButtonPress) {
        m_dragging = false;
        m_box = (mouse->button() == Qt::LeftButton && box && box->isEnabled() && !box->isReadOnly() && isBarBox(box))
                    ? box : nullptr;
        m_pressedAt = mouse->globalPosition().toPoint();
        return false;   // the press still places the text cursor
    }
    if (!m_box || box != m_box)
        return false;
    if (type == QEvent::MouseButtonRelease) {
        m_box = nullptr;
        return false;
    }
    if (!(mouse->buttons() & Qt::LeftButton))
        return false;
    if (!m_dragging) {
        if ((mouse->globalPosition().toPoint() - m_pressedAt).manhattanLength() < QApplication::startDragDistance())
            return false;
        m_dragging = true;
        edit->deselect();
    }
    setFromBar(box, mouse->position().x() / edit->width());
    return true;   // a drag sets the value; it does not select text
}

}  // namespace NumberBox
