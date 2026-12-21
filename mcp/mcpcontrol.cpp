#include "mcpcontrol.hpp"
#include "history.hpp"
#include "mcpserver.hpp"

#include <QApplication>
#include <QBuffer>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QTimer>
#include <QUndoStack>

#include <array>

namespace {

//! How often the banner's "… s ago" moves on.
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

QJsonObject schema(const char* json)
{
    return QJsonDocument::fromJson(json).object();
}

//! The application's windows on screen: a window, a dialog, a floating dock (a tool window); not a menu or a
//! tooltip. By type: Qt::Popup's flag holds Qt::Window's bit, so a mask test would turn every window away.
QList<QWidget*> windowsOnScreen()
{
    QList<QWidget*> windows;
    for (QWidget* w : QApplication::topLevelWidgets()) {
        const Qt::WindowType type = w->windowType();
        if (w->isVisible() && (type == Qt::Window || type == Qt::Dialog || type == Qt::Tool))
            windows << w;
    }
    return windows;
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
        QPainter p(this);
        p.setPen(QPen(m_colour, McpControl::k_frame));
        p.setBrush(Qt::NoBrush);
        p.drawRect(rect().adjusted(McpControl::k_frame / 2, McpControl::k_frame / 2, -McpControl::k_frame / 2,
                                   -McpControl::k_frame / 2));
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
    tools.add({QStringLiteral("take_control"), tr("took control"),
               QStringLiteral("Take control of Platemaker before changing anything. The author watches your changes "
                              "drawn and cannot use the application until you call release_control, so take it "
                              "only when you are about to change something, and release it as soon as you are done."),
               schema(R"({"type":"object","properties":{
                   "application":{"type":"string","description":"Optional, a courtesy: the application you run in (Claude Code, Hermes, Gemini CLI…). The window takes its colour from it."},
                   "model":{"type":"string","description":"Optional, a courtesy: the model you are, e.g. claude-opus-5-5 or Qwen3-27B. The author sees it, and so does another assistant told that you are in control."}}})"),
               McpTools::Kind::Control, [this](const QJsonObject& a, const McpTools::Peer& p) { return take(a, p); }});
    tools.add({QStringLiteral("release_control"), tr("released control"),
               QStringLiteral("Give Platemaker back to the author once your changes are done. Everything you changed "
                              "since take_control becomes one step the author can undo."),
               schema(R"({"type":"object","properties":{}})"), McpTools::Kind::Control,
               [this](const QJsonObject&, const McpTools::Peer& p) { return release(p); }});
    tools.add({QStringLiteral("screenshot"), tr("looked at the window"),
               QStringLiteral("A picture of a Platemaker window as it is on screen now, in its logical pixels: the main "
                              "window, or another open window (a dialog, a floating panel) named by its title. It "
                              "shows what the author sees; it does not open or switch anything."),
               schema(R"({"type":"object","properties":{
                   "window":{"type":"string","description":"Optional: the title of the window to picture; the main window if left out."}}})"),
               McpTools::Kind::Read, [this](const QJsonObject& a, const McpTools::Peer&) { return screenshot(a); }});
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
    if (!title.isEmpty()) {
        target = nullptr;
        QStringList titles;
        for (QWidget* w : windowsOnScreen()) {
            titles << w->windowTitle();
            if (w->windowTitle() == title)
                target = w;
        }
        if (!target)
            return McpTools::text(QStringLiteral("No window \"%1\". The windows: %2.")
                                      .arg(title, titles.join(QStringLiteral(", "))),
                                  true);
    }

    // The frame and the banner are not part of the window: hidden for the grab, shown again before the screen
    // is painted, so the author sees at most a flicker.
    const auto hud = [this](bool visible) {
        for (const QPointer<QWidget>& f : std::as_const(m_frames))
            if (f)
                f->setVisible(visible);
        if (m_banner)
            m_banner->setVisible(visible);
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

void McpControl::showHud()
{
    const QColor colour = m_session->agent.colour;
    for (QWidget* w : windowsOnScreen())
        m_frames << new Frame(w, colour);

    m_banner = new QWidget(&m_window);
    m_banner->setAutoFillBackground(true);
    QPalette p = m_banner->palette();
    p.setColor(QPalette::Window, colour);
    p.setColor(QPalette::WindowText, colour.lightnessF() > k_lightText ? Qt::black : Qt::white);
    m_banner->setPalette(p);
    auto* row    = new QHBoxLayout(m_banner);
    m_bannerText = new QLabel(m_banner);
    auto* stop   = new QPushButton(tr("HALT"), m_banner);
    stop->setToolTip(tr("Stop the assistant now and take Platemaker back."));
    // Queued: halt() deletes the banner, and with it the button still inside its click.
    connect(stop, &QPushButton::clicked, this, &McpControl::halt, Qt::QueuedConnection);
    row->addWidget(m_bannerText);
    row->addWidget(stop);
    updateBanner();
    m_banner->show();
    m_banner->raise();
    m_tick->start();
}

void McpControl::hideHud()
{
    m_tick->stop();
    for (const QPointer<QWidget>& f : std::as_const(m_frames))
        delete f;
    m_frames.clear();
    delete m_banner;
    m_banner     = nullptr;
    m_bannerText = nullptr;
}

void McpControl::updateBanner()
{
    if (!m_session || !m_banner)
        return;
    const qint64 seconds = m_session->sinceLast.elapsed() / k_tickMs;
    m_bannerText->setText(tr("<b>%1</b> is controlling Platemaker — last %2, %n s ago", "", int(seconds))
                              .arg(m_session->agent.describe().toHtmlEscaped(), m_session->lastTitle));
    m_banner->adjustSize();
    m_banner->move((m_window.width() - m_banner->width()) / 2, k_frame);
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
        if (watched == &m_window)
            updateBanner();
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
        // Everything the author could act with is swallowed, except on the banner: HALT stays in reach. The
        // window's own copy of an event (a QWindow, no widget) passes: it is handed to the widget it is for,
        // and judged there.
        if (!widget)
            return false;
        return !(m_banner && (widget == m_banner || m_banner->isAncestorOf(widget)));
    default:
        return false;
    }
}
