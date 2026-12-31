#pragma once

#include "cutting.hpp"
#include "objects/striplayout.hpp"
#include "storyboard.hpp"

#include <platemaker/models/canvas_profile.hpp>
#include <platemaker/models/project_item.hpp>

#include <QAbstractScrollArea>
#include <QColor>
#include <QPointer>
#include <QTimer>

#include <optional>
#include <string>
#include <utility>
#include <vector>

class QAction;
class QPushButton;
class SceneStore;
namespace StripEdit {
class CanvasMenu;
class PageSource;
}

/**
 * \brief The storyboard, drawn: each panel's frame with its number and what it shows, moved and resized by hand.
 *
 * It shows a script it is given and says the script an edit makes (edited()); keeping it is its owner's.
 *
 * A frame is dragged by its inside and resized by its edges, sticking to the strip's sides and middle; Alt moves or
 * resizes it alone (Storyboard::move()), Esc takes a drag back. The arrows move the picked one. The wheel scrolls, with Ctrl it
 * zooms, and the middle button drags the view, as on the strip. A right-click opens the strip editor's menu
 * (StripEdit::CanvasMenu) with what is done to a panel.
 *
 * A page that is drawn is shown as its picture, in its place and as tall as it is, a little paler; its frames, if it has any, stand over it
 * and are fixed.
 *
 * Cut into pages, it shows where each ends, how tall it is and which canvas profile that is. A cut is dragged within its
 * gap, sticking where one of the two pages it parts is as tall as a profile there is.
 */
class StoryboardStrip : public QAbstractScrollArea
{
    Q_OBJECT
public:
    explicit StoryboardStrip(QWidget* parent = nullptr);

    //! The panels' scenes are @p scenes', which outlives this.
    void setScenes(SceneStore* scenes);
    //! Shows @p script, the strip as wide as @p drawing at 100 %.
    void setScript(const Script::Document& script, const Storyboard::Drawing& drawing);
    //! Whose pictures stand where the script's pages are drawn (Script::Page::drawn): the strip's pages, @p inputs, and what their margins come off by.
    void setPictures(const std::vector<Platemaker::Models::InputFile>& inputs, const std::vector<Platemaker::Models::CanvasProfile>& canvasProfiles,
                     const std::vector<std::string>& canvasProfileIds);
    //! The buttons of a panel's menu lie over @p area, which holds this and outlives it: they need more room than a strip has.
    void setMenuArea(QWidget* area) { m_menuArea = area; }
    //! It stands beside a scene being edited: with less room round it.
    void setAside(bool aside);
    //! A page taller than @p height is shown as past what the drawing program takes.
    void setTallest(int height);
    [[nodiscard]] const QList<Storyboard::Placed>& panels() const { return m_panels; }

    [[nodiscard]] int picked() const { return m_picked; }
    //! Picks panel @p panel (-1: none), and with @p reveal scrolls to it.
    void pick(int panel, bool reveal);
    //! Lights up the frames of @p panels, as Flash::overWidget() does, the first of them scrolled to; what is picked stays.
    void flash(const QList<int>& panels, const QColor& colour, int frameMs);
    void revealPage(int page);   //!< Scrolls to where page @p page (of Storyboard::pagesOf()) begins.

    [[nodiscard]] double zoom() const { return m_zoom; }
    void setZoom(double zoom);   //!< About the middle of what is seen; 1: a drawing pixel to a screen pixel.
    void fit();                  //!< The strip as wide as the view.
    void fitPanels();            //!< A few panels seen at once, the strip no wider than the view.

signals:
    void edited(const Script::Document& script, const QString& undoText);
    void pickedByHand(int panel);
    void describeRequested(int panel);   //!< Double-clicked: its description is to be typed.
    void zoomChanged();
    void addRequested();         //!< A panel after the picked one.
    void continueRequested();    //!< A panel after the last page, which is drawn.
    void editSceneRequested();   //!< The picked one's.
    void deleteRequested();      //!< The picked one.

protected:
    bool event(QEvent* event) override;   //!< Esc is a drag's before any shortcut's.
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void scrollContentsBy(int dx, int dy) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    //! What is under a point: a panel, and the edges near enough to pull (none: its inside); or the end of a page.
    struct Hit
    {
        int       panel = -1;
        Qt::Edges edges;
        int       cut = -1;   //!< The page-box that ends there.
    };
    //! A frame being moved or resized: the script as it was, so that every step starts from there.
    struct Drag
    {
        Hit              hit;
        QPointF          from;   //!< Where it was pressed, on the strip.
        Script::Document before;
        bool             moved = false;
    };

