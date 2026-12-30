#include "mcpcontrol.hpp"
#include "history.hpp"
#include "mcpplaces.hpp"
#include "mcpserver.hpp"

#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSpinBox>
#include <QTextEdit>
#include <QToolButton>
#include <QTimer>
#include <QUndoStack>

#include <algorithm>
#include <array>

namespace {

//! How often the main window's bar's "… s ago" moves on.
constexpr int k_tickMs = 1000;
//! A colour lighter than this takes black text; darker, white.
constexpr double k_lightText = 0.6;

//! An assistant the window knows by name: any of its words found in what it calls itself picks it.
struct KnownAgent
{
    const char*                 name;
    QRgb                        colour;
    std::array<const char*, 4>  words;
};

const std::array<KnownAgent, 8> k_agents{{
    {"Claude", 0xD97757, {"claude", "anthropic"}},          // orange
    {"Gemini", 0x4796E3, {"gemini"}},                       // light blue
    {"ChatGPT", 0x10A37F, {"chatgpt", "openai", "codex", "gpt"}},   // green
    {"DeepSeek", 0x2B4BB8, {"deepseek"}},                   // dark blue
    {"Copilot", 0x00B7C3, {"copilot"}},                     // cyan
    {"Perplexity", 0x20808D, {"perplexity"}},               // sea green
    {"Grok", 0x4B4F54, {"grok"}},                           // graphite
    {"Hermes", 0x4A84FE, {"hermes"}},                       // blue
}};

//! An assistant the window does not know: violet, a colour none of the known ones uses.
constexpr QRgb k_unknownColour = 0x8B5CF6;

const KnownAgent* known(const QString& said)
{
    const QString s = said.toLower();
    for (const KnownAgent& a : k_agents)
        for (const char* w : a.words)
            if (w && s.contains(QLatin1String(w)))
                return &a;
    return nullptr;
}

//! A stage's pictures are drawn this much larger, whatever the screen: sharp, and the same at every run.
constexpr qreal k_stageScale = 2.0;

//! @p w as it draws itself, at @p scale pixels per logical one.
QPixmap drawn(QWidget& w, qreal scale)
{
    QPixmap picture(w.size() * scale);
    picture.setDevicePixelRatio(scale);
    picture.fill(w.palette().color(QPalette::Window));
    w.render(&picture);
    return picture;
}

//! What a tool answers when no window on screen is @p asked.
QString noWindow(const QString& asked)
{
    QStringList windows;
    for (const QWidget* w : McpPlaces::windowsOnScreen())
        windows << w->windowTitle();
    return QStringLiteral("No window \"%1\". The windows: %2.").arg(asked, windows.join(QStringLiteral(", ")));
}

//! The frame drawn around a window while an assistant is in control; clicks go through it to nothing (the lock).
class Frame : public QWidget
{
public:
    Frame(QWidget* window, const QColor& colour)
        : QWidget(window), m_colour(colour)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(window->rect());
        raise();
        show();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        // Both sides and the bottom: the top is the bar's, over the title bar, which the sides run up to square.
        QPainter     p(this);
        const double h = McpControl::k_frame / 2.0;
        const QRectF r = QRectF(rect()).adjusted(h, 0, -h, -h);
        p.setPen(QPen(m_colour, McpControl::k_frame, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF{r.topLeft(), r.bottomLeft(), r.bottomRight(), r.topRight()});
    }

private:
    QColor m_colour;
};

} // namespace

McpControl::Agent McpControl::agentFor(const McpTools::Peer& peer, const QString& application, const QString& model)
{
    Agent a;
    a.model   = model.trimmed();
    a.process = peer.process;

    // What the client says it is, then what the assistant said, if it was so kind: its application, its model.
    const QString     said = application.trimmed();
    const KnownAgent* k    = known(peer.client);
    if (k)
        a.version = peer.version;
    if (!k)
        k = known(said);
    if (!k)
        k = known(a.model);

    if (k) {
        a.name = QLatin1String(k->name);
    } else if (!peer.client.isEmpty()) {
        a.name    = peer.client;
        a.version = peer.version;
    } else {
        a.name = !said.isEmpty() ? said : !a.model.isEmpty() ? a.model : tr("An AI assistant");
    }
    a.colour = QColor(k ? k->colour : k_unknownColour);
    return a;
}

