#ifndef MCPBRIDGE_HPP
#define MCPBRIDGE_HPP

#include "localpipe.hpp"

#include <QByteArray>
#include <QString>

#include <functional>
#include <memory>
#include <mutex>
#include <thread>

/**
 * \brief `Platemaker mcp`: what an AI assistant's MCP client starts. Forwards lines between the client (its
 *        stdin and stdout) and the open application's McpServer.
 *
 * Knows no MCP: one line in, the same line to the application; one line back, the same line out.
 *
 * **It lives as long as its connection.** The application not reachable (not running, or access off in
 * Preferences): it answers the request with an error and is gone. The application closed, or access turned
 * off: gone too. The bridge is Platemaker's own executable, and a running one cannot be replaced, so a bridge
 * outliving the application would hold up a rebuild or an update; the client connects again when asked
 * (`/mcp` in Claude Code). It never starts the application.
 *
 * forward() is called from one thread; what the application answers is written from a reader thread, so @p out
 * is called from both, never at once; so may @p gone be.
 */
class McpBridge
{
public:
    /**
     * \brief The command-line word that makes the application this bridge: `Platemaker mcp`.
     *
     * A word, not an option: `--mcp` is taken for one of their own options by clients' command lines (`claude mcp
     * add … -- … --mcp` in PowerShell, which drops the `--` before a script such as `claude.ps1` sees it).
     */
    static constexpr char k_option[] = "mcp";

    //! How long the application is waited for while it is there and busy, in a large scene say. One that is not there is known at once.
    static constexpr int k_connectMs = 60'000;

    //! The message a request gets while the application cannot be reached.
    static constexpr char k_unreachable[] = "Platemaker is not running, AI-assistant access is off "
                                            "(Edit > Preferences > AI assistant), or it has been busy for a minute.";

    //! Where one line goes back to the client, without its line break.
    using Out = std::function<void(const QByteArray& line)>;

    //! Reaches the application listening under @p name; answers through @p out; calls @p gone once it cannot.
    McpBridge(Out out, std::function<void()> gone, QString name);
    ~McpBridge();   //!< Drops the connection and waits for its reader.

    //! One message from the client, without its line break.
    void forward(const QByteArray& line);

private:
    void write(const QByteArray& line);
    void read();
    void unreachable(const QByteArray& line);
    void gone();

    Out                                m_out;
    std::function<void()>              m_gone;
    QString                            m_name;
    std::mutex                         m_outLock;
    std::unique_ptr<LocalPipe::Client> m_client;   //!< Made by the first forward(); never another.
    std::thread                        m_reader;
};

//! The bridge as a process: stdin and stdout, until stdin ends. Returns the exit code.
int runMcpBridge();

#endif // MCPBRIDGE_HPP
