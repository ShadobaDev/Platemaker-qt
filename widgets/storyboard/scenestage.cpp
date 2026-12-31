#include "scenestage.hpp"

#include <glbsketch/camera.hpp>

#include <QApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr double k_around = 0.12;   //!< Round the frame so much of its longer side is shown.
constexpr int    k_edge   = 12, k_lines = 3;   //!< In pixels; lines of text under the scene.

// Moving. A drag turns the head, as in a game; walking starts softly, and faster after a while.
constexpr double k_turn       = 2.0;    //!< A drag across the frame turns by so many times what the camera takes in,
constexpr double k_widestTurn = 90.0;   //!< but for a lens wider than this, in degrees.
constexpr float  k_orbit      = 0.3f;   //!< Degrees a pixel, going round a thing.
constexpr double k_pace       = 1.5;    //!< Metres a second,
constexpr double k_fastest    = 3.0;    //!< at most so many times faster,
constexpr double k_softly = 0.25, k_untilFaster = 1.5;   //!< after so many seconds.
constexpr double k_longestStep = 0.1;   //!< Seconds one step stands for at most, however long a picture took.
constexpr int    k_stepMs      = 16;
constexpr float  k_nearer = 0.14f, k_farther = 0.16f;    //!< A share of the way to what is under the pointer, a notch.
constexpr double k_nothingThere = 3.0;  //!< Metres to what a gesture is about where nothing is.
constexpr double k_degree       = 3.14159265358979 / 180.0;

// Keeping up.
constexpr double k_frameMs    = 28.0;   //!< A picture may take this long while something moves: 30 a second, with the rest of the work.
constexpr double k_leastPixels = 480.0 * 300.0;   //!< Coarser than this the shade is left out first, and then no further.
constexpr double k_firstGuess  = 28.0 / (960.0 * 540.0);
constexpr double k_shadeCosts  = 2.0;   //!< A picture with shade takes about so many times one without.
constexpr int    k_settleMs    = 140, k_pauseMs = 300;

constexpr int k_far = 200, k_near = 40, k_arrives = 8;   //!< The pointer goes so far and is put back; that near, or in so many moves, it has arrived.

const QColor k_grey(0x2b, 0x2b, 0x2b, 0x9e), k_name(0x1f, 0x6f, 0xc4), k_hover(0x28, 0x28, 0x32, 0xd2), k_line(0x20, 0x20, 0x20);

//! Ahead, back, left, right, up, down: 0 to 5; -1 for another key.
int wayOf(int key)
{
    switch (key) {
    case Qt::Key_W: case Qt::Key_Up: return 0;
    case Qt::Key_S: case Qt::Key_Down: return 1;
    case Qt::Key_A: case Qt::Key_Left: return 2;
    case Qt::Key_D: case Qt::Key_Right: return 3;
    case Qt::Key_E: case Qt::Key_PageUp: return 4;
    case Qt::Key_Q: case Qt::Key_PageDown: return 5;
    default: return -1;
    }
}

glbsketch::Vec3 aheadOf(const glbsketch::Camera& camera, double metres)
{
    const double yaw = camera.yaw * k_degree, pitch = camera.pitch * k_degree;
    return {float(camera.at.x + std::sin(yaw) * std::cos(pitch) * metres), float(camera.at.y + std::cos(yaw) * std::cos(pitch) * metres),
            float(camera.at.z + std::sin(pitch) * metres)};
}

}  // namespace

bool SceneStage::isWalkingKey(int key) { return wayOf(key) >= 0; }

SceneStage::SceneStage(SceneStore* scenes, QWidget* parent) : QWidget(parent), m_scenes(scenes), m_cost{k_firstGuess, k_firstGuess}
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(320, 240);
    m_pool.setMaxThreadCount(1);
    m_settle.setSingleShot(true);
    m_settle.setInterval(k_settleMs);
    connect(&m_settle, &QTimer::timeout, this, [this] {
        m_live = false;
        draw();
    });
    m_pause.setSingleShot(true);
    m_pause.setInterval(k_pauseMs);
    connect(&m_pause, &QTimer::timeout, this, &SceneStage::commit);
    m_walk.setInterval(k_stepMs);
    connect(&m_walk, &QTimer::timeout, this, &SceneStage::walk);
    connect(scenes, &SceneStore::changed, this, [this] {
        if (isVisible())
            take();
    });
}

SceneStage::~SceneStage()
{
    m_stop.request_stop();
    m_pool.waitForDone();
}