QString McpControl::Agent::describe() const
{
    QString who = version.isEmpty() ? name : name + QLatin1Char(' ') + version;
    QStringList more;
    if (!model.isEmpty() && model != name)
        more << model;
    if (process)
        more << QStringLiteral("PID %1").arg(process);
    return more.isEmpty() ? who : who + QStringLiteral(" \u2014 ") + more.join(QStringLiteral(", "));
}

McpControl::McpControl(McpServer& server, QWidget& window, std::function<QList<History*>()> timelines,
                       QObject* parent)
    : QObject(parent), m_window(window), m_timelines(std::move(timelines)), m_tick(new QTimer(this))
{
    McpTools& tools = server.tools();
    tools.bind(QStringLiteral("take_control"), [this](const QJsonObject& a, const McpTools::Peer& p) { return take(a, p); });
    tools.bind(QStringLiteral("release_control"), [this](const QJsonObject&, const McpTools::Peer& p) { return release(p); });
    tools.bind(QStringLiteral("screenshot"), [this](const QJsonObject& a, const McpTools::Peer&) { return screenshot(a); });
    // The map: the windows, or one window's places.
    tools.bind(QStringLiteral("places"), [](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("window").toString();
        if (asked.isEmpty()) {
            QJsonArray windows;
            for (const QWidget* w : McpPlaces::windowsOnScreen())
                windows.append(McpPlaces::windowLine(*w));
            for (const QWidget* menu : McpPlaces::menusOpen())
                windows.append(McpPlaces::windowLine(*menu));
            return McpTools::text(QString::fromUtf8(QJsonDocument(windows).toJson(QJsonDocument::Compact)));
        }
        const QWidget* window = McpPlaces::windowNamed(asked);
        if (!window)
            return McpTools::text(noWindow(asked), true);
        return McpTools::text(QString::fromUtf8(
            QJsonDocument(McpPlaces::map(*window, a.value("hidden").toBool(false))).toJson(QJsonDocument::Compact)));
    });
    tools.bind(QStringLiteral("go_to"), [this](const QJsonObject& a, const McpTools::Peer& p) { return use(a, p, false); });
    tools.bind(QStringLiteral("press"), [this](const QJsonObject& a, const McpTools::Peer& p) { return use(a, p, true); });
    tools.bind(QStringLiteral("window"), [this](const QJsonObject& a, const McpTools::Peer& p) { return shapeWindow(a, p); });
    tools.setWriteGate([this](const McpTools::Peer& p) { return refusal(p); });
    tools.setObserver([this](const McpTools::Peer& p, const McpTools::Tool& tool) {
        if (m_session && m_session->peer == p.id) {
            m_session->lastTitle = tool.title;
            m_session->sinceLast.restart();
            updateBanner();
        }
    });
    // The assistant's connection gone mid-session: stopped as by HALT.
    connect(&server, &McpServer::peerGone, this, [this](int peer) {
        if (m_session && m_session->peer == peer)
            QTimer::singleShot(0, this, &McpControl::halt);
    });
    m_tick->setInterval(k_tickMs);
    connect(m_tick, &QTimer::timeout, this, &McpControl::updateBanner);
}

McpControl::~McpControl()
{
    if (m_session)
        end();
}

QString McpControl::notInControl(const McpTools::Peer& peer) const
{
    if (!m_session)
        return QStringLiteral("Call take_control first: the author must see that you are in control.");
    if (m_session->peer != peer.id)
        return QStringLiteral("Another assistant (%1) is in control of Platemaker.").arg(m_session->agent.describe());
    return {};
}

QString McpControl::refusal(const McpTools::Peer& peer) const
{
    if (const QString why = notInControl(peer); !why.isEmpty())
        return why;
    if (QApplication::activeModalWidget())
        return QStringLiteral("Platemaker is busy: a dialog is open.");
    return {};
}

QJsonObject McpControl::take(const QJsonObject& arguments, const McpTools::Peer& peer)
{
    if (m_session)
        return McpTools::text(m_session->peer == peer.id ? QStringLiteral("You are already in control.")
                                                         : QStringLiteral("Another assistant (%1) is in control of Platemaker.")
                                                               .arg(m_session->agent.describe()),
                              m_session->peer != peer.id);
    // On a stage no author is there to answer it: the assistant closes it, once in control.
    if (QApplication::activeModalWidget() && !McpSettings::stage())
        return McpTools::text(QStringLiteral("Platemaker is busy: a dialog is open. Try again once the author has "
                                             "closed it."), true);

    Session s;
    s.peer      = peer.id;
    s.agent     = agentFor(peer, arguments.value("application").toString(), arguments.value("model").toString());
    s.lastTitle = tr("took control");
    s.sinceLast.start();
    for (History* h : m_timelines()) {
        h->beginGroup(tr("AI: %1").arg(s.agent.name));
        s.timelines << h;
    }
    m_session = std::move(s);
    qApp->installEventFilter(this);
    showHud();
    return McpTools::text(QStringLiteral("You are in control. Make your changes, then call release_control."));
}

