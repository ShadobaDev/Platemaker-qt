#include "mcptools.hpp"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>

namespace {

//! JSON-RPC 2.0's error codes (its specification, section 5.1).
constexpr int k_parseError     = -32700;
constexpr int k_invalidRequest = -32600;
constexpr int k_methodNotFound = -32601;
constexpr int k_invalidParams  = -32602;

QByteArray compact(const QJsonObject& o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

QByteArray answer(const QJsonValue& id, const QJsonObject& result)
{
    return compact({{"jsonrpc", "2.0"}, {"id", id}, {"result", result}});
}

QByteArray failure(const QJsonValue& id, int code, const QString& message)
{
    return compact({{"jsonrpc", "2.0"}, {"id", id}, {"error", QJsonObject{{"code", code}, {"message", message}}}});
}

} // namespace

QJsonObject McpTools::text(const QString& text, bool error)
{
    return {{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}, {"isError", error}};
}

QJsonObject McpTools::image(const QByteArray& png)
{
    return {{"content", QJsonArray{QJsonObject{{"type", "image"},
                                               {"data", QString::fromLatin1(png.toBase64())},
                                               {"mimeType", "image/png"}}}}};
}

const McpTools::Tool* McpTools::find(const QString& name) const
{
    for (const Tool& t : m_tools)
        if (t.name == name)
            return &t;
    return nullptr;
}

QByteArray McpTools::handle(const QByteArray& message, Peer& peer) const
{
    QJsonParseError    parse{};
    const QJsonDocument doc = QJsonDocument::fromJson(message, &parse);
    if (parse.error != QJsonParseError::NoError)
        return failure(QJsonValue::Null, k_parseError, parse.errorString());
    const QJsonObject request = doc.object();
    const QString     method  = request.value("method").toString();
    if (!doc.isObject() || method.isEmpty())
        return failure(request.value("id"), k_invalidRequest, QStringLiteral("Not a JSON-RPC request."));
    if (!request.contains("id"))
        return {};   // a notification: notifications/initialized and the like need no answer

    const QJsonValue  id     = request.value("id");
    const QJsonObject params = request.value("params").toObject();

    if (method == QLatin1String("initialize")) {
        const QJsonObject client = params.value("clientInfo").toObject();
        peer.client              = client.value("name").toString();
        peer.version             = client.value("version").toString();
        qInfo("AI assistant: %s %s connected.", qPrintable(client.value("name").toString()),
              qPrintable(client.value("version").toString()));
        return answer(id, {{"protocolVersion", k_protocolVersion},
                           {"capabilities", QJsonObject{{"tools", QJsonObject{}}}},
                           {"serverInfo", QJsonObject{{"name", "Platemaker"},
                                                      {"version", QCoreApplication::applicationVersion()}}},
                           {"instructions", QStringLiteral(
                                "Platemaker is a comic-lettering application open on the author's screen. "
                                "Reading needs nothing. To change anything, first call take_control, make the "
                                "changes (the author watches them drawn), then call release_control. Meanwhile the author cannot use Platemaker, so release it as soon "
                                "as the job is done; the author may stop you at any moment. Every job you finish is "
                                "one step the author can undo.")}});
    }
    if (method == QLatin1String("ping"))
        return answer(id, {});
    if (method == QLatin1String("tools/list")) {
        QJsonArray tools;
        for (const Tool& t : m_tools)
            if (listed(t))
                tools.append(QJsonObject{{"name", t.name}, {"title", t.title}, {"description", t.description},
                                         {"inputSchema", t.inputSchema}});
        return answer(id, {{"tools", tools}});
    }
    if (method == QLatin1String("tools/call")) {
        const Tool* tool = find(params.value("name").toString());
        if (!tool)
            return failure(id, k_invalidParams, QStringLiteral("Unknown tool: %1").arg(params.value("name").toString()));
        if (!listed(*tool))
            return answer(id, text(QStringLiteral("The author lets the assistant read only: %1 was not run.")
                                       .arg(tool->name), true));
        if (tool->kind == Kind::Write) {
            const QString refused = m_writeGate ? m_writeGate(peer) : QStringLiteral("Nothing may change now.");
            if (!refused.isEmpty())
                return answer(id, text(refused, true));
        }
        if (m_observer)
            m_observer(peer, *tool);
        return answer(id, tool->run(params.value("arguments").toObject(), peer));
    }
    return failure(id, k_methodNotFound, QStringLiteral("Method not found: %1").arg(method));
}
