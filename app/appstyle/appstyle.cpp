#include "appstyle.hpp"
#include "barvalue.hpp"
#include "numberbox.hpp"

#include <QGroupBox>
#include <QIcon>
#include <QPainter>
#include <QStyleOptionMenuItem>

namespace {
//! Whether @p widget sits inside another group box.
bool isNested(const QWidget *widget)
{
    for (const QWidget *w = widget ? widget->parentWidget() : nullptr; w; w = w->parentWidget())
        if (qobject_cast<const QGroupBox *>(w))
            return true;
    return false;
}
} // namespace

bool AppStyle::overFusion() const
{
    return baseStyle()->name() == QLatin1String("fusion");
}

int AppStyle::styleHint(StyleHint hint, const QStyleOption *opt, const QWidget *widget, QStyleHintReturn *result) const
{
    return hint == SH_DialogButtonBox_ButtonsHaveIcons ? 0 : QProxyStyle::styleHint(hint, opt, widget, result);
}

QIcon AppStyle::standardIcon(StandardPixmap icon, const QStyleOption *opt, const QWidget *widget) const
{
    if (overFusion() && icon == SP_TitleBarMaxButton)
        return QIcon(QStringLiteral(":/icons/window/maximise.svg"));
    if (overFusion() && icon == SP_TitleBarCloseButton)
        return QIcon(QStringLiteral(":/icons/window/close.svg"));
    return QProxyStyle::standardIcon(icon, opt, widget);
}

QSize AppStyle::sizeFromContents(ContentsType type, const QStyleOption *opt,
                                             const QSize &size, const QWidget *widget) const
{
    QSize s = QProxyStyle::sizeFromContents(type, opt, size, widget);
    if (type == CT_MenuBarItem) {
        if (const auto *mbi = qstyleoption_cast<const QStyleOptionMenuItem *>(opt);
            mbi && !mbi->icon.isNull() && !mbi->text.isEmpty()) {
            // The base sizes the item for the icon only (it draws icon-or-text), so it's
            // too narrow for the label. Reserve icon + gap + measured text width + padding.
            const int ic = pixelMetric(PM_SmallIconSize, opt, widget);
            const int tw = mbi->fontMetrics.horizontalAdvance(mbi->text);
            s.setWidth(kPad + ic + kGap + tw + kPad);
            s.setHeight(qMax(s.height(), ic));
        }
    }
    return s;
}

void AppStyle::drawControl(ControlElement element, const QStyleOption *opt,
                                       QPainter *p, const QWidget *widget) const
{
    if (element == CE_MenuBarItem) {
        if (const auto *mbi = qstyleoption_cast<const QStyleOptionMenuItem *>(opt);
            mbi && !mbi->icon.isNull() && !mbi->text.isEmpty()) {
            // 1) Background / selection only: blank icon+text so the base style paints
            //    just the item background (its icon-or-text logic then draws nothing).
            QStyleOptionMenuItem bg = *mbi;
            bg.text.clear();
            bg.icon = QIcon();
            QProxyStyle::drawControl(CE_MenuBarItem, &bg, p, widget);

            // 2) Icon + text, left-aligned with padding.
            const int ic = pixelMetric(PM_SmallIconSize, opt, widget);
            const QRect r = mbi->rect;
            const bool enabled = mbi->state & State_Enabled;
            const QRect iconRect(r.left() + kPad,
                                 r.top() + (r.height() - ic) / 2, ic, ic);
            mbi->icon.paint(p, iconRect, Qt::AlignCenter,
                            enabled ? QIcon::Normal : QIcon::Disabled);

            const QRect textRect = r.adjusted(kPad + ic + kGap, 0, -kPad, 0);
            // The text on the accent only where the base style fills the item with it: Fusion, for an open menu.
            // windows11 marks a hovered or open item with a neutral patch, where the accent's text (black on a
            // light accent) would be wrong.
            const bool onAccent = (mbi->state & State_Selected) && (mbi->state & State_Sunken)
                                  && overFusion();
            const QPalette::ColorRole role = onAccent ? QPalette::HighlightedText : QPalette::ButtonText;
            drawItemText(p, textRect,
                         Qt::AlignLeft | Qt::AlignVCenter | Qt::TextShowMnemonic,
                         mbi->palette, enabled, mbi->text, role);
            return;
        }
    }
    QProxyStyle::drawControl(element, opt, p, widget);
}

int AppStyle::pixelMetric(PixelMetric metric, const QStyleOption *opt, const QWidget *widget) const
{
    const int px = QProxyStyle::pixelMetric(metric, opt, widget);
    if (metric == PM_DockWidgetSeparatorExtent)
        return qMax(1, px - kDockSeparatorThinning);
    return px;
}