QJsonObject McpControl::release(const McpTools::Peer& peer)
{
    if (!m_session || m_session->peer != peer.id)
        return McpTools::text(QStringLiteral("You are not in control."), true);
    const QString step = tr("AI: %1").arg(m_session->agent.name);
    return McpTools::text(end().isEmpty()
                              ? QStringLiteral("Released. Nothing was changed.")
                              : QStringLiteral("Released. The author can undo the whole job in one step, \"%1\".")
                                    .arg(step));
}

QList<History*> McpControl::end()
{
    const Session s = std::move(*m_session);
    m_session.reset();
    qApp->removeEventFilter(this);
    hideHud();
    QList<History*> changed;
    for (const QPointer<History>& h : s.timelines)
        if (h && h->endGroup())
            changed << h;
    return changed;
}

void McpControl::halt()
{
    if (!m_session)
        return;
    const QString         agent   = m_session->agent.name;
    const QList<History*> changed = end();   // stopped first: the question comes with the lock already lifted
    emit halted();
    if (changed.isEmpty())
        return;
    QMessageBox box(QMessageBox::Question, tr("Assistant stopped"),
                    tr("%1 was stopped. Keep what it changed, or undo it?").arg(agent), QMessageBox::NoButton,
                    &m_window);
    QPushButton* keep = box.addButton(tr("Keep the changes"), QMessageBox::AcceptRole);
    QPushButton* undo = box.addButton(tr("Undo them"), QMessageBox::DestructiveRole);
    box.setDefaultButton(keep);
    box.exec();
    if (box.clickedButton() == undo)
        for (History* h : changed)
            h->stack()->undo();
}

