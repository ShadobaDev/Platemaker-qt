#ifndef NUMBERBOX_HPP
#define NUMBERBOX_HPP

#include <QAbstractSpinBox>
#include <QObject>
#include <QPointer>
#include <QWidget>

#include <optional>

/**
 * \brief Number boxes with a bar: a spin box drawn with − on its left, + on its right and a fill for its value.
 *
 * Only the boxes under a widget that sets k_scopeProperty get it (the strip editor's root); every other spin
 * box keeps the platform's arrows. The application's style draws the look and the Filter centres the text and
 * moves the value; both ask isBarBox() which boxes are meant and bar() what the bar spans, so they never
 * disagree and a box added under that widget later has it with no code of its own.
 */
namespace NumberBox {

//! Set to true on a widget: every spin box under it, its dialogs included, is a number box with a bar.
inline constexpr char k_scopeProperty[] = "numberBoxBars";

/**
 * \brief Set on a spin box to end its bar below its maximum: the bar is full from there on, and a drag stops there.
 *
 * For a box whose range reaches far past the values in use; typing still reaches the maximum.
 */
inline constexpr char k_barMaxProperty[] = "barMax";

//! Whether @p widget is a spin box under a widget that set k_scopeProperty.
inline bool isBarBox(const QWidget* widget)
{
    if (!qobject_cast<const QAbstractSpinBox*>(widget))
        return false;
    for (const QWidget* w = widget->parentWidget(); w; w = w->parentWidget())
        if (w->property(k_scopeProperty).toBool())
            return true;
    return false;
}

//! What a box's bar spans.
struct Bar
{
    double value = 0.0;
    double low   = 0.0;   //!< The empty end: the minimum, or one step above it while the box shows Mixed.
    double high  = 0.0;   //!< The full end: the maximum, or k_barMaxProperty below it.
    double step  = 0.0;
    bool   mixed = false;   //!< The box shows Mixed: its value is a sentinel below @c low, and the bar is not drawn.
};

//! The bar of the spin box @p widget; none for another widget or an empty range.
std::optional<Bar> bar(const QWidget* widget);

/**
 * \brief What a number box does besides its look: its text is centred, and dragging along it sets its value.
 *
 * Installed on the application. The text is centred when a box is shown, which is when it is known to be under
 * the strip editor. A press in a box's text only starts a drag once the pointer has moved the platform's drag
 * distance, so a click still places the text cursor and a double-click still selects; the place on the bar
 * then gives the value.
 */
class Filter : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QPointer<QAbstractSpinBox> m_box;   //!< The box pressed in; null while the button is up.
    QPoint m_pressedAt;                 //!< Where, in global coordinates.
    bool   m_dragging = false;          //!< The pointer has moved far enough to drag.
};

}  // namespace NumberBox

#endif  // NUMBERBOX_HPP
