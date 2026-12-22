#include "mcpcontrol.hpp"
#include "history.hpp"
#include "mcpplaces.hpp"
#include "mcpserver.hpp"

#include <QApplication>
#include <QBuffer>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QToolButton>
#include <QTimer>
#include <QUndoStack>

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
            return McpTools::text(QString::fromUtf8(QJsonDocument(windows).toJson(QJsonDocument::Compact)));
        }
        const QWidget* window = McpPlaces::windowNamed(asked);
        if (!window)
            return McpTools::text(noWindow(asked), true);
        return McpTools::text(QString::fromUtf8(
            QJsonDocument(McpPlaces::map(*window, a.value("hidden").toBool(false))).toJson(QJsonDocument::Compact)));
    });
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

QString McpControl::refusal(const McpTools::Peer& peer) const
{
    if (!m_session)
        return QStringLiteral("Call take_control first: the author must see that you are in control.");
    if (m_session->peer != peer.id)
        return QStringLiteral("Another assistant (%1) is in control of Platemaker.").arg(m_session->agent.describe());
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
    if (QApplication::activeModalWidget())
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

    // The frame and the bars are not part of the window: hidden for the grab, shown again before the screen
    // is painted, so the author sees at most a flicker.
    const auto hud = [this](bool visible) {
        for (const auto* list : {&m_frames, &m_bars})
            for (const QPointer<QWidget>& w : *list)
                if (w)
                    w->setVisible(visible);
    };
    hud(false);
    const QPixmap grabbed = target->grab();
    hud(true);

    // In logical pixels, the layout as Qt lays it out: a model scales a larger picture down anyway.
    QImage picture = grabbed.toImage();
    if (picture.size() != target->size())
        picture = picture.scaled(target->size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QByteArray png;
    QBuffer    buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    picture.save(&buffer, "PNG");
    return McpTools::image(png);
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

    auto* bar = new QWidget(window, Qt::Tool | Qt::FramelessWindowHint);
    bar->setProperty(McpPlaces::k_notAPlace, true);
    bar->setAttribute(Qt::WA_ShowWithoutActivating);
    inColour(bar, colour);
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(k_barPadding, k_stopInset, k_stopInset, k_stopInset);
    auto* text = new QLabel(tr("<b>%1</b> is in control").arg(m_session->agent.describe().toHtmlEscaped()), bar);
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
    row->addWidget(text, 1);
    row->addWidget(stop);
    m_bars << bar;
    if (main) {   // the main window's says what the assistant did last, and when
        m_bannerText = text;
        updateBanner();
    }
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
    if (!m_session)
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
        if (widget && widget->isWindow() && event->spontaneous()) {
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
