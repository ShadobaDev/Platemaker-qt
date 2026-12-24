#ifndef STRIPEDIT_OBJECT_HPP
#define STRIPEDIT_OBJECT_HPP

#include <QGraphicsObject>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include <platemaker/models/processing_steps.hpp>

#include "composition.hpp"
#include "handles.hpp"
#include "objects/resize.hpp"
#include "painter.hpp"   // Painter::Cut: a mask object taken from what this draws
#include "shapes.hpp"

namespace StripEdit {

/**
 * \brief One thing placed on the strip — whatever kind it is.
 *
 * Everything an author does to an object is the same for every kind of object: select it, move it,
 * drag a grip, mute it, delete it, put it in front of another. All of that lives here, once. What a
 * *kind* of object adds is only what it draws, how big that drawing is, and any extra handle it offers
 * (a bubble's tail tip).
 *
 * This exists because the alternative was tested and failed. There used to be one item class that drew
 * either a bubble or an imported asset depending on whether a pixmap had been handed to it, and the
 * rest of the editor re-derived the same distinction from "is there an composition for this uid" —
 * eight separate places. Two of them were written wrong and shipped: one loaded a *default* bubble into
 * the panel for imported artwork, the other stored that default back over the artwork. Both are the
 * same mistake, and neither is expressible once the two kinds are two types.
 *
 * The item's position is the object's top-left in scene coordinates, and the scene is the strip at 1:1,
 * so `pos()` converts to the library's placement by subtracting the anchor page's top.
 *
 * **The selection chrome is not drawn here.** The box, the eight grips and the tail handles of whatever
 * is selected are one item above every object (selectionchrome.hpp), so an object stacked higher can
 * neither hide them nor take a press meant for them. This class keeps the drag itself — beginDrag(),
 * dragTo(), endDrag() — and the chrome drives it.
 *
 * Geometry edits are reported on **mouse release**, not while dragging: the owner persists each one as
 * an undo step, and a per-pixel undo history would be unusable.
 */
class Object : public QGraphicsObject
{
    Q_OBJECT

public:
    /**
     * \brief What an object is. Kept minimal on purpose — it exists for the few places that must ask.
     */
    enum class Kind { Bubble, Picture };

    //! What a press or a hover landed on — declared beside the resize maths (resize.hpp).
    using Grip = StripEdit::Grip;

    /**
     * \brief Creates an object with @p uid, parented to @p parent. The uid is the one the owner will use to
     *        feed it back to the library, and the one its composition is kept under. The parent is the scene item that owns it, and the one that will be moved when the object is dragged.
     * \param uid The unique identifier for this object, used to track it in the library and persist its state.
     * \param parent The QGraphicsItem that will be the parent of this object in the scene graph. This is typically the scene or a container item that manages multiple objects.
     */
    explicit Object(QString uid, QGraphicsItem* parent = nullptr);

    [[nodiscard]] const QString& uid() const { return m_uid; }  //!< The unique identifier for this object, used to track it in the library and persist its state.
    [[nodiscard]] virtual Kind    kind() const = 0;     //!< What kind of object this is: a bubble or an imported asset.
    [[nodiscard]] virtual QString label() const = 0;    //!< One line naming this object for the object list.

    /**
     * \brief The composition this object is — **every kind has one**.
     *
     * A balloon's is everything about it; a picture's says which file it is and what words are over it. Both
     * were the same accessor declared twice, once per subclass, so every caller that wanted one had to prove
     * which subclass it was holding first — and the write paths that only proved one of them silently dropped
     * the other.
     *
     * It is **never** a stand-in for "this object has none". Each kind keeps its composition describing what
     * it actually is, so asking any object is always safe.
     *
     * **What it shows, not what it is.** An object is a view of the document's composition (Document): it
     * changes nothing of it itself. An edit made on the canvas — a tail aimed, a grip, a node — is offered with
     * compositionEdited(), and comes back through setComposition() once the document has it.
     */
    [[nodiscard]] const Composition& composition() const { return m_composition; }

    /**
     * \brief Shows \p c, the document's, and repaints. What that costs — re-resolving paths, a resize — is the
     *        kind's own. Called only by whoever holds the document.
     */
    virtual void setComposition(const Composition& c) = 0;

