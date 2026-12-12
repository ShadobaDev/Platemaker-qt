#ifndef STRIPEDIT_CANVASINPUT_HPP
#define STRIPEDIT_CANVASINPUT_HPP

#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QString>

class QDropEvent;
class QGraphicsView;
class QMimeData;
class QRubberBand;

namespace StripEdit {

class MaskGesture;
class ObjectController;
class Placement;
struct Tool;

/**
 * \brief What a press, a drag, a drop or a wheel on the strip does — routed by the armed tool.
 *
 * The viewport's event filter. Everything that is the **canvas's** own it does: the middle-button pan
 * under every tool, the cursor (a promise about what a press would do here, so re-decided while
 * hovering), and a Create tool's drag, which goes straight to the objects. What belongs to another region
 * it **reports**: the colour pair is the rail's, zoom is the editor's, and a picture dropped from the
 * TOOL OPTIONS preview or a file manager is placed by whoever owns the import. The Editor connects those.
 *
 * Selecting, moving and dragging a handle are not here: they are what the objects do under every tool,
 * on the presses this lets through.
 */
class CanvasInput : public QObject
{
    Q_OBJECT

public:
    //! Filters @p view's viewport. @p objects answers what is under the pointer; @p placement takes a
    //! Create tool's drag, @p brush the Mask brush's.
    CanvasInput(QGraphicsView* view, ObjectController* objects, Placement* placement, MaskGesture* gesture,
                QObject* parent);

    //! The armed tool. Kept as the registry's row, which outlives this.
    void setTool(const Tool& tool);

    /**
     * \brief Re-decides the viewport cursor for the tool and whatever the pointer is over.
     *
     * Called on hover, after a press is released, when the tool changes, when the zoom changes and after
     * a feed — every moment at which either half of *(tool, target)* can have moved, including the ones
     * where the pointer itself did not.
     *
     * **Nothing else sets the viewport cursor.** The view's drag mode still writes one of its own, and
     * `cursorFor()` answers the same cursor in that state so the two agree rather than take turns.
     */
    void updateCursor();

signals:
    void pictureDropped(const QString& file, QPointF scenePos);   //!< A picture, at its own size.
    void sampleRequested(QPointF scenePos, bool secondary);       //!< The colour picker pressed here.
    void colourApplyRequested(QPointF scenePos, bool secondary);  //!< The bucket pressed here.
    void zoomStepRequested(int direction);                        //!< Ctrl+wheel: +1 in, -1 out.
    //! Another kind of drag entering, moving over or dropped on the strip, ignored until a receiver accepts it
    //! (a direct connection: before this returns).
    void otherDrag(QDropEvent* drag, QPointF scenePos);
    void dragLeft();   //!< A drag left the strip.

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    //! The picture @p mime carries, by what it *is*: one of the suffixes the import takes. Empty if none.
    [[nodiscard]] static QString droppedPicture(const QMimeData* mime);

    QGraphicsView*    m_view    = nullptr;
    ObjectController* m_objects   = nullptr;
    Placement*        m_placement = nullptr;
    MaskGesture*      m_gesture   = nullptr;
    const Tool*       m_tool    = nullptr;
    QPoint            m_panFrom {-1, -1};      //!< Last middle-button point, viewport coordinates; -1 when none.
    QPoint            m_bandFrom {-1, -1};     //!< Where shape editing's band was pressed; -1 when none.
    QRubberBand*      m_band = nullptr;        //!< Shape editing's band, made at its first drag.
    QPoint            m_pointerPos {-1, -1};   //!< Last hovered viewport point, so the cursor can be
                                               //!< re-decided when the pointer has not moved but the
                                               //!< scene under it has.
};

}  // namespace StripEdit

#endif // STRIPEDIT_CANVASINPUT_HPP
