#ifndef STRIPEDIT_BUBBLEOBJECT_HPP
#define STRIPEDIT_BUBBLEOBJECT_HPP

#include <QImage>
#include <QList>
#include <QPainterPath>

#include "objects/object.hpp"
#include "composition.hpp"
#include "painter.hpp"

namespace StripEdit {

/**
 * \brief An object Platemaker authored, a balloon or a text: a \c Composition drawn from its parameters.
 *
 * Drawn from the **authoring model**, not from the file it will be written to — so typing updates the
 * strip with no round-trip, and the preview is the render because both go through Painter::paint().
 *
 * Its tails are the object's handles: a tail tip is a draggable point that may sit well outside the
 * balloon, which is why the drawn extent is computed rather than taken from the box.
 */
class BubbleObject : public Object
{
    Q_OBJECT

public:
    /**
     * \brief Constructs a new bubble object.
     * \param uid The unique identifier for the object.
     * \param composition What the bubble is.
     * \param parent The parent graphics item.
     */
    BubbleObject(QString uid, Composition composition, QGraphicsItem* parent = nullptr);

    /**
     * \brief Returns the kind of the object.
     * \return The kind of the object.
     */
    [[nodiscard]] Kind    kind() const override { return Kind::Bubble; }

    //! A tail whose tip lies inside the balloon draws nothing; its handle is the chrome's only.
    [[nodiscard]] bool handleDrawn(int index) const override;
    [[nodiscard]] bool isTip(int index) const override;
    [[nodiscard]] ElementId bodyAt(const QPointF& local) const override;
    [[nodiscard]] QRectF    bodyBox(ElementId id) const override;
    [[nodiscard]] QRectF frameBox() const override;
    [[nodiscard]] bool   isChain() const override;
    [[nodiscard]] QPainterPath hitArea() const override;
    //! A mask object's: where it hides an object below it, in its own coordinates; what an Applied one is pressed on.
    void setCovered(const QPainterPath& covered) { m_covered = covered; }
    /**
     * \brief Returns the label for the object.
     * \return The label for the object.
     */
    [[nodiscard]] QString label() const override;

    /**
     * \brief Adopts new authoring values and repaints (handles a size change, so it may resize the object).
     */
    void setComposition(const Composition& c) override;

    /**
     * \brief Shows \p img — the library's own rasterisation of this bubble — instead of the local paths.
     *
     * How a Marker or Ink bubble is previewed. Its style is an SVG filter, so the effect exists only once
     * librsvg has rasterised it; Qt implements neither feTurbulence nor feDisplacementMap and would
     * quietly draw the unfiltered outline. Rather than approximate it, the editor asks the library for
     * the same pixels the render will bake.
     *
     * Dropped whenever the composition changes, so a stale rendering is never shown as current; the owner
     * supplies a fresh one after the edit has settled and been written. A null image means "draw the
     * paths", which is what a bubble without a filter (Clean, Flash) always does.
     * 
     * \param img The library's rasterisation of this bubble, or a null image to show the local paths.
     */
    void setSharpRaster(const QImage& img);

    /**
     * \brief A censor that obscures: what is below it, obscured by the library (\c obscureRgba()), an image of the strip
     *        whose top-left lies at @p at on it. Drawn through the censor's area, where it was read: while the censor
     *        moves, until the next one, the old patch is seen through its new place. Null: drawn as its area.
     */
    void setPatch(const QImage& patch, const QPoint& at);

    //! The fonts changed under the same composition — one added or removed. The words are re-set in whatever is
    //! available now; the owner hands over a fresh rasterisation, since the old one used the old fonts.
    void refreshFonts();

    /**
     * \brief Outlines body @p body as a held tail's target: in red when releasing joins it, in grey dashes when the two
     *        cannot join there (@p refused). None puts it out.
     */
    void setJoinLight(ElementId body, bool refused = false);

    /**
     * \brief Returns the size of the bubble's box.
     * \return The size of the bubble's box.
     */
    [[nodiscard]] QSizeF boxSize() const override { return QSizeF(sizeOf(m_composition)); }
    [[nodiscard]] QPointF boxCorner() const override { return sizedCorner(m_composition); }

    [[nodiscard]] bool         canEditShape() const override;
    [[nodiscard]] QPainterPath editOutline() const override;

protected:
    /**
     * \brief Paints the bubble object.
     * \param painter The painter to use for painting.
     */
    void                  paintContent(QPainter& painter) override;
    /**
     * \brief Computes the bounding rectangle of the bubble object.
     * \return The bounding rectangle of the bubble object.
     */
    [[nodiscard]] QRectF  computeBounds() const override;
    /**
     * \brief Sets the size of the bubble's box; every tail tip moves by @p handleShift, so it keeps
     *        pointing where it pointed on the strip.
     * \param size The new size.
     * \param handleShift How far the box's top-left moved, negated, in the bubble's own units.
     */
    void                  setBoxSize(QSizeF size, const QPointF& handleShift) override;

    /**
     * \brief Returns the number of handles for the bubble object.
     * \return The number of handles for the bubble object.
     */
    [[nodiscard]] int     handleCount() const override;
    /**
     * \brief Returns the position of a handle for the bubble object.
     * \param index The index of the handle.
     * \return The position of the handle.
     */
    [[nodiscard]] QPointF handlePos(int index) const override;
    /**
     * \brief Sets the position of a handle for the bubble object.
     * \param index The index of the handle.
     * \param local The new position of the handle.
     */
    void                  setHandlePos(int index, const QPointF& local) override;

private:
    void rebuild();             //!< Re-resolves the cached paths after the composition changed, then re-measures the extent.
    QImage       m_sharp;       //!< Library rasterisation shown at rest for a filtered bubble (see above).
    QImage       m_patch;       //!< A censor's patch (setPatch()), and where on the strip its top-left lies.
    QPoint       m_patchAt;
    Painter::Paths m_paths;     //!< The paths it is drawn from, cached so a repaint resolves no geometry.
    QList<bool>  m_tailDrawn;   //!< Per tail: whether it is drawn (its tip is outside the balloon).
    ElementId    m_joinLight;       //!< The body outlined as a held tail's target (setJoinLight()); none for none.
    bool         m_joinRefused = false;   //!< That target cannot be joined: outlined grey, dashed.
    QPainterPath m_covered;     //!< A mask object's: where it hides something (setCovered()).
};

}  // namespace StripEdit

#endif // STRIPEDIT_BUBBLEOBJECT_HPP
