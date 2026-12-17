#include "objects/bubbleobject.hpp"
#include "painter.hpp"
#include "styles.hpp"
#include "handles.hpp"

#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <utility>

namespace StripEdit {

namespace {

//! The outline of the bubble a held tail would join: the red of a warning, as the overflow's frame.
const QColor k_joinLightColour(220, 40, 40);
//! Its pen's width, in screen pixels.
constexpr qreal k_joinLightWidth = 3.0;
//! The outline of a bubble a held tail cannot join (Chain::canJoinByTail()): grey, dashed, as a disabled control.
const QColor k_joinRefusedColour(128, 128, 128);
//! A Hued mask object's black and white over the strip: half, the author's (Mask::hued).
constexpr qreal k_huedOpacity = 0.5;
//! A censor that obscures with no patch yet: its area, this see-through.
constexpr qreal k_censorMarkOpacity = 0.5;

}  // namespace

BubbleObject::BubbleObject(QString uid, Composition composition, QGraphicsItem* parent)
    : Object(std::move(uid), parent)
{
    m_composition = std::move(composition);
    rebuild();
}

QString BubbleObject::label() const
{
    return objectLabel(m_composition);
}

void BubbleObject::rebuild()
{
    // Resolve once, here, and keep the paths: paint() must not rebuild an eleven-circle union or re-lay
    // a text document on every scroll and selection change.
    m_paths     = Painter::resolve(m_composition);
    m_tailDrawn = m_composition.balloon ? Geometry::tailsDrawn(*m_composition.balloon, m_composition.seed)
                                        : QList<bool>();
    refreshBounds();
}

QRectF BubbleObject::computeBounds() const
{
    return Geometry::boundsOf(m_composition, m_paths.silhouette, m_paths.texts);
}

void BubbleObject::setComposition(const Composition& c)
{
    // The same values are not an edit: there is nothing to re-resolve, and the rasterisation still
    // describes them. A settled edit is written here a second time, by the commit that follows the
    // preview it was already drawn from, and re-laying an eleven-circle union and a text document for
    // it would be work for a picture that cannot change.
    if (c == m_composition)
        return;

    // Whatever was rasterised described the previous composition. Showing it now would be showing an edit
    // that has not happened; the owner hands over a fresh one once this one settles.
    m_sharp       = QImage();
    m_composition = c;
    // A tail can reach outside the balloon, so the drawn extent moves for more reasons than a resize:
    // aiming one, bending it, or adding a second all change what this object covers.
    rebuild();
    update();
}

void BubbleObject::refreshFonts()
{
    m_sharp = QImage();
    rebuild();
    update();
}

void BubbleObject::setSharpRaster(const QImage& img)
{
    if (m_sharp.size() == img.size() && m_sharp.cacheKey() == img.cacheKey())
        return;
    m_sharp = img;
    update();
}

void BubbleObject::setPatch(const QImage& patch, const QPoint& at)
{
    if (m_patch.cacheKey() == patch.cacheKey() && m_patchAt == at)
        return;
    m_patch   = patch;
    m_patchAt = at;
    update();
}

void BubbleObject::setBoxSize(QSizeF size, const QPointF& handleShift)
{
    const QSize newBox(qRound(size.width()), qRound(size.height()));
    const QSize oldBox = sizeOf(m_composition);
    if (newBox == oldBox && handleShift.isNull())
        return;

    // **A tip stays where it points.** It is aimed at a speaker, and resizing the balloon does not move
    // the speaker — so the tip keeps its place on the strip, which in the balloon's own units means
    // moving back by however far the box's corner moved. **Its base width stays too**: it is the author's,
    // set in the tail's own section, and a resize is not a reason to change it.
    Composition next = m_composition;
    if (next.balloon)
        for (BalloonTail& t : next.balloon->tails)
            t.tail.tip += handleShift;
    resize(next, newBox);
    emit compositionEdited(uid(), next);
}

bool BubbleObject::handleDrawn(int index) const
{
    return isTip(index) && m_tailDrawn.value(index, false);
}

ElementId BubbleObject::bodyAt(const QPointF& local) const
{
    return isChain() ? Geometry::bodyAt(*m_composition.balloon, m_composition.seed, local) : ElementId();
}

void BubbleObject::setJoinLight(ElementId body, bool refused)
{
    if (body == m_joinLight && refused == m_joinRefused)
        return;
    m_joinLight   = body;
    m_joinRefused = refused;
    update();
}

QRectF BubbleObject::bodyBox(ElementId id) const
{
    if (m_composition.balloon)
        for (const Body& b : m_composition.balloon->bodies)
            if (b.id == id)
                return QRectF(b.place.pos, QSizeF(b.size));
    return {};
}

bool BubbleObject::isChain() const
{
    return m_composition.balloon && m_composition.balloon->bodies.size() > 1;
}

QRectF BubbleObject::frameBox() const
{
    return isChain() ? frameOf(m_composition) : Object::frameBox();
}

QPainterPath BubbleObject::hitArea() const
{
    // A mask object is pressed where it is seen: all of it when selected or Hued; Applied, only where it hides
    // something (setCovered()), so a press on the bare strip cannot take a mask nobody sees.
    if (isMaskObject(m_composition))
        return isSelected() || m_composition.mask->hued ? Object::hitArea() : m_covered;
    // The box, and the outline drawn from it: a flash's spikes and a chain's bridges reach past the box, and
    // a press on what is drawn takes the object. Every bubble's box, for a chain.
    QPainterPath p = m_paths.silhouette;
    p.setFillRule(Qt::WindingFill);
    if (!isChain()) {
        p.addPath(Object::hitArea());
        return p;
    }
    for (const Body& b : m_composition.balloon->bodies)
        p.addRect(QRectF(b.place.pos, QSizeF(b.size)));
    return p;
}

bool BubbleObject::isTip(int index) const
{
    return index >= 0 && index < handleCount() && !m_composition.balloon->tails.at(index).isBridge();
}

int BubbleObject::handleCount() const
{
    return m_composition.balloon ? int(m_composition.balloon->tails.size()) : 0;
}

QPointF BubbleObject::handlePos(int index) const
{
    if (index < 0 || index >= handleCount())
        return {};
    return m_composition.balloon->tails.at(index).tail.tip;
}

void BubbleObject::setHandlePos(int index, const QPointF& local)
{
    if (index < 0 || index >= handleCount())
        return;
    Composition next                    = m_composition;
    next.balloon->tails[index].tail.tip = local;
    emit compositionEdited(uid(), next);
}

bool BubbleObject::canEditShape() const
{
    // A patterned fill has its fade's cross, and words their text area's arrows, so a balloon
    // with no handles of its own is edited for those.
    // Lettering has the curve it is bent along, or would be: a bare text object's too.
    if (const Mask* m = pickedMask())
        return Geometry::hasShapeHandles(*m);
    const Body* body = bodyOf(m_composition, pickedBody());
    return lettered(m_composition)
        || (body
            && (Geometry::hasShapeHandles(body->shape)
                || m_composition.balloon->style.fill.fill.kind != Paint::Kind::Solid));
}

QPainterPath BubbleObject::editOutline() const
{
    if (const Mask* m = pickedMask())
        return Geometry::maskOutline(*m, m_composition.seed);
    QPainterPath out = Geometry::warpCurves(m_composition, markedWords());
    if (const Body* own = bodyOf(m_composition, pickedBody()))
        out.addPath(Geometry::outlineOf(*own, Geometry::balloonRect(*m_composition.balloon, *own), m_composition.seed));
    return out;
}

void BubbleObject::paintContent(QPainter& painter)
{
    // A mask object draws nothing of its own, but Hued. Selected, the strip is dimmed round it (the controller's).
    if (isMaskObject(m_composition)) {
        if (m_composition.mask->hued)
            Painter::paintHued(painter, m_composition, k_huedOpacity);
        return;
    }
    // Styled: show the library's rendering, at rest and while the whole object is carried, which moves
    // it and changes nothing it draws. A drag that reshapes it (a tail, a grip, a node) shows the paths
    // instead: they follow the mouse, and a rasterisation cannot be produced per mouse-move anyway.
    // The library's rendering has the mask cut already; the paths are cut here, as it cuts them.
    // A censor that obscures: its patch through its area, the patch laid where it was read on the strip.
    const bool obscures = isObscuring(m_composition);
    if (obscures && !m_patch.isNull()) {
        QBrush patch(m_patch);
        patch.setTransform(QTransform::fromTranslate(m_patchAt.x(), m_patchAt.y()) * sceneTransform().inverted());
        Painter::paintCut(painter, m_composition, contentBounds(), [&](QPainter& p) {
            p.setPen(Qt::NoPen);
            p.setBrush(patch);
            p.drawPath(m_paths.silhouette);
        });
    } else if (!m_sharp.isNull() && !obscures && (!isDragging() || dragGrip() == Grip::Body)) {
        painter.drawImage(contentBounds().topLeft(), m_sharp);
    } else {
        painter.save();
        if (obscures)
            painter.setOpacity(k_censorMarkOpacity);
        Painter::paintCut(painter, m_composition, contentBounds(),
                          [this](QPainter& p) { Painter::paintPaths(p, m_composition, m_paths); });
        painter.restore();
    }

    // The bubble a held tail would join, or cannot, outlined over the drawing.
    const Body* lit = !m_joinLight.isNull() ? bodyOf(m_composition, m_joinLight) : nullptr;
    if (!lit)
        return;
    QPen pen(m_joinRefused ? k_joinRefusedColour : k_joinLightColour, k_joinLightWidth,
             m_joinRefused ? Qt::DashLine : Qt::SolidLine);
    pen.setCosmetic(true);   // as wide on screen at any zoom
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(Geometry::outlineOf(*lit, Geometry::balloonRect(*m_composition.balloon, *lit), m_composition.seed));
}

}  // namespace StripEdit