void SceneStage::setPanel(const Script::Text& panel, int number, const Storyboard::Colours& colours)
{
    const bool recoloured = std::exchange(m_colours, colours) != colours;
    if (number == m_number && panel == m_panel) {   // what this said itself, come back
        if (recoloured)
            draw();
        return;
    }
    const bool other = number != m_number || panel.scene.file() != m_panel.scene.file();
    m_panel  = panel;
    m_number = number;
    m_did.clear();
    m_pause.stop();
    m_mode = Mode::None;
    if (other) {
        m_keys.clear();
        m_walk.stop();
        m_model.reset();
        m_image = {};
        m_picked.clear();
        m_lit = true;
    } else {
        m_model.reset();   // the same scene, and a shot this did not say: taken again
    }
    m_hovered.clear();
    take();
}

void SceneStage::take()
{
    const QString file = m_panel.scene.file();
    const auto    read = file.isEmpty() ? SceneStore::Read{} : m_scenes->model(file);
    m_problem          = file.isEmpty() ? tr("This panel has no scene yet. Choose one on the right.") : read.problem;
    if (!read.model || read.model == m_model) {
        if (!read.model && !m_problem.isEmpty())
            m_model.reset();
        update();
        emit shotChanged();
        return;
    }
    const bool kept = m_model && !m_did.isEmpty();   // the file was written over in the middle of a gesture: the camera is where it is
    m_model         = read.model;
    m_characters    = Storyboard::marked(*m_model, Storyboard::Mark::Character);
    const QStringList shone = std::exchange(m_lights, Storyboard::marked(*m_model, Storyboard::Mark::Light));
    const auto frame = Storyboard::frameOf(m_panel);
    m_frame          = {frame.width, frame.height};
    if (kept) {
        for (const QString& thing : std::as_const(m_lights))   // made one just now: not to be taken for one put out here
            if (!shone.contains(thing))
                m_shot.light.sources.push_back(thing.toStdString());
    } else {
        m_subject.reset();
        m_area = Storyboard::areaOf(m_panel);
        m_grid = Storyboard::gridOf(m_panel.scene);
        m_occlusion = Storyboard::occlusionOf(m_panel.scene);
        m_shot = Storyboard::shotOf(m_panel.scene, *m_model, m_area.width() / m_area.height());
    }
    emit shotChanged();
    m_live = false;
    draw();
}

void SceneStage::change(const std::function<void(glbsketch::Shot& shot)>& change, const QString& did, bool more)
{
    step(change, did, more, true);
}

void SceneStage::step(const std::function<void(glbsketch::Shot& shot)>& change, const QString& did, bool more, bool moves)
{
    if (!m_model)
        return;
    if (m_did != did)
        commit();   // another change's step first
    m_subject.reset();
    change(m_shot);
    m_did = did;
    emit shotChanged();
    if (moves)
        touch();
    else if (!m_live)   // else it is drawn whole once that stands
        draw(true);
    if (more)
        m_pause.start();
    else
        commit();
}

void SceneStage::commit()
{
    m_pause.stop();
    const QString did = std::exchange(m_did, {});
    if (did.isEmpty() || !m_model)
        return;
    Script::Text panel = m_panel;
    Storyboard::setShot(panel.scene, m_shot, *m_model);
    Storyboard::setArea(panel, m_area);
    Storyboard::setGrid(panel.scene, m_grid);
    Storyboard::setOcclusion(panel.scene, m_occlusion);
    if (panel == m_panel)
        return;
    m_panel = panel;
    emit edited(panel, did);
}

void SceneStage::setGrid(double metres, bool more)
{
    change([&](glbsketch::Shot&) { m_grid = metres; }, tr("Change the perspective grid"), more);
}

void SceneStage::setOcclusion(double strength, bool more)
{
    // A coarse picture would be one without it.
    step([&](glbsketch::Shot&) { m_occlusion = strength; }, tr("Change the ambient occlusion"), more, false);
}

void SceneStage::setFieldOfView(float width, bool keepSize)
{
    if (!m_model)
        return;
    const auto about = keepSize ? std::optional(m_subject ? *m_subject : subject()) : std::nullopt;
    change([&](glbsketch::Shot& shot) {
        if (about)
            shot.camera = Storyboard::widenedAbout(shot.camera, width, *about);
        shot.camera.width = width;
    }, tr("Change the field of view"), true);
    m_subject = about;
}

