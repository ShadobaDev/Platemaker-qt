/**
 * \file widgets/storyboard/scenestage.hpp
 * \brief A panel's scene, live: the author walks about in it and picks what it shows.
 */
#pragma once

#include "scenestore.hpp"
#include "sceneview.hpp"

#include <glbsketch/drawing.hpp>

#include <QElapsedTimer>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <optional>
#include <stop_token>

/**
 * \brief Shows one panel's scene as large as there is room, with what lies just outside its frame greyed, and lets the
 *        author move its camera as in a game: dragging looks round, W A S D walk, the wheel comes nearer.
 *
 * It holds the panel as it is being changed and says it with edited(), once a gesture: one step to undo. While something
 * moves it is drawn coarser, as much as keeps up; whole once it stands. All drawing is on a worker.
 */
class SceneStage : public QWidget
{
    Q_OBJECT
public:
    //! The scenes are @p scenes', which outlives this.
    explicit SceneStage(SceneStore* scenes, QWidget* parent = nullptr);
    ~SceneStage() override;   //!< Waits for the worker.

    //! Shows @p panel, the storyboard's panel number @p number (from 1). What was not said yet is dropped when it is another's.
    //! It is drawn in @p colours.
    void setPanel(const Script::Text& panel, int number, const Storyboard::Colours& colours);

    //! The scene and the shot as they are now; no scene while it is read, or when there is none.
    [[nodiscard]] const SceneStore::Model& model() const { return m_model; }
    [[nodiscard]] const glbsketch::Shot&   shot() const { return m_shot; }
    [[nodiscard]] const QStringList&       characters() const { return m_characters; }   //!< Storyboard::marked() in it,
    [[nodiscard]] const QStringList&       lights() const { return m_lights; }           //!< and those that shine.
    [[nodiscard]] bool                     lit() const { return m_lit; }                 //!< Whether any light reaches what is seen, as far as it is drawn yet.

    //! Changes the shot, one step named @p did; @p more: the same change goes on (a value dragged), so the step waits for its end.
    void change(const std::function<void(glbsketch::Shot& shot)>& change, const QString& did, bool more = false);
    void commit();   //!< Says what has changed, now.

    [[nodiscard]] double grid() const { return m_grid; }   //!< The perspective grid drawn on it, metres to a square; 0: none.
    void setGrid(double metres, bool more = false);        //!< A step as change() makes one.
    [[nodiscard]] double occlusion() const { return m_occlusion; }   //!< Storyboard::occlusionOf() it.
    void setOcclusion(double strength, bool more = false);           //!< A step as change() makes one.
    void setFieldOfView(float width, bool keepSize);   //!< @p keepSize: of the subject, Storyboard::widenedAbout(). A step that goes on, as change()'s.
    [[nodiscard]] static bool isWalkingKey(int key);

signals:
    void edited(const Script::Text& panel, const QString& did);
    void shotChanged();   //!< shot() or model() is another.
    void litChanged();    //!< lit() is.
    void left();          //!< Esc: the author is done.
    //! The author says that the scene's thing @p thing is a @p mark, or none any more: its file is to say so.
    void markRequested(const QString& thing, Storyboard::Mark mark, bool is);

protected:
    bool event(QEvent* event) override;   //!< The keys it walks by are its own before any shortcut's.
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    enum class Mode { None, Look, Orbit, Slide, Lay };   //!< Lay: the scene is moved behind the frame.
    //! Where things are on the widget.
    struct Sight
    {
        QRectF whole;          //!< The frame and what is round it,
        QRectF frame;          //!< the frame,
        double scale = 1.0;    //!< and pixels to the strip's width.
    };

    [[nodiscard]] double around() const;   //!< How much is shown round the frame, in the strip's widths.
    [[nodiscard]] Sight  sight() const;
    [[nodiscard]] std::optional<glbsketch::Seen> seenAt(QPointF at) const;
    [[nodiscard]] QString nameAt(QPointF at) const;
    void take();           //!< The panel's shot, once its scene is there.
    //! change(); @p moves: it is seen coarsely first. Else whole pictures follow, as they come.
    void step(const std::function<void(glbsketch::Shot& shot)>& change, const QString& did, bool more, bool moves);
    [[nodiscard]] glbsketch::Vec3 subject() const;   //!< Storyboard::subjectOf(), else what is in the frame's middle.
    void touch();          //!< Something moved: draw it, coarsely for now.
    void draw(bool patient = false);   //!< @p patient: a whole picture being drawn is let through first.
    void walk();
    void stand();
    void drag(QPointF at);
    void leaveOut(QString thing);   //!< Of its own: what is picked is forgotten by it.
    void menuAt(const QString& thing, QPoint global);

    SceneStore*       m_scenes;
    Script::Text      m_panel;       //!< As it was last said or given.
    int               m_number = 0;
    SceneStore::Model m_model;
    QStringList       m_characters, m_lights;
    Storyboard::Colours m_colours;
    QString           m_problem;     //!< Why there is no scene to see.
    glbsketch::Shot   m_shot;
    QRectF            m_area;
    QSizeF            m_frame;
    double            m_grid = 0.0, m_occlusion = 0.0;
    bool              m_lit  = true;
    std::optional<glbsketch::Vec3> m_subject;   //!< subject(), until something else than the field of view changes: seen otherwise, the middle may be another thing's.

    QString           m_did;         //!< The step edited() is still to say; empty: nothing changed.
    QTimer            m_pause;       //!< Says it once a change has stopped going on.

    QImage            m_image;
    bool              m_live = false, m_busy = false, m_busyLive = false, m_again = false;
    double            m_cost[2];     //!< Milliseconds a pixel took last while moving, without shade and with it.
    QTimer            m_settle;
    std::stop_source  m_stop;        //!< The whole picture's: it is given up when something moves.
    QThreadPool       m_pool;

    Mode              m_mode  = Mode::None;
    bool              m_moved = false;
    QPointF           m_from, m_last;
    glbsketch::Vec3   m_pivot;
    double            m_distance = 0.0;   //!< To what was under the pointer when it was pressed.
    int               m_warp     = 0;     //!< So many moves the pointer, put back, may take to arrive.
    bool              m_warps    = true;  //!< It arrived when put back in this drag; Wayland may not let it be moved.
    QSet<int>         m_keys;
    QTimer            m_walk;
    QElapsedTimer     m_clock;
    double            m_walked = 0.0;     //!< For how long, in seconds.
    QString           m_picked, m_hovered;
};
