#ifndef APPSTYLE_HPP
#define APPSTYLE_HPP

#include <QProxyStyle>

/**
 * \brief The application's style: the platform's (windows11, or Fusion), with what a stylesheet cannot draw.
 *
 * - **Menu-bar items with an icon and a text.** QMenuBar (via QCommonStyle) paints a top-level item's icon OR its
 *   text, never both, so setting an icon on a menu action hides its label. This restores the pair and reserves the
 *   width for it (from the text's font metrics, since the base only measures the icon).
 * - **The line between two docks:** a point thinner than the platform's.
 * - **A group box's frame:** a thin rounded box broken by the title (the caller clips the title out), fainter for a
 *   group inside another. A stylesheet can only fake that break with a patch of background behind the title, which
 *   shows wherever the background is not exactly the palette's.
 *
 * Every other control is delegated unchanged to the underlying platform style.
 */
class AppStyle : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;

    /**
     * \brief Widens menu-bar items so both the icon and the label fit.
     *
     * For a @c CT_MenuBarItem that has both an icon and text, the base style only
     * measures the icon (it draws icon-or-text), leaving the label truncated. This
     * override reserves @c kPad + icon + @c kGap + text-width + @c kPad, measuring the
     * text from the option's font metrics. All other content types fall through to the
     * base style unchanged.
     *
     * \param type   Contents type being measured.
     * \param opt    Style option (cast to QStyleOptionMenuItem for menu-bar items).
     * \param size   Base contents size.
     * \param widget Widget being laid out, if any.
     * \return The size hint, widened for icon+text menu-bar items.
     */
    QSize sizeFromContents(ContentsType type, const QStyleOption *opt,
                           const QSize &size, const QWidget *widget) const override;

    /**
     * \brief Paints icon + text together for menu-bar items.
     *
     * For a @c CE_MenuBarItem that has both an icon and text, it first lets the base
     * style paint only the item background/selection (by blanking the icon and text on a
     * copy of the option), then draws the icon and the label side by side. Every other
     * control element is delegated to the base style unchanged.
     *
     * \param element Control element being drawn.
     * \param opt     Style option (cast to QStyleOptionMenuItem for menu-bar items).
     * \param p       Painter to draw with.
     * \param widget  Widget being painted, if any.
     */
    void drawControl(ControlElement element, const QStyleOption *opt,
                     QPainter *p, const QWidget *widget) const override;

    //! The line between two docks, thinner than the platform's; every other metric is the platform's.
    int pixelMetric(PixelMetric metric, const QStyleOption *opt = nullptr,
                    const QWidget *widget = nullptr) const override;

    //! A group box's frame; see the class description.
    void drawPrimitive(PrimitiveElement element, const QStyleOption *opt, QPainter *p,
                       const QWidget *widget) const override;

    //! Moves a group box's title in from its left line.
    QRect subControlRect(ComplexControl control, const QStyleOptionComplex *opt, SubControl sc,
                         const QWidget *widget) const override;

private:
    static constexpr int kPad = 10;  //!< Left/right padding inside the item (also the hover margin).
    static constexpr int kGap = 4;   //!< Gap between icon and text.
    static constexpr int kDockSeparatorThinning = 1;   //!< Taken off the platform's line between two docks.
    static constexpr int kTitleInset   = 10;   //!< From a group's left line to its title.
    static constexpr double kLineAlpha       = 0.26;   //!< A group's lines: the text's colour, this opaque.
    static constexpr double kNestedLineAlpha = 0.18;   //!< ...and a group's inside another, fainter.
    static constexpr double kHalfPixel       = 0.5;    //!< Lines drawn this far inside the frame, not on its edge.
    static constexpr double kFrameRadius     = 4.0;    //!< A group frame's corners.
};

#endif // APPSTYLE_HPP