glbsketch::Vec3 SceneStage::subject() const
{
    if (const auto about = Storyboard::subjectOf(m_shot, *m_model, m_picked))
        return *about;
    const auto seen = seenAt(sight().frame.center());
    return seen ? seen->point : aheadOf(m_shot.camera, k_nothingThere);
}

double SceneStage::around() const
{
    return k_around * std::max(m_frame.width(), m_frame.height());
}

SceneStage::Sight SceneStage::sight() const
{
    const int    text = fontMetrics().height();
    const QRectF room = QRectF(rect()).adjusted(k_edge, 2 * k_edge + text, -k_edge, -2 * k_edge - k_lines * text);
    const QSizeF all(m_frame.width() + 2 * around(), m_frame.height() + 2 * around());
    Sight        out;
    if (room.isEmpty() || m_frame.isEmpty())
        return out;
    // On whole pixels of the screen, or the picture would be blurred by being fitted between them.
    const double fine = devicePixelRatioF();
    const auto   whole = [fine](double v) { return std::floor(v * fine) / fine; };
    out.scale = whole(all.width() * std::min(room.width() / all.width(), room.height() / all.height())) / all.width();
    out.whole = {QPointF(), all * out.scale};
    out.whole.moveCenter(room.center());
    out.whole.moveTopLeft({whole(out.whole.left()), whole(out.whole.top())});
    const double grey = around() * out.scale;
    out.frame         = out.whole.adjusted(grey, grey, -grey, -grey);
    return out;
}

void SceneStage::touch()
{
    m_live = true;
    m_settle.start();
    draw();
}

void SceneStage::draw(bool patient)
{
    if (!m_model || m_frame.isEmpty() || !isVisible())
        return;
    if (m_busy) {
        if (!m_busyLive && !patient)
            m_stop.request_stop();   // the whole picture is given up; one while moving is let through, or none would ever be seen
        m_again = true;
        return;
    }
    const QSizeF full   = sight().whole.size() * devicePixelRatioF();
    const double pixels = full.width() * full.height();
    if (pixels < 1.0)
        return;
    Storyboard::SceneLook look{.fineness = m_live ? 1 : 2, .shade = true, .grid = m_grid, .occlusion = m_live ? 0.0 : m_occlusion, .colours = m_colours};
    double                width = full.width();
    if (m_live) {
        double most = k_frameMs / m_cost[1];
        look.shade  = most >= std::min(pixels, k_leastPixels);
        if (!look.shade)
            most = std::max(k_frameMs / m_cost[0], k_leastPixels);
        width *= std::min(1.0, std::sqrt(most / pixels));
    }
    m_busy     = true;
    m_busyLive = m_live;
    m_again    = false;
    m_stop     = {};
    const double grey = around();
    m_pool.start([this, look, model = m_model, shot = m_shot, area = m_area.translated(grey, grey), number = m_number,
                  size = QSizeF(m_frame.width() + 2 * grey, m_frame.height() + 2 * grey), wide = std::max(1, int(std::lround(width))), stop = m_stop.get_token()] {
        QElapsedTimer clock;
        clock.start();
        bool         lit   = true;
        const QImage image = Storyboard::pictureOf(shot, *model, area, size, wide, look, stop, &lit);
        const double took  = double(clock.nsecsElapsed()) / 1e6;
        QMetaObject::invokeMethod(this, [this, image, took, look, number, lit] {
            m_busy = false;
            if (!image.isNull() && number == m_number) {
                m_image = image;
                if (m_busyLive) {
                    const double cost          = took / (double(image.width()) * image.height());
                    m_cost[look.shade ? 1 : 0] = cost;
                    if (!look.shade)   // left out, it is not measured: guessed, or it would never come back
                        m_cost[1] = std::min(m_cost[1], cost * k_shadeCosts);
                }
                update();
                if (!m_busyLive && std::exchange(m_lit, lit) != lit)   // a coarse one may miss a speck of light
                    emit litChanged();
            }
            if (m_again)
                draw();
        }, Qt::QueuedConnection);
    });
}

