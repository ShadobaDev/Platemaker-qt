#include "flash.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QGraphicsObject>
#include <QGraphicsScene>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <limits>

namespace Flash {
namespace {

//! What a flash is at a moment: how much colour is left, and whether the frame still stands.
struct Glow
{
    QColor colour;
    double opacity = k_opacity;
    bool   framed  = false;

    //! Over @p rect, the frame wholly inside it: as wide on screen at any zoom, and nothing drawn past @p rect.
    void paint(QPainter& p, const QRectF& rect) const
    {
        QColor fill = colour;
        fill.setAlphaF(float(opacity));
        p.fillRect(rect, fill);
        if (framed) {
            QPen pen(colour, k_frameWidth);
            pen.setCosmetic(true);
            pen.setJoinStyle(Qt::MiterJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            const qreal inset = k_frameWidth / 2.0 / p.worldTransform().m11();   // half the pen, in this unit
            p.drawRect(rect.adjusted(inset, inset, -inset, -inset));
        }
    }
};

//! Deletes its parent at the author's first click or key anywhere in the application (an application-wide filter:
//! a click on another window counts too).
class UntilInput : public QObject
{
public:
    explicit UntilInput(QObject* owner)
        : QObject(owner)
    {
        qApp->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::KeyPress)
            parent()->deleteLater();
        return false;
    }
};

//! Runs @p glow on @p owner: the fade, then the frame's end; @p owner is deleted when both are over.
void start(QObject* owner, Glow& glow, int frameMs, const std::function<void()>& repaint)
{
    glow.framed = frameMs > 0 || frameMs == k_untilInput;
    auto* fade  = new QVariantAnimation(owner);
    fade->setStartValue(k_opacity);
    fade->setEndValue(0.0);
    fade->setDuration(k_fadeMs);
    QObject::connect(fade, &QVariantAnimation::valueChanged, owner, [&glow, repaint](const QVariant& v) {
        glow.opacity = v.toDouble();
        repaint();
    });
    if (frameMs == k_untilInput) {
        new UntilInput(owner);
    } else {
        QTimer::singleShot(frameMs, owner, [&glow, repaint] {
            glow.framed = false;
            repaint();
        });
        QTimer::singleShot(std::max(k_fadeMs, frameMs), owner, &QObject::deleteLater);
    }
    fade->start();
}

class OverWidget : public QWidget
{
public:
    OverWidget(QWidget* over, const QColor& colour, int frameMs)
        : QWidget(over)
    {
        m_glow.colour = colour;
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(over->rect());
        over->installEventFilter(this);   // its box grows as its text is laid out: so does this
        raise();
        show();
        start(this, m_glow, frameMs, [this] { update(); });
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Resize)
            setGeometry(static_cast<QWidget*>(watched)->rect());
        return false;
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        m_glow.paint(p, rect());
    }

private:
    Glow m_glow;
};

class InScene : public QGraphicsObject
{
public:
    InScene(const QRectF& rect, const QColor& colour, int frameMs)
        : m_rect(rect)
    {
        m_glow.colour = colour;
        setZValue(std::numeric_limits<qreal>::max());
        setAcceptedMouseButtons(Qt::NoButton);
        start(this, m_glow, frameMs, [this] { update(); });
    }

    QRectF boundingRect() const override { return m_rect; }   // Glow::paint() draws nothing past it

    //! None: a click finds the object under it (QGraphicsScene::itemAt() goes by shape).
    QPainterPath shape() const override { return {}; }

    void paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) override { m_glow.paint(*p, m_rect); }

private:
    QRectF m_rect;
    Glow   m_glow;
};

} // namespace

void overWidget(QWidget* over, const QColor& colour, int frameMs)
{
    new OverWidget(over, colour, frameMs);
}

QGraphicsObject* inScene(QGraphicsScene* scene, const QRectF& rect, const QColor& colour, int frameMs)
{
    auto* item = new InScene(rect, colour, frameMs);
    scene->addItem(item);
    return item;
}

} // namespace Flash