    /**
     * \brief How this object blends onto the strip — mapped to the matching QPainter composition mode.
     * \param blend The blend mode to set.
     */
    void setBlend(Platemaker::Models::BlendMode blend);

    /**
     * \brief The mask objects above this one that meet it, each laid on it: taken away from what it draws, as the
     *        render's mask role takes them (Painter::paintCuts()). Repaints only when they changed.
     */
    void setCuts(const QList<Painter::Cut>& cuts);

    /**
     * \brief Greys the object out and stops interaction: its anchor page is not in the strip (see the list).
     * \param orphaned Whether the object is orphaned.
     */
    void setOrphaned(bool orphaned);

    /**
     * \brief Whether the drag that just ended was reported through dragging() — so others may have travelled.
     * \param reported Whether the drag was reported.
     */
    [[nodiscard]] bool isOrphaned() const { return m_orphaned; }

    /**
     * \brief Whether the drag that just ended was reported through dragging() — so others may have travelled.
     * \return True if the drag was reported, false otherwise.
     */
    [[nodiscard]] bool reportedDrag() const { return m_dragReported; }

    /**
     * \brief Places handle @p index at @p local and rebuilds — how an owner moves a tail that is not the one
     * \param index The handle index.
     * \param local The local position to place the handle.
     */
    void moveHandle(int index, const QPointF& local);

    /**
     * \brief Where handle @p index sits, in this object's own units.
     * \param index The handle index.
     * \return The position of the handle.
     */
    [[nodiscard]] QPointF handleAt(int index) const { return handlePos(index); }

    //! Marks @p indices as the handles of its selected tails, drawn hollow; none with an empty list.
    void setFocusedHandles(const QList<int>& indices);

    //! Whether any of its tails is selected. While one is, the box does not resize.
    [[nodiscard]] bool hasFocusedHandles() const { return !m_focusedHandles.isEmpty(); }
    //! Whether handle @p index is a selected tail's, drawn hollow.
    [[nodiscard]] bool isFocusedHandle(int index) const { return m_focusedHandles.contains(index); }

    //! Marks the words @p id as picked: their frame drawn marked, its handles first. None: the first words marked.
    void setPickedWords(ElementId id);
    /**
     * \brief The body picked on its own, one bubble of several (Subject::Body), or the mask, by its id (Subject::Mask);
     *        none for none. Its box is the chrome's, its grips resize it, a press in it moves it, and shape editing
     *        edits its outline.
     */
    void setPickedBody(ElementId id);
    [[nodiscard]] ElementId pickedBody() const { return m_pickedBody; }
    //! The drag a press began ends before anything moves: the press only picked (ObjectController::onObjectPressed()).
    void holdStill();
    //! The mask, when it is what pickedBody() names, or the object is a mask object; none otherwise.
    [[nodiscard]] const Mask* pickedMask() const;
    /**
     * \brief The box the selection chrome draws: the picked body's or mask's (pickedBody()), or the body the picked
     *        words sit on, else the object's (frameBox()), in scene coordinates.
     */
    [[nodiscard]] QRectF chromeBox() const;
    //! The words marked: those picked, or the first; none with no words.
    [[nodiscard]] ElementId markedWords() const;

    //! How many extra draggable points this object has — a bubble's tail tips.
    [[nodiscard]] int tipCount() const { return handleCount(); }

    /**
     * \brief Shape editing: the outline's own handles instead of the box's grips.
     *
     * Switched by the controller, which decides which object is being edited; the selection chrome reads
     * it, traces the outline and draws the shape handles, and hides the box's grips while it is on.
     * Switching it off forgets the picked node.
     */
    void setShapeEditing(bool on);
    [[nodiscard]] bool shapeEditing() const { return m_shapeEditing; }

    //! Whether this object has handles to edit: a balloon's outline, a fade's cross, words' frame.
    [[nodiscard]] virtual bool canEditShape() const { return false; }

