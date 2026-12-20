#include "wheelguard.hpp"

#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QScrollBar>
#include <QWheelEvent>

namespace {

//! The control whose value a wheel over @p widget changes (a spin box's editor reports its spin box); null if none.
QWidget* valueControl(QWidget* widget)
{
    for (QWidget* w = widget; w; w = w->isWindow() ? nullptr : w->parentWidget()) {
        if (qobject_cast<QScrollBar*>(w))
            return nullptr;   // a scroll bar is how a scroll area scrolls, not a value
        if (qobject_cast<QComboBox*>(w) || qobject_cast<QAbstractSpinBox*>(w) || qobject_cast<QAbstractSlider*>(w))
            return w;
    }
    return nullptr;
}

//! The scroll area @p widget is in; null if none.
QAbstractScrollArea* scrollAreaAround(QWidget* widget)
{
    for (QWidget* w = widget->parentWidget(); w; w = w->isWindow() ? nullptr : w->parentWidget())
        if (auto* area = qobject_cast<QAbstractScrollArea*>(w))
            return area;
    return nullptr;
}

} // namespace

bool WheelGuard::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() != QEvent::Wheel || !watched->isWidgetType())
        return false;
    auto* wheel = static_cast<QWheelEvent*>(event);

    // A wheel event propagated to a parent comes here again in the same instant, which is not a new gesture.
    const bool starts = !m_last.isValid() || m_last.elapsed() > k_gestureGapMs || wheel->phase() == Qt::ScrollBegin;
    m_last.restart();

    QWidget* control = valueControl(static_cast<QWidget*>(watched));
    if (starts) {
        m_owner = control;
        m_focus = QApplication::focusWidget();
    }
    if (!control || control == m_owner)
        return false;

    // A control the gesture did not start on: the area around it scrolls, and the value and the focus stay.
    if (QApplication::focusWidget() != m_focus) {
        if (m_focus)
            m_focus->setFocus(Qt::OtherFocusReason);
        else if (QWidget* taken = QApplication::focusWidget())
            taken->clearFocus();
    }
    if (QAbstractScrollArea* area = scrollAreaAround(control))
        QCoreApplication::sendEvent(area->viewport(), wheel);
    return true;
}