void SceneStage::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), palette().color(QPalette::Mid));
    const QColor text  = palette().color(QPalette::WindowText);
    const QRect  above = rect().adjusted(k_edge, k_edge, -k_edge, 0);
    QFont        bold  = font();
    bold.setBold(true);
    const QString panel = tr("Panel %1").arg(m_number);
    painter.setPen(text);
    painter.setFont(bold);
    painter.drawText(above, Qt::AlignLeft | Qt::AlignTop, panel);
    const int past = painter.fontMetrics().horizontalAdvance(panel) + k_edge;
    painter.setFont(font());
    painter.drawText(above.adjusted(past, 0, 0, 0), Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine,
                     fontMetrics().elidedText(m_panel.text.simplified(), Qt::ElideRight, above.width() - past));

    const Sight  s     = sight();
    const QColor muted = palette().color(QPalette::PlaceholderText);
    if (!m_model || m_image.isNull()) {
        painter.setPen(muted);
        painter.drawText(rect().adjusted(k_edge, 0, -k_edge, 0), Qt::AlignCenter | Qt::TextWordWrap,
                         !m_problem.isEmpty() ? m_problem : tr("Drawing %1…").arg(m_panel.scene.file()));
        return;
    }
    if (m_image.width() == int(std::lround(s.whole.width() * devicePixelRatioF()))) {
        QImage image = m_image;
        image.setDevicePixelRatio(devicePixelRatioF());
        painter.drawImage(s.whole.topLeft(), image);
    } else {   // one drawn while something moves, or before the window was resized
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(s.whole, m_image);
    }
    QPainterPath outside;
    outside.addRect(s.whole);
    outside.addRect(s.frame);   // odd-even: the frame is left out
    painter.fillPath(outside, k_grey);
    painter.setPen(QPen(k_line, 2));
    painter.drawRect(s.frame);

    if (const QString& named = m_picked.isEmpty() ? m_hovered : m_picked; !named.isEmpty()) {
        const QString who  = m_characters.contains(named) ? tr("%1, character").arg(named) : named;
        const QString what = m_lights.contains(named) ? tr("%1, light source").arg(who) : who;
        const QString says = m_picked.isEmpty() ? what : tr("%1   Del hides it").arg(what);
        QRectF        tag  = fontMetrics().boundingRect(says).adjusted(-8, -4, 8, 4);
        tag.moveTopLeft(s.frame.topLeft() + QPointF(k_edge, k_edge));
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_picked.isEmpty() ? k_hover : k_name);
        painter.drawRoundedRect(tag, 4, 4);
        painter.setPen(Qt::white);
        painter.drawText(tag, Qt::AlignCenter, says);
    }
    painter.setPen(muted);
    painter.drawText(rect().adjusted(k_edge, 0, -k_edge, -k_edge), Qt::AlignHCenter | Qt::AlignBottom | Qt::TextWordWrap,
                     tr("Drag: look round  ·  W A S D: walk  ·  Shift + W / S: up, down  ·  Wheel: nearer, farther  ·  "
                        "Middle drag: round what is under the pointer  ·  Click: pick  ·  Right click: hide, versions, character, light source  ·  Ctrl + drag: move the scene behind the frame"));
}

void SceneStage::resizeEvent(QResizeEvent*)
{
    draw();
}

std::optional<glbsketch::Seen> SceneStage::seenAt(QPointF at) const
{
    const Sight s = sight();
    if (!m_model || !s.whole.contains(at))
        return std::nullopt;
    const double            grey  = around();
    const Storyboard::Behind all  = Storyboard::behind(m_shot, m_area.translated(grey, grey), {m_frame.width() + 2 * grey, m_frame.height() + 2 * grey});
    const QPointF           place = all.frame + (at - s.whole.topLeft()) / s.scale;
    return glbsketch::seenAt(*m_model, all.shot, float(all.size.width() / all.size.height()), float(place.x() / all.size.width()),
                             float(place.y() / all.size.height()));
}

QString SceneStage::nameAt(QPointF at) const
{
    const auto seen = seenAt(at);
    return seen ? QString::fromStdString(m_model->objects()[seen->object].name) : QString();
}

void SceneStage::mousePressEvent(QMouseEvent* event)
{
    setFocus();
    if (!m_model || m_mode != Mode::None || (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton && event->button() != Qt::RightButton))
        return;
    if (m_keys.isEmpty())
        commit();
    m_from = m_last = event->position();
    m_moved         = false;
    m_warp          = 0;
    m_warps         = true;
    const auto seen = seenAt(m_from);
    m_distance      = seen ? seen->distance : k_nothingThere;
    m_pivot         = seen ? seen->point : aheadOf(m_shot.camera, k_nothingThere);
    m_mode          = event->button() == Qt::MiddleButton ? (event->modifiers() & Qt::ShiftModifier ? Mode::Slide : Mode::Orbit)
                      : event->modifiers() & Qt::ControlModifier ? Mode::Lay
                                                                 : Mode::Look;
}

