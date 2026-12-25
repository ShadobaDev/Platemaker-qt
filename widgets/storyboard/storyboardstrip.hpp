#pragma once

#include "storyboard.hpp"

#include <QAbstractScrollArea>
#include <QTimer>

#include <optional>

/**
 * \brief The storyboard, drawn: each panel's frame with its number, what it shows and its words, moved and resized by
 *        hand.
 *
 * It shows a script it is given and says the script an edit makes (edited()); keeping it is its owner's. The words are
 * drawn as balloons of about the size the Balloon tool letters in, so a frame with too little room for them is seen.
 *
 * A frame is dragged by its inside and resized by its edges, sticking to the strip's sides and middle; Alt moves or
 * resizes it alone (Storyboard::move()), Esc takes a drag back. The arrows move the picked one. The wheel scrolls, with Ctrl it
 * zooms, and the middle button drags the view, as on the strip.
 */
class StoryboardStrip : public QAbstractScrollArea
{
    Q_OBJECT
public:
    explicit StoryboardStrip(QWidget* parent = nullptr);

    //! Shows @p script, the strip drawn @p drawingWidth pixels wide at 100 %.
    void setScript(const Script::Document& script, int drawingWidth);
    [[nodiscard]] const QList<Storyboard::Placed>& panels() const { return m_panels; }

    [[nodiscard]] int picked() const { return m_picked; }
    //! Picks panel @p panel (-1: none), and with @p reveal scrolls to it.
    void pick(int panel, bool reveal);

    [[nodiscard]] double zoom() const { return m_zoom; }
    void setZoom(double zoom);   //!< About the middle of what is seen; 1: a drawing pixel to a screen pixel.
    void fit();                  //!< The strip as wide as the view.
    void fitPanels();            //!< A few panels seen at once, the strip no wider than the view.

signals:
    void edited(const Script::Document& script, const QString& undoText);
    void pickedByHand(int panel);
    void describeRequested(int panel);   //!< Double-clicked: its description is to be typed.
    void zoomChanged();

protected:
    bool event(QEvent* event) override;   //!< Esc is a drag's before any shortcut's.
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    //! What is under a point: a panel, and the edges near enough to pull (none: its inside).
    struct Hit
    {
        int       panel = -1;
        Qt::Edges edges;
    };
    //! A frame being moved or resized: the script as it was, so that every step starts from there.
    struct Drag
    {
        Hit              hit;
        QPointF          from;   //!< Where it was pressed, on the strip.
        Script::Document before;
        bool             moved = false;
    };

    [[nodiscard]] double  scale() const { return m_zoom * m_drawingWidth; }   //!< Screen pixels to the strip's width.
    [[nodiscard]] QPointF origin() const;                                     //!< The strip's top left, in the viewport.
    [[nodiscard]] QRectF  shown(const QRectF& onStrip) const;
    [[nodiscard]] QPointF onStrip(QPointF shown) const { return (shown - origin()) / scale(); }
    [[nodiscard]] Hit     hitAt(QPointF at) const;
    void                  zoomAt(double zoom, QPointF at);
    void                  fitBars();
    void                  drag(QPointF at, bool alone);
    void                  endDrag(bool keep);
    void                  take(const Script::Document& script);
    void                  drawPanel(QPainter& painter, int panel) const;
    void                  drawWords(QPainter& painter, int panel) const;

    Script::Document    m_script;
    QList<Storyboard::Placed> m_panels;
    int                 m_drawingWidth;
    double              m_zoom = 1.0;
    int                 m_picked = -1;
    std::optional<Drag> m_drag;
    QTimer              m_dragScroll;       //!< Scrolls while a frame is held near the view's edge.
    int                 m_dragStep = 0;
    std::optional<QPoint> m_panFrom;        //!< The middle button's last point.
};