QJsonObject McpControl::screenshot(const QJsonObject& arguments)
{
    QWidget*      target = &m_window;
    const QString title  = arguments.value("window").toString();
    if (!title.isEmpty() && !(target = McpPlaces::windowNamed(title)))
        return McpTools::text(noWindow(title), true);

    const QString     asked = arguments.value("place").toString();
    QPointer<QWidget> part;   // one place of it: a panel, a group, a tile
    if (!asked.isEmpty()) {
        const QList<McpPlaces::Place> places = McpPlaces::find(*target, asked);
        part = places.size() == 1 ? qobject_cast<QWidget*>(places.first().object) : nullptr;
        if (!part || !places.first().shown)
            return McpTools::text(QStringLiteral("No one place \"%1\" is shown in %2; the places tool gives its map.")
                                      .arg(asked, target->windowTitle()), true);
    }

    // The frame and the bars are not part of the window: hidden for the grab, shown again before the screen
    // is painted, so the author sees at most a flicker.
    const auto hud = [this](bool visible) {
        for (const auto* list : {&m_frames, &m_bars})
            for (const QPointer<QWidget>& w : *list)
                if (w)
                    w->setVisible(visible);
    };
    hud(false);
    const qreal scale = McpSettings::stage() ? k_stageScale : target->devicePixelRatioF();
    QPixmap     grabbed = drawn(*target, scale);
    // An open menu is a window of its own: drawn over the one it hangs from, which grows where the menu reaches out.
    if (part) {
        const QRect at(part->mapTo(target, QPoint(0, 0)), part->size());
        const qreal k = grabbed.devicePixelRatio();
        grabbed       = grabbed.copy(QRectF(at.topLeft() * k, at.size() * k).toRect());
    } else if (target->windowType() != Qt::Popup)
        for (QWidget* menu : McpPlaces::menusOpen()) {
            const QRect at(target->mapFromGlobal(menu->mapToGlobal(QPoint(0, 0))), menu->size());
            const QRect all = target->rect().united(at);
            QPixmap     both(all.size() * grabbed.devicePixelRatio());
            both.setDevicePixelRatio(grabbed.devicePixelRatio());
            both.fill(target->palette().color(QPalette::Window));
            QPainter p(&both);
            p.drawPixmap(-all.topLeft(), grabbed);
            p.drawPixmap(at.topLeft() - all.topLeft(), drawn(*menu, scale));
            p.end();
            grabbed = both;
            if (all != target->rect())
                break;   // ponytail: a second menu past the window's edge is left out; keep the offset if one is needed
        }
    hud(true);

    // In logical pixels, the layout as Qt lays it out: a model scales a larger picture down anyway. On a stage as
    // drawn: the pictures are for a manual.
    QImage      picture = grabbed.toImage();
    const QSize logical = grabbed.deviceIndependentSize().toSize();
    if (!McpSettings::stage() && picture.size() != logical)
        picture = picture.scaled(logical, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    picture.setDevicePixelRatio(1.0);
    QByteArray png;
    QBuffer    buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    picture.save(&buffer, "PNG");
    if (McpSettings::stage()) {   // whole, on disk too: a client may shrink what it is sent
        const QDir folder(qEnvironmentVariable(McpSettings::k_stageVariable) + QStringLiteral("/pictures"));
        folder.mkpath(QStringLiteral("."));
        const auto count = folder.entryList({QStringLiteral("*.png")}, QDir::Files).size();
        if (QFile file(folder.filePath(QStringLiteral("%1.png").arg(count + 1, 3, 10, QLatin1Char('0')))); file.open(QIODevice::WriteOnly))
            file.write(png);
    }
    return McpTools::image(png);
}

namespace {

//! Whether a window can be put somewhere on the screen: not under Wayland, where the desktop alone places windows and
//! tells them nothing of where they are.
bool windowsCanBePlaced()
{
    return !QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
}

} // namespace

void McpControl::send(QWidget* to, QEvent& event)
{
    m_own = &event;   // this one only: the dialog it may open runs its own loop, in which the lock holds
    QApplication::sendEvent(to, &event);
    m_own = nullptr;
}

namespace {

//! Closes the menus open but those @p kept, if any, is or hangs from.
void closeMenus(const QWidget* kept = nullptr)
{
    const QList<QWidget*> menus = McpPlaces::menusOpen();
    if (!kept || !menus.contains(kept))
        for (QWidget* menu : menus)
            menu->close();
}

//! The number @p value says, its unit ("70 %") left aside; none when it says none.
std::optional<double> numberIn(const QString& value)
{
    static const QRegularExpression number(QStringLiteral("^\\s*(-?\\d+(?:[.,]\\d+)?)"));
    const QRegularExpressionMatch   m = number.match(value);
    return m.hasMatch() ? std::optional(m.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble()) : std::nullopt;
}

//! Sets what @p place holds to @p value, as the author's typing or picking would, told to whoever listens for that;
//! false when it holds nothing or not that.
bool setValue(QObject* place, const QString& value)
{
    if (auto* c = qobject_cast<QComboBox*>(place)) {
        int at = 0;
        while (at < c->count() && !McpPlaces::names(value, c->itemText(at)))
            ++at;
        if (at == c->count())
            at = -1;
        if (at < 0 && !c->isEditable())
            return false;
        at < 0 ? c->setEditText(value) : c->setCurrentIndex(at);
        if (at >= 0)
            emit c->activated(at);
        return true;
    }
    const std::optional<double> number = numberIn(value);
    if (auto* s = qobject_cast<QSpinBox*>(place); s && number) {
        s->setValue(qRound(*number));
        emit s->editingFinished();
        return true;
    }
    if (auto* s = qobject_cast<QDoubleSpinBox*>(place); s && number) {
        s->setValue(*number);
        emit s->editingFinished();
        return true;
    }
    if (auto* e = qobject_cast<QLineEdit*>(place)) {
        e->setText(value);
        emit e->textEdited(value);
        emit e->editingFinished();
        return true;
    }
    if (auto* e = qobject_cast<QPlainTextEdit*>(place)) {
        e->setPlainText(value);
        return true;
    }
    if (auto* e = qobject_cast<QTextEdit*>(place)) {
        e->setPlainText(value);
        return true;
    }
    if (auto* s = qobject_cast<QAbstractSlider*>(place); s && number) {
        s->setValue(qRound(*number));
        return true;
    }
    return false;
}

} // namespace

QJsonObject McpControl::use(const QJsonObject& arguments, const McpTools::Peer& peer, bool anything)
{
    if (const QString why = notInControl(peer); !why.isEmpty())
        return McpTools::text(why, true);
    const QString asked = arguments.value("window").toString();
    // The window in front when none is named: the open menu, else the dialog waiting, else the main window.
    QWidget* window = !asked.isEmpty()                          ? McpPlaces::windowNamed(asked)
                      : QApplication::activePopupWidget()       ? QApplication::activePopupWidget()
                      : QApplication::activeModalWidget()       ? QApplication::activeModalWidget()
                                                                : &m_window;
    if (!window)
        return McpTools::text(noWindow(asked), true);
    if (const QWidget* waits = QApplication::activeModalWidget();
        waits && window != waits && window->windowType() != Qt::Popup && !waits->isAncestorOf(window))
        return McpTools::text(QStringLiteral("\"%1\" waits for an answer first: press one of its buttons, or close it "
                                             "with the window tool.").arg(waits->windowTitle()), true);
    const QString name = arguments.value("place").toString();
    if (name.isEmpty()) {   // the window itself
        closeMenus(window);
        window->raise();
        window->activateWindow();
        return McpTools::text(QStringLiteral("In front: %1.").arg(window->windowTitle()));
    }
    const QList<McpPlaces::Place> places = McpPlaces::find(*window, name);
    if (places.isEmpty())
        return McpTools::text(QStringLiteral("No place \"%1\" in %2; the places tool gives its map.")
                                  .arg(name, window->windowTitle()), true);
    if (places.size() > 1) {
        QStringList several;
        for (const McpPlaces::Place& p : places)
            several << QStringLiteral("%1 (%2)").arg(p.told(), p.kind);
        return McpTools::text(QStringLiteral("\"%1\" may be any of these; name one by its path: %2.")
                                  .arg(name, several.join(QStringLiteral(", "))), true);
    }
    const McpPlaces::Place& place  = places.first();
    auto*                   action = qobject_cast<QAction*>(place.object);
    auto*                   widget = qobject_cast<QWidget*>(place.object);
    if ((action && !action->isEnabled()) || (widget && !widget->isEnabled()))
        return McpTools::text(QStringLiteral("%1 is greyed now.").arg(place.told()), true);

    // A menu's entry pressed in its open menu stays there; anything else closes what menu is open.
    const bool inMenu = window->windowType() == Qt::Popup;
    if (!inMenu)
        closeMenus();
    const bool opens = action && action->menu();
    if (!action || opens)
        McpPlaces::reveal(place);
    if (opens || place.tab >= 0)
        return McpTools::text(opens && !windowsCanBePlaced()
                                  ? QStringLiteral("Asked for: %1. This desktop (Wayland) may close a menu the author did "
                                                   "not open by a click: the places tool tells whether it is there.").arg(place.told())
                                  : QStringLiteral("Open: %1.").arg(place.told()));

    const QString row = arguments.value("row").toString();
    if (anything && arguments.contains("value")) {
        const QString value = arguments.value("value").isDouble() ? QString::number(arguments.value("value").toDouble())
                                                                  : arguments.value("value").toString();
        return setValue(place.object, value)
                   ? McpTools::text(QStringLiteral("Set %1.").arg(place.told()))
                   : McpTools::text(QStringLiteral("%1 cannot hold \"%2\".").arg(place.told(), value), true);
    }
    auto* view = qobject_cast<QAbstractItemView*>(widget);
    if (anything && !row.isEmpty()) {
        QModelIndex at;
        if (view)
            for (int r = 0; r < view->model()->rowCount(view->rootIndex()) && !at.isValid(); ++r)
                if (McpPlaces::names(row, McpPlaces::rowText(*view, view->model()->index(r, 0, view->rootIndex()))))
                    at = view->model()->index(r, 0, view->rootIndex());
        if (!at.isValid())
            return McpTools::text(QStringLiteral("No row \"%1\" in %2.").arg(row, place.told()), true);
        view->setCurrentIndex(at);
        view->scrollTo(at);
    }
    if (!anything && !McpPlaces::goes(place))
        return McpTools::text(widget ? QStringLiteral("Shown: %1.").arg(place.told())
                                     : QStringLiteral("%1 does something rather than going somewhere: only a Platemaker "
                                                      "started for it, on a copy, lets you press it.").arg(place.told()),
                              !widget);

    // Once this answer is sent: a dialog it opens waits in a loop of its own, and would hold the answer up.
    const QString     how = arguments.value("how").toString();
    QPointer<QWidget> menu(inMenu ? window : nullptr);
    QTimer::singleShot(0, this, [this, action = QPointer(action), widget = QPointer(widget), view = QPointer(view), menu, how] {
        if (action && menu) {   // as Enter on it: its menu may be waiting for which entry was picked
            if (auto* m = qobject_cast<QMenu*>(menu.data()))
                m->setActiveAction(action);
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            send(menu, enter);
            return;
        }
        if (action) {
            action->trigger();
            return;
        }
        if (!widget)
            return;
        auto* const button = qobject_cast<QAbstractButton*>(widget.data());
        if (button && how != QLatin1String("right")) {
            button->click();
            return;
        }
        // At the row picked, else in the middle, of what takes the mouse: a scrolling place's viewport.
        const auto* scrolls = qobject_cast<QAbstractScrollArea*>(widget.data());
        QWidget*    to      = scrolls ? scrolls->viewport() : widget.data();
        QPoint      at      = to->rect().center();
        if (view && view->currentIndex().isValid())
            at = view->visualRect(view->currentIndex()).center();
        // On what a real click there would reach: a list's tile lets the mouse through to the list.
        QWidget* const top = to->window();
        const QPoint   on  = to->mapTo(top, at);
        if (QWidget* hit = top->childAt(on))
            to = hit;
        if (how == QLatin1String("right"))   // up to who has a menu there: a scrolling place answers for its viewport
            while (to != top && to->contextMenuPolicy() == Qt::DefaultContextMenu
                   && !qobject_cast<QAbstractScrollArea*>(to->parentWidget()))
                to = to->parentWidget();
        at                  = to->mapFrom(top, on);
        const QPoint global = to->mapToGlobal(at);
        if (how == QLatin1String("right")) {
            QContextMenuEvent e(QContextMenuEvent::Mouse, at, global);
            send(to, e);
            return;
        }
        const bool twice = how == QLatin1String("double");
        for (const QEvent::Type type : {twice ? QEvent::MouseButtonDblClick : QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, at, global, Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                          Qt::NoModifier);
            if (to)
                send(to, e);
        }
    });
    return McpTools::text(QStringLiteral("Pressed: %1. The places tool, without window, tells what is open now.").arg(place.told()));
}

QJsonObject McpControl::shapeWindow(const QJsonObject& arguments, const McpTools::Peer& peer)
{
    if (const QString why = notInControl(peer); !why.isEmpty())
        return McpTools::text(why, true);
    const QString asked  = arguments.value("window").toString();
    QWidget*      window = asked.isEmpty() ? &m_window : McpPlaces::windowNamed(asked);
    if (!window)
        return McpTools::text(noWindow(asked), true);
    if (arguments.value("close").toBool(false)) {
        if (window == &m_window)
            return McpTools::text(QStringLiteral("The main window stays open."), true);
        const QString title = window->windowTitle();
        QTimer::singleShot(0, window, [window] {   // it may be waited on: once this answer is sent
            if (auto* dialog = qobject_cast<QDialog*>(window))
                dialog->reject();
            else
                window->close();
        });
        return McpTools::text(QStringLiteral("Closed: %1.").arg(title));
    }
    if (arguments.contains("maximized"))
        arguments.value("maximized").toBool() ? window->showMaximized() : window->showNormal();
    if (arguments.contains("width") || arguments.contains("height")) {
        window->showNormal();
        window->resize(arguments.value("width").toInt(window->width()), arguments.value("height").toInt(window->height()));
    }
    return McpTools::text(QStringLiteral("%1 is %2 by %3%4.").arg(window->windowTitle()).arg(window->width()).arg(window->height())
                              .arg(window->isMaximized() ? QStringLiteral(", maximized") : QString()));
}

namespace {

//! @p w painted in the agent's @p colour, with text that reads on it.
void inColour(QWidget* w, const QColor& colour)
{
    w->setAutoFillBackground(true);
    QPalette p = w->palette();
    p.setColor(QPalette::Window, colour);
    p.setColor(QPalette::WindowText, colour.lightnessF() > k_lightText ? Qt::black : Qt::white);
    p.setColor(QPalette::ButtonText, p.color(QPalette::WindowText));
    w->setPalette(p);
}

//! A bar's text's distance from its ends.
constexpr int k_barPadding = 6;
//! The room either side of a bar's ✕, and of the main window's HALT, which must catch the eye first.
constexpr int k_stopPadding = 10;
constexpr int k_haltPadding = 16;
//! The buttons' distance from the bar's edges, so they sit in it as buttons rather than as patches of it.
constexpr int k_stopInset = 3;
//! How strongly the bar's text colour tints the ✕ under the pointer.
constexpr double k_stopTint = 0.25;
//! HALT under the pointer: red, whatever the agent's colour.
constexpr QColor k_haltHover{0xc6, 0x28, 0x28};

//! @p c with the opacity @p alpha, as a style sheet's rgba().
QString rgba(const QColor& c, double alpha)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(alpha);
}
//! A window's title bar lower than this is no title bar (a window the system draws no frame for): the bar then lies
//! across the top of the window itself.
constexpr int k_minTitleBar = 12;

} // namespace