    /**
     * \brief The handles the chrome offers besides the grips and the tips, in item coordinates: while the shape
     *        is edited, those of shape editing (Geometry::handlesOf(), none unless canEditShape()); with one tail
     *        picked, its anchors (Geometry::tailHandles()); none otherwise.
     */
    [[nodiscard]] QList<Geometry::Handle> shapeHandles() const;
    /**
     * \brief A double-click on handle @p index of shapeHandles(): what it sets put back (Geometry::Handle::reset),
     *        reported as a settled edit.
     * \return Whether anything changed.
     */
    bool resetShapeHandle(int index);
    //! The bare outline shape editing traces, and the curves its words are bent along, in item coordinates. None by
    //! default.
    [[nodiscard]] virtual QPainterPath editOutline() const { return {}; }

    //! The node picked last in shape editing (the last of pickedVertices()); -1 for none.
    [[nodiscard]] int pickedVertex() const { return m_pickedVertices.isEmpty() ? -1 : m_pickedVertices.last(); }
    //! The nodes picked in shape editing, in the order they were picked: what Delete, *Point type* and a
    //! drag of any of them act on.
    [[nodiscard]] const QList<int>& pickedVertices() const { return m_pickedVertices; }
    //! Whose nodes pickedVertices() are: a body's id (its outline) or words' (their warp); none for none picked.
    [[nodiscard]] ElementId pickedElement() const { return m_pickedElement; }
    //! Picks node @p index of element @p element alone, or none with -1.
    void setPickedVertex(int index, ElementId element = {});
    //! Picks @p indices of element @p element, the last of them the one picked last.
    void setPickedVertices(const QList<int>& indices, ElementId element);
    //! Picks the node shape handle @p index of shapeHandles() belongs to; a handle of no node changes nothing.
    void pickNodeOf(int index);

    //! The grip of the drag under way, or of the last one: what a settled drag was.
    [[nodiscard]] Grip dragGrip() const { return m_dragGrip; }

    //! The shape handle being pressed or dragged, as an index of shapeHandles(); -1 for none.
    [[nodiscard]] int activeShapeHandle() const { return m_active == Grip::Shape ? m_activeHandle : -1; }

    //! Where the drag under way, or the last one, was pressed, in scene coordinates.
    [[nodiscard]] QPointF pressScenePos() const { return m_startScenePos; }

    /**
     * \brief Whether handle @p index can be seen on the strip — false for a tail whose tip is inside the
     *        balloon, which draws nothing.
     *
     * Such a tip is still grabbable, but only through the selection chrome, where its handle is drawn: a
     * press on a spot that shows nothing must move the object, not aim a tail nobody can see.
     */
    [[nodiscard]] virtual bool handleDrawn(int index) const { Q_UNUSED(index) return true; }

    //! Whether handle @p index is a tip at all: a bridge between two bubbles is counted as a tail and has none.
    [[nodiscard]] virtual bool isTip(int index) const { Q_UNUSED(index) return true; }

    /**
     * \brief The body a press at @p local lands in, one bubble of a balloon of several, by its id; none for none:
     *        an object of one body, or a press outside every body (on a bridge, a tail).
     */
    [[nodiscard]] virtual ElementId bodyAt(const QPointF& local) const { Q_UNUSED(local) return {}; }
    //! Body @p id's box, in item coordinates; empty when there is no such body.
    [[nodiscard]] virtual QRectF bodyBox(ElementId id) const { Q_UNUSED(id) return {}; }
    /**
     * \brief The rectangle the object is moved by and framed with, in item coordinates: its box, or a chain's
     *        every bubble (frameOf()). A chain's frame has no grips (isChain()).
     */
    [[nodiscard]] virtual QRectF frameBox() const { return box(); }
    //! Whether the object is a balloon of several bubbles: resized one bubble at a time, never as a whole.
    [[nodiscard]] virtual bool isChain() const { return false; }
    //! Where a press reaches the object, in item coordinates: its frame; a chain's every bubble and bridge.
    [[nodiscard]] virtual QPainterPath hitArea() const;

    /**
     * \brief True when a resize keeps the box's aspect: imported artwork, whose height follows its file's, which
     *        is also what anyone dragging the corner of a logo meant. Such an object is offered no edge grips.
     */
    [[nodiscard]] virtual bool keepsAspect() const { return false; }

    //! The box — what the grips move — in item coordinates, and in the scene's.
    [[nodiscard]] QRectF box() const { return QRectF(boxCorner(), boxSize()); }
    [[nodiscard]] QRectF sceneBox() const { return mapRectToScene(box()); }

