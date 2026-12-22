#ifndef MCPSERVER_HPP
#define MCPSERVER_HPP

#include "localpipe.hpp"
#include "mcptools.hpp"

#include <QElapsedTimer>
#include <QObject>
#include <QString>

#include <chrono>

//! Whether an AI assistant may connect, and whether it may change anything: *Preferences → AI assistant*.
struct McpSettings
{
    //! How long a frame in the assistant's colour stays around what it changed, by default; 0 for none.
    static constexpr int k_defaultMarkSeconds = 5;

    bool enabled     = false;
    bool readOnly    = false;
    int  markSeconds = k_defaultMarkSeconds;   //!< How long that frame stays.
    //! Whether it may write a file outside the workspace's folder (a preset pack, a font); off by default.
    bool writeAnywhere = false;
    //! The least time between two of its changes, in milliseconds, so the author can follow them; 0, none.
    int  paceMs = 0;

    //! markSeconds in milliseconds, as a timer takes it.
    [[nodiscard]] int markMs() const
    {
        return int(std::chrono::milliseconds(std::chrono::seconds(markSeconds)).count());
    }

    //! The environment variable that makes this instance a **stage**, for an assistant to press anything in, on a copy of
    //! a workspace: the folder its own settings are kept in, so it neither reads nor writes the author's. By default the
    //! assistant may connect there, and no frame stays round its changes, for its pictures' sake.
    static constexpr char k_stageVariable[] = "PLATEMAKER_MCP_STAGE";
    [[nodiscard]] static bool stage() { return qEnvironmentVariableIsSet(k_stageVariable); }

    [[nodiscard]] static McpSettings load();
    void save() const;
};

/**
 * \brief Where an AI assistant reaches the open application: a local socket, never a network one.
 *
 * A LocalPipe — a named pipe on Windows, a socket file elsewhere — open to the current user only and closed to
 * other computers. It listens only while McpSettings::enabled. The assistant's MCP client
 * starts `Platemaker mcp` (McpBridge), which forwards its lines here.
 *
 * One line is one JSON-RPC message (the MCP stdio transport's framing); each is answered by tools(), on the
 * GUI thread, so a tool may touch widgets.
 */
class McpServer : public QObject
{
    Q_OBJECT

public:
    //! The environment variable that names the socket instead, for the application and its bridge alike.
    static constexpr char k_socketVariable[] = "PLATEMAKER_MCP_SOCKET";

    //! The socket's name: one per user, so two users of one machine never meet; k_socketVariable's if set.
    [[nodiscard]] static QString socketName();

    //! Listens, when on, under @p name (another name only for tests).
    explicit McpServer(QObject* parent = nullptr, QString name = socketName());

    [[nodiscard]] McpTools& tools() { return m_tools; }
    [[nodiscard]] bool      isListening() const { return m_listener != nullptr; }

    //! Listens or stops as @p settings say; stopping drops every connection.
    void apply(const McpSettings& settings);

signals:
    //! After apply(): whether it listens, or whether it is read-only, may have changed.
    void changed();
    //! The connection known to the tools as McpTools::Peer::id @p peer is gone.
    void peerGone(int peer);

private:
    void listen();
    void stop();
    void serve(LocalPipe::Connection* connection);

    QString       m_name;
    int           m_paceMs = 0;          //!< McpSettings::paceMs.
    QElapsedTimer m_sinceWrite;          //!< Since the last change ended; invalid before the first.
    McpTools      m_tools;
    LocalPipe::Listener* m_listener = nullptr;
    int                  m_lastPeer = 0;   //!< Connections are numbered from 1, never reused.
};

#endif // MCPSERVER_HPP