void McpControl::placeBar(QWidget* bar)
{
    if (!bar->isWindow()) {   // inside its window, across the top
        bar->setGeometry(0, 0, bar->parentWidget()->width(), bar->sizeHint().height());
        bar->raise();
        return;
    }
    // Over the window's title bar, which the system draws and no widget can: the bar is a window of its own, owned by
    // the window, so it stays above it, and moves with it (eventFilter()). The system's buttons under it are of no
    // use in a session anyway: input is locked, and a close would only halt, as the bar's ✕ does.
    const QWidget* owner = bar->parentWidget();
    const QRect    inner = owner->geometry();
    const int      title = inner.top() - owner->frameGeometry().top();
    // A maximised window's frame starts above its screen (Windows pushes its border off it): the bar keeps to the
    // part of the title bar that shows.
    bar->setGeometry((title >= k_minTitleBar ? QRect(inner.left(), inner.top() - title, inner.width(), title)
                                              : QRect(inner.topLeft(), QSize(inner.width(), bar->sizeHint().height())))
                     & owner->screen()->geometry());
}

void McpControl::dress(QWidget* window)
{
    if (window->property(McpPlaces::k_notAPlace).toBool())
        return;
    for (const QPointer<QWidget>& f : std::as_const(m_frames))
        if (f && f->parentWidget() == window)
            return;   // dressed already
    const QColor colour = m_session->agent.colour;
    m_frames << new Frame(window, colour);

    // A window of its own over the title bar; where that cannot be placed, a part of the window, over its menu bar, which
    // is locked meanwhile.
    auto* bar = windowsCanBePlaced() ? new QWidget(window, Qt::Tool | Qt::FramelessWindowHint) : new QWidget(window);
    bar->setProperty(McpPlaces::k_notAPlace, true);
    bar->setAttribute(Qt::WA_ShowWithoutActivating);
    inColour(bar, colour);
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(k_barPadding, k_stopInset, k_stopInset, k_stopInset);
    // A ✕ tinted under the pointer; on the main window a HALT that stands out from the start, a rounded button in
    // the bar's colours inverted, turning red under the pointer. Full height, so it is easy to hit.
    const bool   main = window == &m_window;
    const QColor ink  = bar->palette().color(QPalette::WindowText);
    auto*        stop = new QToolButton(bar);
    stop->setText(main ? tr("\u2715  HALT") : QStringLiteral("\u2715"));
    stop->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    stop->setCursor(Qt::PointingHandCursor);
    stop->setStyleSheet(
        main ? QStringLiteral("QToolButton { border: none; border-radius: 4px; padding: 0 %1px; font-weight: bold;"
                              " background: %2; color: %3; }"
                              "QToolButton:hover { background: %4; color: white; }")
                   .arg(k_haltPadding)
                   .arg(ink.name(), colour.name(), k_haltHover.name())
             : QStringLiteral("QToolButton { border: none; border-radius: 4px; padding: 0 %1px; background: transparent;"
                              " color: %2; }"
                              "QToolButton:hover { background: %3; }")
                   .arg(k_stopPadding)
                   .arg(ink.name(), rgba(ink, k_stopTint)));
    stop->setToolTip(tr("HALT: stop the assistant now and take Platemaker back."));
    // Queued: halt() deletes the bar, and with it the button still inside its click.
    connect(stop, &QToolButton::clicked, this, &McpControl::halt, Qt::QueuedConnection);
    if (main) {   // who is in control, and what it did last: a dialog may be narrower than that is long
        m_bannerText = new QLabel(bar);
        row->addWidget(m_bannerText, 1);
        updateBanner();
    } else {
        row->addStretch(1);
    }
    row->addWidget(stop);
    m_bars << bar;
    placeBar(bar);
    bar->show();
}

