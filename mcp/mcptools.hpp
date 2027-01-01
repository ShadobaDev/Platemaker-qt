#ifndef MCPTOOLS_HPP
#define MCPTOOLS_HPP

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

/**
 * \brief The Model Context Protocol as Platemaker speaks it: JSON-RPC 2.0 messages in, answers out, and the
 *        table of tools an AI assistant may call.
 *
 * Knows nothing of sockets (McpServer carries the lines) nor of the application (whoever owns what a tool
 * changes registers it). Answers `initialize`, `ping`, `tools/list` and `tools/call`; any other request is
 * "method not found", and a notification (a message without an id) is answered by nothing.
 *
 * What the assistant is told — the instructions, and each tool's name, description and arguments — is declared by
 * a manifest (mcp/tools.json); the work of each tool is bound to its name by whoever owns what it touches. A tool
 * declared with no work bound is neither listed nor run.
 *
 * A tool reads, writes, or controls the session writing needs (take and release control). While read-only,
 * only the reading ones are listed and run; a writing one runs only when the write gate lets it.
 */
class McpTools
{
public:
    //! The protocol revision this server implements (MCP specification, by its date).
    static constexpr char k_protocolVersion[] = "2025-06-18";

    //! One connection, as the tools see it.
    struct Peer
    {
        int     id = 0;
        QString client;    //!< What `initialize` said it is (clientInfo.name), e.g. "claude-code"; empty before.
        QString version;   //!< …and its version (clientInfo.version).
        //! The bridge's process (`Platemaker mcp`), as the connection tells it; 0 if it cannot. Ending it
        //! disconnects the assistant, as HALT does.
        qint64  process = 0;
    };

    enum class Kind
    {
        Read,      //!< Changes nothing: runs any time.
        Write,     //!< Changes the document: only through the write gate (a session held by this peer).
        Control,   //!< The session's own business, outside a session's step: take or release control, open a
                   //!< workspace. Hidden, like writes, while read-only.
    };

    //! Runs a tool on its arguments, for @p peer; answers a `tools/call` result (see text()).
    using Run = std::function<QJsonObject(const QJsonObject& arguments, const Peer& peer)>;

    struct Tool
    {
        QString     name;
        QString     title;         //!< For people: what the window says the assistant did ("changed the script").
        QString     description;   //!< For the assistant.
        QJsonObject inputSchema;   //!< A JSON Schema of the arguments; an object with no properties if none.
        Kind        kind = Kind::Read;
        bool        staged = false;   //!< Offered only on a stage (setStage()).
        Run         run;           //!< Empty until bound.
    };

    /**
     * \brief Declares the instructions and the tools @p manifest lists, in its order: UTF-8 JSON in the form of
     *        mcp/tools.json.
     * \return What is wrong with it; empty if nothing. A manifest with anything wrong declares nothing.
     */
    [[nodiscard]] QString declare(const QByteArray& manifest);
    //! Gives the declared tool named @p name its work.
    void bind(const QString& name, Run run);
    //! Where the manifest and the code disagree: a tool declared with no work bound, or work bound to a name the
    //! manifest does not declare. Empty once the application is wired.
    [[nodiscard]] QStringList mismatches() const;
    void setReadOnly(bool readOnly) { m_readOnly = readOnly; }
    //! Whether this instance is a stage: one started for an assistant to press anything in, on a copy (McpSettings::stage()).
    void setStage(bool stage) { m_stage = stage; }
    [[nodiscard]] bool readOnly() const { return m_readOnly; }

    //! Why @p peer may not write now; empty if it may. Without a gate nothing may write.
    void setWriteGate(std::function<QString(const Peer& peer)> gate) { m_writeGate = std::move(gate); }
    //! Told of every tool about to run, before it runs.
    void setObserver(std::function<void(const Peer& peer, const Tool& tool)> observer) { m_observer = std::move(observer); }

    //! Asked after a writing tool ran: what went wrong that its own answer does not know (a file not written), empty if
    //! nothing. It is added to the answer, which is an error then. Asked before it too, and dropped: what was left from
    //! before is not this tool's.
    void setProblems(std::function<QString()> problems) { m_problems = std::move(problems); }

    /**
     * \brief Answers one message from @p peer: a JSON-RPC request as UTF-8 JSON, without its line break.
     * \return The answer, compact JSON on one line without a line break; empty for a notification.
     */
    [[nodiscard]] QByteArray handle(const QByteArray& message, Peer& peer) const;
    //! Whether @p message calls a tool that changes the document (Kind::Write): what McpSettings::paceMs spaces out.
    [[nodiscard]] bool changes(const QByteArray& message) const;

    //! A `tools/call` result holding @p text; @p error marks a tool that failed (the assistant reads why).
    [[nodiscard]] static QJsonObject text(const QString& text, bool error = false);
    //! A `tools/call` result holding a picture: @p png, the bytes of a PNG file, and what is said of it, if anything.
    [[nodiscard]] static QJsonObject image(const QByteArray& png, const QString& said = {});

private:
    [[nodiscard]] const Tool* find(const QString& name) const;
    [[nodiscard]] bool listed(const Tool& tool) const
    {
        return tool.run && !(m_readOnly && tool.kind != Kind::Read) && (m_stage || !tool.staged);
    }

    QString                                          m_instructions;
    std::vector<Tool>                                m_tools;
    QStringList                                      m_unknown;   //!< Names bound but not declared.
    bool                                             m_readOnly = false;
    bool                                             m_stage = false;
    std::function<QString(const Peer&)>              m_writeGate;
    std::function<void(const Peer&, const Tool&)>    m_observer;
    std::function<QString()>                         m_problems;
};

#endif // MCPTOOLS_HPP
