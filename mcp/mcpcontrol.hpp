#ifndef MCPCONTROL_HPP
#define MCPCONTROL_HPP

#include "mcptools.hpp"

#include <QColor>
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <optional>

class History;
class McpServer;
class QLabel;
class QTimer;
class QWidget;

/**
 * \brief An AI assistant in control of the application: the session its changes need, and what the author sees
 *        and can do meanwhile.
 *
 * The assistant calls `take_control`, changes what it was asked to, and calls
 * `release_control`. Between the two:
 * - **the author cannot act**: every mouse, key, wheel, drop and close event in the application is swallowed,
 *   except on a bar's ✕, which is HALT;
 * - **the window says so**, like a game's HUD: a frame around each window in the agent's colour, and a bar over its
 *   title bar naming the agent; the main window's also names the last thing it did (and how long ago — a model
 *   thinks between calls);
 * - **every timeline gathers its changes into one step**, "AI: <the agent>" (History::beginGroup()).
 *
 * HALT, or the assistant's connection dropping, ends the session at once and lifts the lock; then the author is
 * asked whether to keep what the assistant changed or undo it. A writing tool is refused outside a session, in
 * another peer's session, and while a modal dialog is open.
 */
class McpControl : public QObject
{
    Q_OBJECT

public:
    //! The frame's width around each window, in pixels.
    static constexpr int k_frame = 4;

    /**
     * \brief Takes charge of @p server's sessions, drawn on @p window.
     * \param timelines Every undo timeline a session may touch (the workspace's, each project's), asked anew
     *                  at each take_control.
     */
    McpControl(McpServer& server, QWidget& window, std::function<QList<History*>()> timelines,
               QObject* parent = nullptr);
    ~McpControl() override;

    //! Who an agent is, as far as the window can tell, and its colour.
    struct Agent
    {
        QString name;      //!< The application the author runs (Hermes), else the model, else "An AI assistant".
        QColor  colour;
        QString version;   //!< The application's version, when it said it (clientInfo).
        QString model;     //!< The model it said it is, in take_control; may be empty.
        qint64  process = 0;   //!< The bridge's process: ending it disconnects the assistant.

        //! "Hermes 0.4 — Qwen3-27B, PID 125044": what is known of it, for the author and for other assistants.
        [[nodiscard]] QString describe() const;
    };

    //! The colour of the agent in control, for what its writes light up; invalid outside a session.
    [[nodiscard]] QColor sessionColour() const { return m_session ? m_session->agent.colour : QColor(); }
    //! Whether an assistant is in control now.
    [[nodiscard]] bool inSession() const { return m_session.has_value(); }

    /**
     * \brief Recognises the agent of @p peer by what it tells, its application first — what the author sees and
     *        chose (Hermes running Qwen is Hermes): the client's name, else the @p application and then the
     *        @p model the assistant gave take_control, both optional; else an unnamed assistant, in violet.
     *
     * Only what the connection and the assistant tell: no other process is looked at. The colour is a courtesy.
     */
    [[nodiscard]] static Agent agentFor(const McpTools::Peer& peer, const QString& application, const QString& model);

signals:
    //! A session was stopped by the author (HALT) or by its connection dropping: what it started must stop too.
    void halted();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Session
    {
        int                       peer = 0;
        Agent                     agent;
        QList<QPointer<History>>  timelines;
        QString                   lastTitle;
        QElapsedTimer             sinceLast;
    };

    [[nodiscard]] QJsonObject take(const QJsonObject& arguments, const McpTools::Peer& peer);
    [[nodiscard]] QJsonObject release(const McpTools::Peer& peer);
    [[nodiscard]] QString     refusal(const McpTools::Peer& peer) const;
    //! The `screenshot` tool: a window as on screen, without the frame and the bar, in logical pixels.
    [[nodiscard]] QJsonObject screenshot(const QJsonObject& arguments);
    //! What the `go_to` and `press` tools do with a place; @p anything: press any, not only what goes somewhere.
    [[nodiscard]] QJsonObject use(const QJsonObject& arguments, const McpTools::Peer& peer, bool anything);
    //! The `window` tool: a window sized, maximised or closed.
    [[nodiscard]] QJsonObject shapeWindow(const QJsonObject& arguments, const McpTools::Peer& peer);
    //! Why @p peer may not use the application's windows now, a dialog open or not; empty if it may.
    [[nodiscard]] QString     notInControl(const McpTools::Peer& peer) const;
    //! Sends @p event to @p to through the lock, which lets this one through (eventFilter()).
    void                      send(QWidget* to, QEvent& event);
    void                      halt();
    //! Ends the session and lifts the lock; answers the timelines that hold a step of it.
    QList<History*> end();
    void            showHud();
    void            hideHud();
    //! Frames @p window and lays a bar over its title bar: on every window on screen when the session starts, and on
    //! each one shown during it.
    void            dress(QWidget* window);
    //! Lays @p bar over its window's title bar, or across the window's top when it has none.
    static void     placeBar(QWidget* bar);
    void            updateBanner();

    QWidget&                          m_window;
    std::function<QList<History*>()>  m_timelines;
    std::optional<Session>            m_session;
    //! The main window's bar's text, which says what the assistant did last.
    QLabel*                           m_bannerText = nullptr;
    QList<QPointer<QWidget>>          m_frames;
    //! A bar over every window's title bar with a ✕ that is HALT, so it is in reach from whichever window is in front.
    //! The main window's also says who is in control.
    QList<QPointer<QWidget>>          m_bars;
    QTimer*                           m_tick = nullptr;
    const QEvent*                     m_own  = nullptr;   //!< The event send() is sending, while it is.
};

#endif // MCPCONTROL_HPP
