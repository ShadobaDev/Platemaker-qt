#ifndef BARBUTTON_HPP
#define BARBUTTON_HPP

#include <QSize>
#include <QToolButton>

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

#endif // BARBUTTON_HPP
