#include "panelpainter.hpp"

#include <QFontMetrics>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace Storyboard {

namespace {

// On the strip, in its widths.
constexpr double k_letters    = 30.0 / 800.0;   //!< The Balloon tool's letters (30 px) on a strip published 800 wide.
constexpr double k_note       = 0.032;          //!< The letters of what a panel shows.
constexpr double k_line       = 0.005;          //!< A frame's drawn line,
constexpr double k_dashes     = k_line / 2;     //!< and what shows it when none is drawn.
constexpr double k_inset      = 0.05;           //!< The words from the frame's sides.
constexpr double k_widest     = 0.62;           //!< A balloon at most this much of its frame's width.

//! Letters smaller than this on the screen are a grey nobody reads: not drawn.
constexpr double k_smallestLetters = 4.0;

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
    const ScenePicture  scene  = sceneOf && !says.scene.file().isEmpty() ? sceneOf(says, r.width()) : ScenePicture{};
    if (!scene.image.isNull()) {
        painter.save();
        painter.fillRect(r, look.ground);
        painter.setClipRect(r);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(QRectF(r.topLeft() + scene.part.topLeft() * scale, scene.part.size() * scale), scene.image);
        painter.restore();
    }
    painter.setBrush(scene.image.isNull() ? look.ground : QBrush(Qt::NoBrush));
    painter.setPen(placed.frame.border ? QPen(look.line, std::max(1.0, k_line * scale), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin)
                                       : QPen(look.muted, std::max(1.0, k_dashes * scale), Qt::DashLine));   // there, though nothing is drawn round it
    painter.drawRect(r);

    // Its number, readable at any zoom, in the corner.
    painter.setFont(lettersOf(font, std::max(k_smallestNumber, k_letters * scale)));
    const QString told = QString::number(number);
    const double  side   = painter.fontMetrics().height() * 1.25;
    const QRectF  tag(r.topLeft(), QSizeF(std::max(side, painter.fontMetrics().horizontalAdvance(told) + side / 2), side));
    painter.fillRect(tag, look.line);
    painter.setPen(k_paper);
    painter.drawText(tag, Qt::AlignCenter, told);

    if (!scene.image.isNull())   // it shows what the words tell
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
    // Along its bottom, where the words above it leave it free the longest.
    painter.drawText(r.adjusted(inset, inset, -inset, -inset), Qt::AlignHCenter | Qt::AlignBottom | Qt::TextWordWrap, says.text);
    painter.restore();
}

void PanelPainter::drawWords(const Placed& placed) const
{
    const QList<Script::Text>& texts  = script.pages[placed.page].texts;
    const int                  end    = placed.text + Script::panelSize(script.pages[placed.page], placed.text);
    if (end == placed.text + 1 || k_letters * scale < k_smallestLetters)
        return;
    const QRectF r = shown(placed.rect);
    painter.setFont(lettersOf(font, k_letters * scale));
    const double em = k_letters * scale, inset = k_inset * scale;
    double       y  = r.top() + std::max(2.5 * em, 2.0 * k_smallestNumber);   // under its number
    bool         left = true;
    QString      speaker = Script::valueOf(texts[placed.text + 1].meta, Script::k_speaker);
    for (int t = placed.text + 1; t < end; ++t) {
        if (texts[t].text.isEmpty() || Script::valueOf(texts[t].meta, Script::k_keptOut) == Script::k_yes)
            continue;
        // Who speaks next speaks from the other side, as balloons are read.
        if (const QString who = Script::valueOf(texts[t].meta, Script::k_speaker); who != speaker) {
            speaker = who;
            left    = !left;
        }
        const QRectF words = painter.fontMetrics().boundingRect(QRect(0, 0, int(r.width() * k_widest), 1 << 20),
                                                                Qt::AlignHCenter | Qt::TextWordWrap, texts[t].text);
        const QSizeF size(words.width() + 1.8 * em, words.height() + 1.2 * em);
        const QRectF balloon(QPointF(left ? r.left() + inset : r.right() - inset - size.width(), y), size);
        painter.setBrush(k_paper);
        painter.setPen(QPen(look.line, std::max(1.0, 0.08 * em)));
        painter.drawRoundedRect(balloon, em, em);
        painter.drawText(balloon, Qt::AlignCenter | Qt::TextWordWrap, texts[t].text);
        y = balloon.bottom() + 0.6 * em;
    }
}

}  // namespace Storyboard
