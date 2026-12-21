#ifndef MCPBRIDGE_HPP
#define MCPBRIDGE_HPP

#include "localpipe.hpp"

#include <QByteArray>
#include <QString>

#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

/**
 * \brief `Platemaker mcp`: what an AI assistant's MCP client starts. Forwards lines between the client (its
 *        stdin and stdout) and the open application's McpServer.
 *
 * Knows no MCP: one line in, the same line to the application; one line back, the same line out. When the
 * application is not listening (not running, or access off in Preferences) it answers each request itself
 * with an error, and tries to connect again with the next one, so turning access on needs no restart of the
 * client. It never starts the application.
 *
 * forward() is called from one thread; what the application answers is written from a reader thread, so @p out
 * is called from both, never at once.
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

    //! How long one attempt to reach the application waits.
    static constexpr int k_connectMs = 1000;

    //! The message a request gets while the application cannot be reached.
    static constexpr char k_unreachable[] = "Platemaker is not running, or AI-assistant access is off "
                                            "(Edit > Preferences > AI assistant).";

    //! Where one line goes back to the client, without its line break.
    using Out = std::function<void(const QByteArray& line)>;

    //! Reaches the application listening under @p name; answers through @p out.
    McpBridge(Out out, QString name);
    ~McpBridge();   //!< Drops the connection and waits for its reader.

    //! One message from the client, without its line break.
    void forward(const QByteArray& line);

private:
    void write(const QByteArray& line);
    void read(const std::shared_ptr<LocalPipe::Client>& client);

    Out                                m_out;
    QString                            m_name;
    std::mutex                         m_outLock;
    std::shared_ptr<LocalPipe::Client> m_client;   //!< Touched by forward()'s thread only.
    std::vector<std::thread>           m_readers;  //!< One per connection made; the finished ones are idle.
};

//! The bridge as a process: stdin and stdout, until stdin ends. Returns the exit code.
int runMcpBridge();

#endif // MCPBRIDGE_HPP
