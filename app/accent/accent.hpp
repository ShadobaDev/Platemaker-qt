#ifndef ACCENT_HPP
#define ACCENT_HPP

#include <QColor>

/**
 * \brief The system accent, made to read on the application's dark chrome.
 *
 * Judged by WCAG relative luminance and contrast, not HSL lightness: a yellow and a navy of one HSL lightness
 * differ several times over to the eye. Colour only (QtGui), so it is tested without a widget.
 */
class Accent
{
public:
    Accent() = delete;

    //! The accent as a fill on the dark @p surface (the window, behind its buttons): lifted until it stands out
    //! from it, dimmed where it would glare. Only its HSL lightness moves; its hue and saturation stay.
    [[nodiscard]] static QColor readable(const QColor& accent, const QColor& surface);

    //! The text drawn on a @p fill: white, as on any accent, unless it no longer reads there; then black.
    [[nodiscard]] static QColor textOn(const QColor& fill);

    //! WCAG relative luminance of @p c (0 black .. 1 white).
    [[nodiscard]] static double luminance(const QColor& c);

    //! WCAG contrast ratio between @p a and @p b (1 .. 21).
    [[nodiscard]] static double contrast(const QColor& a, const QColor& b);

    static constexpr double kFillContrast = 3.0;    //!< An accent fill against the surface (WCAG, non-text).
    static constexpr double kMaxLuminance = 0.45;   //!< A brighter fill glares on the dark chrome (by eye).
    static constexpr double kTextContrast = 4.5;    //!< Text on the accent (WCAG AA): white while it reaches this.
    static constexpr double kContrastTolerance = 0.05;   //!< So the system blue (#0078d7, 4.50:1 to white) keeps white text.

private:
    static constexpr double kLightnessStep = 0.01;   //!< One step of the HSL lightness search.
    static constexpr double kWcagFlare     = 0.05;   //!< WCAG's term added to both luminances of a contrast.
};

#endif // ACCENT_HPP