    /**
     * \brief Starts a drag of @p grip (and @p handle, for Grip::Handle) at @p scenePos.
     *
     * The object's own mouse handling calls this, and so does the selection chrome, which draws the
     * grips above every object and so takes the presses meant for them. Emits pressed().
     */
    void beginDrag(Grip grip, int handle, const QPointF& scenePos);

    //! Continues the drag to @p scenePos. Shift keeps the aspect, Ctrl resizes from the centre.
    void dragTo(const QPointF& scenePos, Qt::KeyboardModifiers modifiers);

    //! Ends the drag, reporting it through geometryCommitted() if anything changed.
    void endDrag();

    /**
     * \brief What sits under @p scenePos: a visible tail handle, the body, or nothing of this object.
     *
     * The grips are not answered here: they belong to the selection chrome (selectionchrome.hpp).
     *
     * \param scenePos The scene position to check.
     * \param handleIndex Optional pointer to store the index of the handle under the position.
     * \return Grip::Handle or Grip::Body.
     */
    [[nodiscard]] Grip gripAtScene(const QPointF& scenePos, int* handleIndex = nullptr) const;

    //! Whether selection chrome is drawn at all. See setChromeVisible().
    [[nodiscard]] static bool chromeVisible() { return s_chromeVisible; }

    /**
     * \brief Turns selection chrome off for **every** object, for one repaint.
     *
     * The box, the grips and the tail handles are the editor talking, not the comic. A repaint that has
     * to answer *what does the page look like* — the eyedropper's, which samples one composited pixel —
     * asks for them to be left out, because sampling a balloon that happens to be selected must give its
     * fill and not the highlight colour.
     *
     * \param on Whether to show or hide the chrome.
     */
    static void setChromeVisible(bool on);

    /**
     * \brief What this object actually draws, in item coordinates — origin may be negative.
     *
     * The offset between the item's position (the box's top-left) and the artwork's own top-left, which
     * is what the library's record stores. A bubble's tail pointing up or left pushes the artwork above
     * or left of the box; imported artwork has no such offset, because its pixmap starts at the origin.
     *
     * \return The rectangle representing the content bounds of the object.
     */
    [[nodiscard]] QRectF contentBounds() const { return m_bounds; }

    /**
     * \brief The rectangle the grips move — the object's own size, before any tail.
     *
     * Not stored here: a bubble's box *is* its composition's, and holding a second copy is how the two
     * drift apart. Each kind answers from wherever its size actually lives.
     */
    [[nodiscard]] virtual QSizeF boxSize() const = 0;
    //! Where that rectangle starts, in item coordinates.
    [[nodiscard]] virtual QPointF boxCorner() const { return {}; }

    QRectF boundingRect() const override;   //!< The rectangle that contains the object and its tail tips, in item coordinates.

    /**
     * \brief What is actually clickable: the box, and the tail tips that can be seen.
     *
     * Qt's default is `boundingRect()`, and this class's bounding rect is the drawn extent padded for
     * handles — for a bubble that is one rectangle enclosing the balloon *and* wherever its tail points,
     * most of which is empty. So a click in the blank space beside a tail selected the bubble, and with
     * two that overlap, the upper one's rectangle reached down over the lower one's body and swallowed
     * presses meant for it.
     *
     * The box is the hit area because the box is the object: a balloon is inscribed in it, a text block
     * fills it, artwork is drawn into it. The tail *tips* are added because they are grabbable — those
     * that are drawn; a tip hidden inside its balloon is reachable through the selection chrome only.
     * The grips are the chrome's too. The tail's shaft is deliberately left out — it is a thin sliver a
     * long way from anything anyone is aiming at.
     *
     * \return The shape that defines the clickable area of the object, in item coordinates.
     */
    QPainterPath shape() const override;

    /**
     * \brief Draws the object.
     * \param painter The painter to use.
     * \param option The style option for the graphics item.
     * \param widget The widget to draw on.
     */
    void   paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) final;

signals:
    /**
     * \brief A move / resize / handle drag has settled — the owner reads pos() and the object and persists it.
     * \param uid The unique identifier of the object.
     */
    void geometryCommitted(const QString& uid);
    /**
     * \brief A drag on the canvas made object @p uid's composition @p next — live, at every move. The document
     *        takes it and shows it back (setComposition()); the release reports geometryCommitted().
     */
    void compositionEdited(const QString& uid, const Composition& next);

