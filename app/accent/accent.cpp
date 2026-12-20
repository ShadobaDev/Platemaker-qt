#include "accent.hpp"

#include <algorithm>
#include <cmath>

double Accent::luminance(const QColor& c)
{
    // WCAG's sRGB linearisation and luminance weights.
    const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
}

double Accent::contrast(const QColor& a, const QColor& b)
{
    const double la = luminance(a), lb = luminance(b);
    return ((std::max)(la, lb) + kWcagFlare) / ((std::min)(la, lb) + kWcagFlare);
}

QColor Accent::readable(const QColor& accent, const QColor& surface)
{
    const QColor hsl = accent.toHsl();
    double       l   = hsl.lightnessF();
    const auto   at  = [&](double lightness) { return QColor::fromHslF(hsl.hslHueF(), hsl.hslSaturationF(), lightness); };
    QColor out = accent;
    while (contrast(out, surface) < kFillContrast && l < 1.0)
        out = at(l = (std::min)(1.0, l + kLightnessStep));
    while (luminance(out) > kMaxLuminance && l > 0.0)
        out = at(l = (std::max)(0.0, l - kLightnessStep));
    return out;
}

QColor Accent::textOn(const QColor& fill)
{
    return contrast(fill, Qt::white) >= kTextContrast - kContrastTolerance ? QColor(Qt::white) : QColor(Qt::black);
}
