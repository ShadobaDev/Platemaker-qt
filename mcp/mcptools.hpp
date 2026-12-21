#ifndef MCPTOOLS_HPP
#define MCPTOOLS_HPP

#include <QByteArray>
#include <QJsonObject>
#include <QString>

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
 * A tool is marked as one that writes or not: while read-only, the writing ones are neither listed nor run.
 */
class McpTools
{
public:
    //! The protocol revision this server implements (MCP specification, by its date).
    static constexpr char k_protocolVersion[] = "2025-06-18";

    struct Tool
    {
        QString     name;
        QString     description;
        QJsonObject inputSchema;   //!< A JSON Schema of the arguments; an object with no properties if none.
        bool        writes = false;
        //! Runs the tool on its arguments; answers a `tools/call` result (see text()).
        std::function<QJsonObject(const QJsonObject& arguments)> run;
    };

    void add(Tool tool) { m_tools.push_back(std::move(tool)); }
    void setReadOnly(bool readOnly) { m_readOnly = readOnly; }
    [[nodiscard]] bool readOnly() const { return m_readOnly; }

    /**
     * \brief Answers one message: a JSON-RPC request as UTF-8 JSON, without its line break.
     * \return The answer, compact JSON on one line without a line break; empty for a notification.
     */
    [[nodiscard]] QByteArray handle(const QByteArray& message) const;

    //! A `tools/call` result holding @p text; @p error marks a tool that failed (the assistant reads why).
    [[nodiscard]] static QJsonObject text(const QString& text, bool error = false);

private:
    [[nodiscard]] const Tool* find(const QString& name) const;

    std::vector<Tool> m_tools;
    bool              m_readOnly = false;
};

#endif // MCPTOOLS_HPP