void SceneStage::mouseMoveEvent(QMouseEvent* event)
{
    const QPointF at = event->position();
    if (m_mode == Mode::None) {
        if (const QString name = nameAt(at); name != m_hovered) {
            m_hovered = name;
            update();
        }
        return;
    }
    if (m_warp > 0) {   // the pointer was put back: what is on its way still is of the place it left
        const bool arrived = (at - m_from).manhattanLength() <= k_near;
        if (!arrived && --m_warp > 0)
            return;
        m_warps = arrived;
        m_warp  = 0;
        m_last = at;
        return;
    }
    if (!m_moved && (at - m_from).manhattanLength() < QApplication::startDragDistance())
        return;
    m_moved = true;
    drag(at);
    if (m_mode != Mode::Look)
        return;
    // While the head turns the pointer is out of sight, and is put back before it reaches the screen's edge. A system that does
    // not let it be moved is asked once a drag.
    setCursor(Qt::BlankCursor);
    if (m_warps && (at - m_from).manhattanLength() > k_far) {
        m_warp = k_arrives;
        QCursor::setPos(mapToGlobal(m_from.toPoint()));
    }
}

void SceneStage::drag(QPointF at)
{
    const QPointF by   = at - m_last;
    const Sight   s    = sight();
    const double  wide = std::max(s.frame.width(), s.frame.height());
    m_last             = at;
    if (m_mode == Mode::Lay) {
        change([&](glbsketch::Shot&) { m_area.translate(by / s.scale); }, tr("Move the scene behind the frame"), true);
        return;
    }
    change([&](glbsketch::Shot& shot) {
        glbsketch::Camera& camera = shot.camera;
        if (m_mode == Mode::Look) {
            const double turn = std::min(double(camera.width), k_widestTurn) / wide * k_turn;
            camera            = glbsketch::turned(camera, float(by.x() * turn), float(-by.y() * turn));
        } else if (m_mode == Mode::Orbit) {
            camera = glbsketch::orbited(camera, m_pivot, float(by.x()) * k_orbit, float(-by.y()) * k_orbit);
        } else {
            const double metres = 2.0 * std::tan(std::min(double(camera.width), k_widestTurn) * k_degree / 2.0) * m_distance / wide;   // a pixel
            camera              = glbsketch::slid(camera, float(-by.x() * metres), float(by.y() * metres));
        }
    }, tr("Move the camera"), true);
    m_pause.stop();   // until the button is let go
}

void SceneStage::mouseReleaseEvent(QMouseEvent* event)
{
    unsetCursor();
    if (m_mode == Mode::None)
        return;
    m_mode = Mode::None;
    if (m_moved) {
        if (m_keys.isEmpty())
            commit();   // walking and looking round at once is one step
        return;
    }
    const QString thing = nameAt(event->position());
    if (event->button() == Qt::RightButton && !thing.isEmpty()) {
        menuAt(thing, event->globalPosition().toPoint());
        return;
    }
    if (event->button() == Qt::LeftButton) {
        m_picked = thing == m_picked ? QString() : thing;
        m_subject.reset();
        update();
    }
}

void SceneStage::menuAt(const QString& thing, QPoint global)
{
    QMenu menu;
    menu.addAction(tr("Hide %1 in this panel").arg(thing), this, [this, thing] { leaveOut(thing); });
    const auto mark = [&](const QString& what, Storyboard::Mark is, const QStringList& those, const QString& tip) {
        QAction* a = menu.addAction(what, this, [this, thing, is](bool on) { emit markRequested(thing, is, on); });
        a->setCheckable(true);
        a->setChecked(those.contains(thing));
        a->setToolTip(tip);
    };
    mark(tr("Character"), Storyboard::Mark::Character, m_characters, tr("%1 is a person or another figure: drawn in colours of its own. Kept in the scene's file.").arg(thing));
    mark(tr("Light source"), Storyboard::Mark::Light, m_lights, tr("%1 shines, from its middle: a lamp, a fire, a window. Kept in the scene's file.").arg(thing));
    menu.setToolTipsVisible(true);
    const auto        drawn = glbsketch::drawnObjects(*m_model, m_shot);
    const std::string name  = thing.toStdString();
    const auto&       all   = m_model->objects();
    if (std::ranges::count_if(all, [&](const glbsketch::Object& o) { return o.name == name; }) > 1)
        menu.addSeparator();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i].name != name || all[i].version.empty())
            continue;
        QAction* a = menu.addAction(QString::fromStdString(all[i].version), this, [this, thing, version = all[i].version] {
            change([&](glbsketch::Shot& shot) {
                std::erase_if(shot.versions, [&](const auto& v) { return v.name == thing.toStdString(); });
                shot.versions.push_back({thing.toStdString(), version});
            }, tr("Change the version of %1").arg(thing));
        });
        a->setCheckable(true);
        a->setChecked(std::ranges::find(drawn, i) != drawn.end());
    }
    menu.exec(global);
}

