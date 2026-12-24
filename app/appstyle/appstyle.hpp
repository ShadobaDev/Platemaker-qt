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
 * - **Number boxes with a bar** (NumberBox::isBarBox()): − on the left, + on the right, and behind the text a fill
 *   for the value between the minimum and the maximum. The box keeps the platform's size and frame.
 * - **Over Fusion alone** (Windows 10, Linux): a group's top line at the height of its title, as windows11 has it, and
 *   maximise and close glyphs that read on a dark ground.
 * - **A dialog's buttons without icons**, which some desktops ask for.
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

    //! A number box with a bar: its frame from the platform, then the bar, − and +.
    void drawComplexControl(ComplexControl control, const QStyleOptionComplex *opt, QPainter *p,
                            const QWidget *widget = nullptr) const override;

    //! Moves a group box's title in from its left line, and Fusion's top line up to it; lays out a number box's −, field and +.
    QRect subControlRect(ComplexControl control, const QStyleOptionComplex *opt, SubControl sc,
                         const QWidget *widget) const override;

    //! No icons on a dialog's buttons; every other hint is the platform's.
    int styleHint(StyleHint hint, const QStyleOption *opt = nullptr, const QWidget *widget = nullptr,
                  QStyleHintReturn *result = nullptr) const override;

    //! Maximise and close, drawn by us over Fusion: its own are dark, for a light title bar.
    QIcon standardIcon(StandardPixmap icon, const QStyleOption *opt = nullptr,
                       const QWidget *widget = nullptr) const override;

private:
    [[nodiscard]] bool overFusion() const;

    static constexpr int kPad = 10;  //!< Left/right padding inside the item (also the hover margin).
    static constexpr int kGap = 4;   //!< Gap between icon and text.
    static constexpr int kDockSeparatorThinning = 1;   //!< Taken off the platform's line between two docks.
    static constexpr int kTitleInset   = 10;   //!< From a group's left line to its title.
    static constexpr double kLineAlpha       = 0.26;   //!< A group's lines: the text's colour, this opaque.
    static constexpr double kNestedLineAlpha = 0.18;   //!< ...and a group's inside another, fainter.
    static constexpr double kHalfPixel       = 0.5;    //!< Lines drawn this far inside the frame, not on its edge.
    static constexpr double kFrameRadius     = 4.0;    //!< A group frame's corners.
    static constexpr int    kStepZone        = 16;     //!< The width a number box gives its − and its +.
    static constexpr int    kBarInset        = 3;      //!< From a number box's frame to its bar, above and below.
    static constexpr double kBarAlpha        = 0.33;   //!< The bar: the accent, this opaque.
    static constexpr double kStepHoverAlpha  = 0.10;   //!< A hovered − or +: the text's colour, this opaque.
    static constexpr double kStepPressAlpha  = 0.20;   //!< ...and pressed.
};

#endif // APPSTYLE_HPP
