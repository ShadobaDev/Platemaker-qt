#ifndef SPLITTERHANDLES_HPP
#define SPLITTERHANDLES_HPP

#include <QPalette>
#include <QSplitter>
#include <QSplitterHandle>

//! How wide a splitter's grab area is. Wider than the default 1 point, which was as hard to hit as it sounds.
inline constexpr int k_splitterHandlePx = 4;

/**
 * \brief Makes @p splitter's handles visible, in the palette's own colours.
 *
 * Neither the native style nor Fusion paints anything on a splitter handle (checked, both), so widening
 * one only widens the gap. Filling it does say where the seam is — and which of the two neighbouring
 * greys reads as a line depends on the theme, so it is chosen the same way `widgets/badge/` chooses a
 * chip's lightness: against the window's own.
 */
inline void showHandles(QSplitter* splitter)
{
    splitter->setHandleWidth(k_splitterHandlePx);
    const bool darkUi = splitter->palette().color(QPalette::Window).lightnessF() < 0.5;
    for (int i = 1; i < splitter->count(); ++i) {
        if (QSplitterHandle* handle = splitter->handle(i)) {
            handle->setAutoFillBackground(true);
            handle->setBackgroundRole(darkUi ? QPalette::Midlight : QPalette::Mid);
        }
    }
}

#endif  // SPLITTERHANDLES_HPP