    //! The picked nodes changed (pickedVertices()): what Delete and *Point type* act on.
    void pickedVertexChanged();

    //! A press on a handle of the frame of words @p id that are not picked: the controller picks them.
    void wordsPressed(const QString& uid, ElementId id);
    /**
     * \brief A press landed in body @p id of a balloon of several, without Alt: the drag moves that body.
     *        Sent after pressed(), so the owner can let words picked by the same press stand.
     */
    void bodyPressed(const QString& uid, ElementId id);

    /**
     * \brief The object was pressed — on handle @p handle, or on anything else when it is -1.
     *
     * Emitted after the base class has done its selecting, so the owner can narrow a selection it has
     * already heard about: a press on a tail's handle selects that tail, and a press on the balloon while
     * one of its tails is selected selects the balloon again.
     *
     * \param uid The unique identifier of the object.
     * \param handle The index of the handle that was pressed, or -1 if the press was on the body of the object.
     */
    void pressed(const QString& uid, int handle);

    /**
     * \brief This object is being dragged — @p delta from where the press landed, in scene units.
     *
     * Emitted per mouse-move while a drag is live, *after* this object has placed itself. @p handle is
     * the tail being aimed, or -1 for a move of the body.
     *
     * The object moves itself and nothing else: **who else travels is the selection's business**, and the
     * selection belongs to the controller. An object that reached for its neighbours would need to know
     * what is selected, and a tail of some *other* balloon is not something it could reach at all.
     *
     * \param uid The unique identifier of the object.
     * \param delta The change in position from the original press point, in scene coordinates.
     * \param handle The index of the handle being dragged, or -1 if the body
     */
    void dragging(const QString& uid, const QPointF& delta, int handle);

    /**
     * \brief Something the selection chrome draws has changed: position, size, selection, a tail, scale.
     *
     * The chrome is a separate item above every object, so it cannot see this one change; it is told.
     */
    void chromeChanged();

    //! The object was double-clicked: how shape editing is asked for.
    void doubleClicked(const QString& uid);

protected:

    /** \brief Draws the object itself, in item coordinates. Blending is the base class's job. */
    virtual void paintContent(QPainter& painter) = 0;

    /** \brief The extent this object draws into, recomputed whenever its geometry changes. */
    [[nodiscard]] virtual QRectF computeBounds() const = 0;

    /**
     * \brief Applies a new box size, the box's top-left having moved so that anything in item units has
     *        to move by @p handleShift to stay where it is on the strip.
     *
     * A kind with handles (a bubble's tail tips) moves them by exactly that: a tip is aimed at a
     * speaker, and the speaker did not move because the balloon was resized.
     */
    virtual void setBoxSize(QSizeF size, const QPointF& handleShift) = 0;

    /** \brief Extra draggable points in item coordinates — a bubble's tail tips. None by default. */
    [[nodiscard]] virtual int     handleCount() const { return 0; }
    /** \brief Where handle @p index sits, in item coordinates. None by default. */
    [[nodiscard]] virtual QPointF handlePos(int index) const { Q_UNUSED(index) return {}; }
    /** \brief Places handle @p index at @p local, in item coordinates. None by default. */
    virtual void                  setHandlePos(int index, const QPointF& local) { Q_UNUSED(index) Q_UNUSED(local) }

    //! A grip's size in this object's own units at the current zoom: what a handle needs to stay clear of another.
    [[nodiscard]] qreal gripSpanHere() const;

    /** \brief Recomputes the drawn extent from computeBounds(), announcing a geometry change if it moved. */
    void refreshBounds();

    /**
     * \brief True while a grip is being dragged.
     *
     * A kind that shows a pre-rendered image at rest has to fall back to drawing itself here: the image
     * cannot be re-made per mouse-move, and the paths follow the mouse.
     *
     * \return True if a grip is being dragged, false otherwise.
     */
    [[nodiscard]] bool isDragging() const { return m_active != Grip::None; }

