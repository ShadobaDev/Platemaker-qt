#ifndef FLASH_HPP
#define FLASH_HPP

#include <QColor>
#include <QRectF>

class QGraphicsObject;
class QGraphicsScene;
class QWidget;

/**
 * \brief A change the author did not make, shown where it is: lit up in a colour that fades out, then framed in
 *        it a while. An AI assistant's writes use it, in the script and on the strip, in the agent's colour.
 *
 * Nothing it draws takes a click: the author works on through it.
 */
namespace Flash {

//! How long the colour takes to fade, how opaque it starts, and the frame's width in screen pixels.
constexpr int    k_fadeMs     = 1000;
constexpr double k_opacity    = 0.5;
constexpr int    k_frameWidth = 3;
//! As a frame's time: it stays until the author's next click or key, wherever it is.
constexpr int    k_untilInput = -1;

//! Over widget @p over, following its size; framed for @p frameMs (0: no frame; k_untilInput: until a click or key).
void overWidget(QWidget* over, const QColor& colour, int frameMs);

//! Over @p rect of @p scene, above every item, its frame as wide at any zoom; framed for @p frameMs, as overWidget().
//! The item is the scene's, gone by itself when it is over; deleting it ends it at once.
QGraphicsObject* inScene(QGraphicsScene* scene, const QRectF& rect, const QColor& colour, int frameMs);

} // namespace Flash

#endif // FLASH_HPP
