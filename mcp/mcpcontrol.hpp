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
 * The assistant calls `take_control` (with a label of the job), changes what it was asked to, and calls
 * `release_control`. Between the two:
 * - **the author cannot act**: every mouse, key, wheel, drop and close event in the application is swallowed,
 *   except on the HALT button;
 * - **the window says so**, like a game's HUD: a frame around each window in the agent's colour, and a banner
 *   naming the agent, the job and the last thing it did (and how long ago — a model thinks between calls);
 * - **every timeline gathers its changes into one step**, "AI: <the label>" (History::beginGroup()).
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
        QString name;
        QColor  colour;
    };
    //! From what the assistant declared in take_control, else the client's name; else an unnamed assistant.
    [[nodiscard]] static Agent agentFor(const QString& declared, const QString& client);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Session
    {
        int                       peer = 0;
        QString                   label;
        Agent                     agent;
        QList<QPointer<History>>  timelines;
        QString                   lastTitle;
        QElapsedTimer             sinceLast;
    };

    [[nodiscard]] QJsonObject take(const QJsonObject& arguments, const McpTools::Peer& peer);
    [[nodiscard]] QJsonObject release(const McpTools::Peer& peer);
    [[nodiscard]] QString     refusal(const McpTools::Peer& peer) const;
    void                      halt();
    //! Ends the session and lifts the lock; answers the timelines that hold a step of it.
    QList<History*> end();
    void            showHud();
    void            hideHud();
    void            updateBanner();

    QWidget&                          m_window;
    std::function<QList<History*>()>  m_timelines;
    std::optional<Session>            m_session;
    QWidget*                          m_banner = nullptr;
    QLabel*                           m_bannerText = nullptr;
    QList<QPointer<QWidget>>          m_frames;
    QTimer*                           m_tick = nullptr;
};

#endif // MCPCONTROL_HPP