    void mousePressEvent(QGraphicsSceneMouseEvent* e) override;     //!< Starts a drag, or selects the object if it was not already selected.
    void mouseMoveEvent(QGraphicsSceneMouseEvent* e) override;      //!< Moves the object or a handle, reporting the delta to the owner.
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* e) override;   //!< Ends a drag, reporting the final position to the owner.
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* e) override;   //!< Asks for shape editing.
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override;   //!< Tells the chrome.

    /** \brief Written by each kind's setComposition(), read by everyone through composition(). See above. */
    Composition m_composition;

private:
    /** \brief Which grip is under \p local. For Grip::Handle, \p handleIndex receives which one. */
    [[nodiscard]] Grip   gripAt(const QPointF& local, int* handleIndex = nullptr) const;
    [[nodiscard]] QRectF handleRect(int index) const;   //!< The rectangle a handle occupies, in item coordinates.

    /**
     * \brief A press on shape handle @p index of shapeHandles(). True when the press alone changed the
     *        composition (a "+" adding a node), so the drag is reported even if the pointer never moves.
     */
    bool beginShapeDrag(int index);
    //! Continues the drag of the shape handle pressed in beginShapeDrag() to @p scenePos.
    void dragShapeTo(const QPointF& scenePos);
    //! What a handle's owner needs from this object at a drag, in the composition's units: the radius dot's
    //! clearance and the picked nodes.
    [[nodiscard]] Geometry::HandleContext handleContext() const;

    Composition      m_shapeStart;            //!< The composition at a shape handle's press; the drag works against it.
    QPointF          m_shapeStartPos;         //!< pos() at that press: a node dragged past the box moves the item.
    Geometry::Handle m_shapeHandle;           //!< The handle being dragged, in the composition's units.
    bool             m_shapeDragOff = false;  //!< A Ctrl+press took its node out of the pick: the drag moves nothing.

    QString m_uid;                   //!< The unique identifier for this object, used to track it in the library and persist its state.
    QRectF  m_bounds;                //!< Cached content bounds — see refreshBounds().
    Platemaker::Models::BlendMode m_blend = Platemaker::Models::BlendMode::Over; //!< How this object blends onto the strip — mapped to the matching QPainter composition mode.
    QList<Painter::Cut> m_cuts;   //!< The mask objects above it that meet it (setCuts()).

    Grip    m_active = Grip::None;  //!< Grip being dragged (None = not resizing/aiming).
    int     m_activeHandle = -1;    //!< Which handle is being dragged, while m_active == Grip::Handle.
    QRectF  m_startRect;            //!< Scene box at press — resizing works against it, not per-delta.
    QPointF m_startScenePos;        //!< Cursor at press, in scene coordinates.
    QPoint  m_pressScreenPos;       //!< ...and on the screen, where the drag distance is measured.
    bool    m_moved    = false;     //!< Whether this press actually changed anything worth reporting.
    bool    m_orphaned = false;     //!< True when the anchor page is not in the strip, so the object is greyed out and cannot be moved.
    QList<int> m_focusedHandles;   //!< The selected tails' handles, drawn hollow.
    ElementId  m_pickedWords;      //!< See setPickedWords().
    ElementId  m_pickedBody;       //!< See setPickedBody().
    ElementId  m_dragBody;         //!< The body this drag moves (bodyPressed()); none when it moves the object.
    bool       m_wasSelected = false;   //!< Whether the object was selected before this press: a click goes through.
    Composition m_dragStart;       //!< The composition at the press, which a body's drag is measured from.
    ElementId  m_resizeBody;       //!< The body a grip's drag resizes (the picked one); none when it resizes the object.
    Grip    m_dragGrip = Grip::None;   //!< The grip of the drag under way or the last one (dragGrip()).
    bool    m_shapeEditing = false;    //!< See setShapeEditing().
    QList<int> m_pickedVertices;       //!< See pickedVertices().
    ElementId  m_pickedElement;        //!< See pickedElement().

    bool m_dragReported = false;    //!< A drag was live, so the owner may have moved others along.

    static bool s_chromeVisible;    //!< Off while something samples what is drawn. See setChromeVisible().
};

}  // namespace StripEdit

#endif // STRIPEDIT_OBJECT_HPP