void McpControl::showHud()
{
    for (QWidget* w : McpPlaces::windowsOnScreen())
        dress(w);
    m_tick->start();
}

void McpControl::hideHud()
{
    m_tick->stop();
    closeMenus();   // one it opened would be left hanging with no one's click to close it
    for (const auto* list : {&m_frames, &m_bars})
        for (const QPointer<QWidget>& w : *list)
            delete w;
    m_frames.clear();
    m_bars.clear();
    m_bannerText = nullptr;
}

void McpControl::updateBanner()
{
    if (!m_session || !m_bannerText)
        return;
    const qint64 seconds = m_session->sinceLast.elapsed() / k_tickMs;
    m_bannerText->setText(tr("<b>%1</b> is controlling Platemaker — last %2, %n s ago", "", int(seconds))
                              .arg(m_session->agent.describe().toHtmlEscaped(), m_session->lastTitle));
}

bool McpControl::eventFilter(QObject* watched, QEvent* event)
{
    if (!m_session || event == m_own)
        return false;
    auto* widget = qobject_cast<QWidget*>(watched);
    switch (event->type()) {
    case QEvent::Resize:
        for (const QPointer<QWidget>& f : std::as_const(m_frames))
            if (f && f->parentWidget() == watched)
                f->setGeometry(widget->rect());
        [[fallthrough]];
    case QEvent::Move:
        for (const QPointer<QWidget>& b : std::as_const(m_bars))
            if (b && b->parentWidget() == watched)
                placeBar(b);
        return false;
    case QEvent::ChildAdded:
    case QEvent::ZOrderChange: {
        // What a window is given, or raises, during the session (a project's dock) goes over what it had: the frame
        // and a bar inside it go back on top, the bar last.
        const auto hud = [watched](const QPointer<QWidget>& w) { return w == watched; };
        if (std::any_of(m_frames.cbegin(), m_frames.cend(), hud) || std::any_of(m_bars.cbegin(), m_bars.cend(), hud))
            return false;   // our own raise() below
        // After the event: a dock becomes its tab row's current one only while it is the topmost.
        const QObject* window = event->type() == QEvent::ChildAdded ? watched : watched->parent();
        QTimer::singleShot(0, this, [this, window] {
            for (const auto* list : {&m_frames, &m_bars})
                for (const QPointer<QWidget>& w : *list)
                    if (w && !w->isWindow() && w->parentWidget() == window)
                        w->raise();
        });
        return false;
    }
    case QEvent::Show:
        // A window shown during the session — one the assistant opened, or a dialog a tool raised — is dressed
        // as the others: framed, and HALT in reach on it.
        if (widget && widget->isWindow()
            && (widget->windowType() == Qt::Window || widget->windowType() == Qt::Dialog
                || widget->windowType() == Qt::Tool))
            QTimer::singleShot(0, this, [this, w = QPointer<QWidget>(widget)] {
                if (w && m_session && w->isVisible())
                    dress(w);
            });
        return false;
    case QEvent::Close:
        // The author closing a window (its X, Alt+F4: from the system) stops the assistant first, and closes nothing.
        // The application closing one of its own (a tooltip, a page made a dock) is no one's HALT.
        // Nor is a menu's: the desktop itself may dismiss one (Wayland does, in a window not clicked yet).
        if (widget && widget->isWindow() && widget->windowType() != Qt::Popup && event->spontaneous()) {
            event->ignore();
            QTimer::singleShot(0, this, &McpControl::halt);
            return true;
        }
        return false;
    case QEvent::ShortcutOverride:
        event->accept();   // taken: no shortcut fires (its QAction is no widget, so it would pass below)
        return true;
    case QEvent::Shortcut:
        return true;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove:
    case QEvent::Wheel:
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::ContextMenu:
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::Drop:
    case QEvent::TabletPress:
    case QEvent::TabletRelease:
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
        // Everything the author could act with is swallowed, except on a bar: HALT stays in reach. The
        // window's own copy of an event (a QWindow, no widget) passes: it is handed to the widget it is for,
        // and judged there.
        if (!widget)
            return false;
        for (const QPointer<QWidget>& b : std::as_const(m_bars))
            if (b && (widget == b || b->isAncestorOf(widget)))
                return false;
        return true;
    default:
        return false;
    }
}