    [[nodiscard]] double  scale() const { return m_zoom * m_drawing.page.width; }   //!< Screen pixels to the strip's width.
    [[nodiscard]] QPointF origin() const;                                     //!< The strip's top left, in the viewport.
    [[nodiscard]] QRectF  shown(const QRectF& onStrip) const;
    [[nodiscard]] QPointF onStrip(QPointF shown) const { return (shown - origin()) / scale(); }
    [[nodiscard]] Hit     hitAt(QPointF at) const;
    void                  zoomAt(double zoom, QPointF at);
    [[nodiscard]] double  end() const;   //!< Where the strip ends: at its last page's cut, or with none a gap below its last panel.
    void                  reveal(int panel);   //!< Scrolls to it, unless all of it is seen.
    void                  fitBars();
    void                  placeMarks();        //!< Each over its panel's frame; and the button under the last page.
    void                  drag(QPointF at, bool alone);
    void                  endDrag(bool keep);
    void                  take(const Script::Document& script);
    void                  makeMenu();
    void                  openMenu(QPoint at, bool flicking);   //!< The picked panel's; @p flicking: the right button is held.
    void                  drawCut(QPainter& painter, int page) const;
    [[nodiscard]] int     pictureOf(const Storyboard::Page& page) const;   //!< In m_pictureLayout; -1: none.
    void                  drawPicture(QPainter& painter, const Storyboard::Page& page);
    [[nodiscard]] bool    isFixed(int panel) const { return panel >= 0 && panel < m_panels.size() && m_panels[panel].fixed; }
    //! How far a cut moved @p by goes to make one of its two pages as tall as a profile near it.
    [[nodiscard]] double  stickCut(const Script::Document& script, int box, double by) const;

    SceneStore*         m_scenes = nullptr;
    StripEdit::StripLayout           m_pictureLayout;     //!< The strip's pages, and
    StripEdit::PageSource*           m_pictures;          //!< their pictures, read as they come into view.
    QString                          m_picturesOf;        //!< The files they are of, as they were.
    Script::Document    m_script;
    QList<Storyboard::Placed> m_panels;
    QList<int>          m_stack;   //!< Storyboard::stackOf() them.
    QList<Storyboard::Page> m_pages;
    Storyboard::Drawing m_drawing;
    int                 m_tallest = 0;
    bool                m_aside = false;
    int                 m_room;              //!< Beside the strip and above it, in pixels.
    double              m_zoom = 1.0;
    int                 m_picked = -1;
    std::optional<Drag> m_drag;
    QList<std::pair<int, QWidget*>> m_marks;   //!< flash()'s: a panel, and what lies over its frame. The viewport's; kept till the next ones.
    QTimer              m_dragScroll;       //!< Scrolls while a frame is held near the view's edge.
    int                 m_dragStep = 0;
    std::optional<QPoint> m_panFrom;        //!< The middle button's last point.

    //! An entry that moves the picked panel in the stack, as Storyboard::restack() with these.
    struct Restack
    {
        QAction* action;
        bool     up, all;
    };
    QList<Restack>      m_restacks;
    QPushButton*        m_continue;   //!< Under the last page while that is drawn: nothing is planned yet.
    QAction *           m_add, *m_editScene, *m_border, *m_delete;
    QWidget*            m_menuArea = this;
    QPointer<StripEdit::CanvasMenu> m_menu;   //!< While it is open.
    bool                m_flickOpened = false;   //!< The press opened it: the click's own request is not another.
};