QRect AppStyle::subControlRect(ComplexControl control, const QStyleOptionComplex *opt,
                                          SubControl sc, const QWidget *widget) const
{
    QRect r = QProxyStyle::subControlRect(control, opt, sc, widget);
    if (control == CC_SpinBox && NumberBox::isBarBox(widget)) {
        // − and + at the two ends, the text between: the same box, its arrows' room shared out.
        const QRect frame = opt->rect;
        switch (sc) {
        case SC_SpinBoxDown:
            return {frame.left(), frame.top(), kStepZone, frame.height()};
        case SC_SpinBoxUp:
            return {frame.right() + 1 - kStepZone, frame.top(), kStepZone, frame.height()};
        case SC_SpinBoxEditField:
            return {frame.left() + kStepZone, r.top(), frame.width() - 2 * kStepZone, r.height()};
        default:
            return r;
        }
    }
    if (control != CC_GroupBox)
        return r;
    const auto *box = qstyleoption_cast<const QStyleOptionGroupBox *>(opt);
    if (!box || (box->subControls & SC_GroupBoxCheckBox))
        return r;   // a checkable group keeps the platform's layout
    const int left = QProxyStyle::subControlRect(control, opt, SC_GroupBoxFrame, widget).left();
    // The contents keep the platform's inset, the same on both sides; with the layout's margin they start
    // level with the title.
    if (sc == SC_GroupBoxLabel)
        r.moveLeft(left + kTitleInset);
    // Fusion puts the title above the frame, where the line's break for it would be a gap under it.
    if (sc == SC_GroupBoxFrame && overFusion() && !box->text.isEmpty())
        r.setTop(QProxyStyle::subControlRect(control, opt, SC_GroupBoxLabel, widget).center().y());
    return r;
}

void AppStyle::drawComplexControl(ComplexControl control, const QStyleOptionComplex *opt, QPainter *p,
                                  const QWidget *widget) const
{
    const auto *box = qstyleoption_cast<const QStyleOptionSpinBox *>(opt);
    if (control != CC_SpinBox || !box || !NumberBox::isBarBox(widget)) {
        QProxyStyle::drawComplexControl(control, opt, p, widget);
        return;
    }
    QStyleOptionSpinBox frame = *box;
    frame.subControls         = SC_SpinBoxFrame;   // the platform's field, without its arrows
    frame.buttonSymbols       = QAbstractSpinBox::NoButtons;   // Fusion draws them whatever the sub-controls say
    QProxyStyle::drawComplexControl(control, &frame, p, widget);

    p->save();
    if (const std::optional<NumberBox::Bar> b = NumberBox::bar(widget); b && !b->mixed) {
        QRect bar = subControlRect(control, opt, SC_SpinBoxEditField, widget);
        bar.setTop(opt->rect.top() + kBarInset);
        bar.setBottom(opt->rect.bottom() - kBarInset);
        bar.setWidth(qRound(bar.width() * NumberBox::barFraction(b->value, b->low, b->high)));
        QColor fill = opt->palette.color(QPalette::Accent);
        fill.setAlphaF(kBarAlpha);
        p->fillRect(bar, fill);
    }
    const bool enabled = opt->state & State_Enabled;
    const auto step    = [&](SubControl sc, bool can, const QString &glyph) {
        const QRect zone = subControlRect(control, opt, sc, widget);
        if (enabled && can && (box->activeSubControls & sc)) {
            QColor tint = opt->palette.color(QPalette::Text);
            tint.setAlphaF((opt->state & State_Sunken) ? kStepPressAlpha : kStepHoverAlpha);
            p->fillRect(zone, tint);
        }
        p->setPen(opt->palette.color(enabled && can ? QPalette::Active : QPalette::Disabled, QPalette::Text));
        p->drawText(zone, Qt::AlignCenter, glyph);
    };
    step(SC_SpinBoxDown, box->stepEnabled & QAbstractSpinBox::StepDownEnabled, QString(QChar(0x2212)));
    step(SC_SpinBoxUp, box->stepEnabled & QAbstractSpinBox::StepUpEnabled, QStringLiteral("+"));
    p->restore();
}

void AppStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *opt, QPainter *p,
                                         const QWidget *widget) const
{
    // A number box's text lies over the bar: its field, filled by Fusion, would hide it.
    if (element == PE_PanelLineEdit && widget && NumberBox::isBarBox(widget->parentWidget()))
        return;
    // A group box's frame: a thin rounded box in a tint of the text's colour, fainter for a group inside
    // another. The caller (QCommonStyle, or the stylesheet style) has already clipped out the title, so the
    // top line breaks around it on its own.
    if (element != PE_FrameGroupBox) {
        QProxyStyle::drawPrimitive(element, opt, p, widget);
        return;
    }
    QColor line = opt->palette.color(QPalette::Text);
    line.setAlphaF(isNested(widget) ? kNestedLineAlpha : kLineAlpha);
    // Half a pixel inside the rect: a line on the edge itself lies half outside the widget, and at a
    // fractional scale (150 %) the clip can take all of it — the left side vanished on some groups.
    const QRectF r = QRectF(opt->rect).adjusted(kHalfPixel, kHalfPixel, -kHalfPixel, -kHalfPixel);
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(line);
    p->setBrush(Qt::NoBrush);
    p->drawRoundedRect(r, kFrameRadius, kFrameRadius);
    p->restore();
}
