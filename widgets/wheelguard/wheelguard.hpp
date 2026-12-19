#ifndef WHEELGUARD_HPP
#define WHEELGUARD_HPP

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>

/**
 * \brief Keeps a scroll gesture on what it started on.
 *
 * Installed on the application. Scrolling a panel moves its controls under a still pointer, and a combo
 * box, spin box or slider that came under it would take the rest of the gesture and change its value. A
 * gesture — wheel events less than k_gestureGapMs apart, or a touchpad's phases — belongs to where it
 * started: begun on such a control, it changes the value; begun anywhere else, a control it meets on the
 * way is passed over and the scroll area around it scrolls instead. Qt gives such a control the keyboard
 * focus before any filter sees the event, so the focus goes back to where it was when the gesture began.
 */
class WheelGuard : public QObject
{
public:
    using QObject::QObject;

    //! Wheel events closer together than this are one gesture.
    static constexpr int k_gestureGapMs = 400;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QElapsedTimer     m_last;    //!< Since the last wheel event.
    QPointer<QWidget> m_owner;   //!< The control the gesture started on; null for anywhere else.
    QPointer<QWidget> m_focus;   //!< What had the keyboard focus when a gesture began anywhere else.
};

#endif // WHEELGUARD_HPP
