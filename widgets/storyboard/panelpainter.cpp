#include "panelpainter.hpp"

#include "scenecolours.hpp"

#include <QFontMetrics>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace Storyboard {

namespace {

// On the strip, in its widths.
constexpr double k_number     = 0.0375;         //!< The digits of a panel's number.
constexpr double k_note       = 0.032;          //!< The letters of what a panel shows,
constexpr double k_inset      = 0.05;           //!< and their room from the frame's sides.
constexpr double k_line       = 0.005;          //!< A frame's drawn line,
constexpr double k_dashes     = k_line / 2;     //!< and what shows it when none is drawn.

//! Letters smaller than this on the screen are a grey nobody reads: not drawn.
constexpr double k_smallestLetters = 4.0;

//! A number on a colour lighter than this is black, not white.
constexpr double k_light = 0.6;

//! A panel's number is never smaller than this on the screen: it is what tells the panels apart from afar.
constexpr double k_smallestNumber = 11.0;

QFont lettersOf(const QFont& base, double px)
{
    QFont f = base;
    f.setPixelSize(std::max(1, int(std::lround(px))));
    return f;
}

}  // namespace

void PanelPainter::drawPanel(const Placed& placed, int number) const
{
    const Script::Text& says   = script.pages[placed.page].texts[placed.text];
    const QRectF        r      = shown(placed.rect);
    const ScenePicture  scene  = !look.bare && sceneOf && !says.scene.file().isEmpty() ? sceneOf(says, r.width()) : ScenePicture{};
    // On a page's file the background is under the guide, with the scene.
    const QColor behind = look.ground == Qt::NoBrush ? QColor() : coloursOf(script, &says).background;
    const QBrush ground = look.bare ? QBrush(Qt::NoBrush) : behind.isValid() ? QBrush(behind) : look.ground;
    if (!scene.image.isNull()) {
        painter.save();
        painter.fillRect(r, ground);
        painter.setClipRect(r);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(QRectF(r.topLeft() + scene.part.topLeft() * scale, scene.part.size() * scale), scene.image);
        painter.restore();
    }
    painter.setBrush(scene.image.isNull() ? ground : QBrush(Qt::NoBrush));
    painter.setPen(placed.frame.border ? QPen(look.line, std::max(1.0, k_line * scale), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin)
                                       : QPen(look.muted, std::max(1.0, k_dashes * scale), Qt::DashLine));   // there, though nothing is drawn round it
    painter.drawRect(r);

    // Its number, readable at any zoom, in the corner.
    painter.setFont(lettersOf(font, std::max(k_smallestNumber, k_number * scale)));
    const QString told = QString::number(number);
    const double  side   = painter.fontMetrics().height() * 1.25;
    const QRectF  tag(r.topLeft(), QSizeF(std::max(side, painter.fontMetrics().horizontalAdvance(told) + side / 2), side));
    painter.fillRect(tag, look.line);
    painter.setPen(look.line.lightnessF() < k_light ? k_paper : QColor(Qt::black));
    painter.drawText(tag, Qt::AlignCenter, told);

    if (look.bare || !scene.image.isNull())   // it shows what is told
        return;
    if (!scene.says.isEmpty()) {   // of the program, so in letters of its own size
        painter.setFont(font);
        painter.setPen(look.muted);
        painter.drawText(r.adjusted(side, side, -side, -side), Qt::AlignCenter | Qt::TextWordWrap, scene.says);
    }
    if (k_note * scale < k_smallestLetters || says.text.isEmpty())
        return;
    painter.setFont(lettersOf(font, k_note * scale));
    painter.setPen(look.muted);
    const double inset = k_inset * scale;
    painter.save();
    painter.setClipRect(r);
    painter.drawText(r.adjusted(inset, inset, -inset, -inset), Qt::AlignHCenter | Qt::AlignBottom | Qt::TextWordWrap, says.text);
    painter.restore();
}

QImage pictureOf(const Script::Document& script, int first, int last, int longest, const QFont& font,
                 const std::function<ScenePicture(const Script::Text& panel, double width)>& sceneOf,
                 const std::function<QImage(const Script::Page& page, double width)>& pageOf)
{
    const QList<Placed> panels = layOut(script).sliced(first, last - first + 1);
    QRectF              seen;
    for (const Placed& p : panels)
        seen |= p.rect.adjusted(-k_line, -k_line, k_line, k_line);
    const double scale = longest / std::max(seen.width(), seen.height());
    QImage       image((seen.size() * scale).toSize().expandedTo({1, 1}), QImage::Format_RGB32);
    image.fill(k_paper);
    QPainter           painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor guide = coloursOf(script).guide;
    if (pageOf)
        for (const Page& page : pagesOf(script)) {
            const QRectF there = page.picture ? QRectF(0.0, *page.top, 1.0, *page.bottom - *page.top) : QRectF();
            if (there.intersects(seen))
                painter.drawImage(QRectF((there.topLeft() - seen.topLeft()) * scale, there.size() * scale), pageOf(script.pages[page.box], scale));
        }
    const PanelPainter planned{painter, script, font, -seen.topLeft() * scale, scale, {.line = guide}, sceneOf},
        fixed{painter, script, font, -seen.topLeft() * scale, scale, {.line = guide, .bare = true}};
    for (const int p : stackOf(panels))
        (pageOf && panels[p].fixed ? fixed : planned).drawPanel(panels[p], first + p + 1);
    return image;
}

}  // namespace Storyboard
