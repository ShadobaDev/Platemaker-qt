#ifndef BARBUTTON_HPP
#define BARBUTTON_HPP

#include <QBoxLayout>
#include <QList>
#include <QSize>
#include <QToolButton>
#include <QWidget>

/**
 * \file barbutton.hpp
 * \brief The size of the app's buttons, one for all: the bars of the strip editor and the diff, a script box's
 *        buttons. A button that needs another size says so where it is made.
 */

inline constexpr int k_buttonHeight = 28;   //!< A button's height, and a square one's width.
inline constexpr int k_buttonIcon   = 20;   //!< Its icon's side.

//! @p button as a bar's: flat until the mouse is on it, k_buttonHeight tall, its icon k_buttonIcon.
inline void fitBarButton(QToolButton* button)
{
    button->setAutoRaise(true);
    button->setIconSize(QSize(k_buttonIcon, k_buttonIcon));
    button->setFixedHeight(k_buttonHeight);
}

/**
 * \brief @p buttons joined as one control, styled by style.qss: `"row"`, `"under"` (a row under a field, its top the
 *        field's edge) or `"column"`. The buttons touch, their shared borders drawn once.
 */
inline QWidget* joinButtons(const QList<QToolButton*>& buttons, const char* shape)
{
    auto* control = new QWidget;
    control->setProperty("segments", shape);
    QBoxLayout* lay = qstrcmp(shape, "column") == 0 ? static_cast<QBoxLayout*>(new QVBoxLayout(control))
                                                     : new QHBoxLayout(control);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    for (int i = 0; i < buttons.size(); ++i) {
        buttons[i]->setProperty("segment", buttons.size() == 1       ? "only"
                                           : i == 0                   ? "first"
                                           : i == buttons.size() - 1 ? "last"
                                                                      : "middle");
        lay->addWidget(buttons[i]);
    }
    return control;
}

#endif // BARBUTTON_HPP