void SceneStage::leaveOut(QString thing)
{
    m_picked.clear();
    m_hovered.clear();
    change([&](glbsketch::Shot& shot) {
        if (std::ranges::find(shot.hidden, thing.toStdString()) == shot.hidden.end())
            shot.hidden.push_back(thing.toStdString());
    }, tr("Hide %1").arg(thing));
}

void SceneStage::wheelEvent(QWheelEvent* event)
{
    event->accept();
    if (!m_model || event->angleDelta().y() == 0)
        return;
    constexpr double k_notch = 120.0;
    const double     notches = event->angleDelta().y() / k_notch;
    const auto       seen    = seenAt(event->position());
    const auto       point   = seen ? seen->point : aheadOf(m_shot.camera, k_nothingThere);
    const double     share   = notches > 0 ? 1.0 - std::pow(1.0 - k_nearer, notches) : k_farther * notches;
    change([&](glbsketch::Shot& shot) { shot.camera = glbsketch::neared(shot.camera, point, float(share)); }, tr("Move the camera"), true);
}

bool SceneStage::event(QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (!(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
            && (isWalkingKey(key->key()) || key->key() == Qt::Key_Escape || (key->key() == Qt::Key_Delete && !m_picked.isEmpty()))) {
            event->accept();
            return true;
        }
    }
    return QWidget::event(event);
}

void SceneStage::keyPressEvent(QKeyEvent* event)
{
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (isWalkingKey(event->key())) {
        if (event->isAutoRepeat() || !m_model)
            return;
        if (m_keys.isEmpty()) {
            m_walked = 0.0;
            m_clock.start();
            m_walk.start();
        }
        m_keys.insert(event->key());
    } else if (event->key() == Qt::Key_Delete && !m_picked.isEmpty()) {
        leaveOut(m_picked);
    } else if (event->key() == Qt::Key_Escape) {
        if (m_picked.isEmpty()) {
            commit();
            emit left();
        } else {
            m_picked.clear();
            update();
        }
    } else {
        QWidget::keyPressEvent(event);
    }
}

void SceneStage::keyReleaseEvent(QKeyEvent* event)
{
    if (event->isAutoRepeat() || !m_keys.remove(event->key())) {
        QWidget::keyReleaseEvent(event);
        return;
    }
    if (m_keys.isEmpty())
        stand();
}

void SceneStage::walk()
{
    const double seconds = std::min(double(m_clock.restart()) / 1000.0, k_longestStep);
    m_walked += seconds;
    const double fast  = std::min(1.0, m_walked / k_softly) * std::clamp(1.0 + m_walked - k_untilFaster, 1.0, k_fastest);
    bool         on[6] = {};
    for (const int key : std::as_const(m_keys))
        on[wayOf(key)] = true;
    if (QApplication::keyboardModifiers() & Qt::ShiftModifier) {   // forward and back are up and down then
        on[4] = on[4] || std::exchange(on[0], false);
        on[5] = on[5] || std::exchange(on[1], false);
    }
    const double ahead = on[0] - on[1], right = on[3] - on[2], up = on[4] - on[5], all = std::sqrt(ahead * ahead + right * right + up * up);
    if (all < 1.0)
        return;
    const double metres = k_pace * fast * seconds / all;
    change([&](glbsketch::Shot& shot) { shot.camera = glbsketch::walked(shot.camera, float(ahead * metres), float(right * metres), float(up * metres)); },
           tr("Move the camera"), true);
    m_pause.stop();   // until the keys are let go
}

void SceneStage::stand()
{
    m_keys.clear();
    m_walk.stop();
    if (m_mode == Mode::None)
        commit();
}

void SceneStage::focusOutEvent(QFocusEvent* event)
{
    if (!m_keys.isEmpty())
        stand();   // the keys' ends go to another widget
    QWidget::focusOutEvent(event);
}

void SceneStage::leaveEvent(QEvent*)
{
    m_hovered.clear();
    update();
}
