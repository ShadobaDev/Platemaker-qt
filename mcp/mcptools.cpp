#include "mcptools.hpp"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSet>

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

QJsonObject McpTools::image(const QByteArray& png, const QString& said)
{
    QJsonArray content{QJsonObject{{"type", "image"}, {"data", QString::fromLatin1(png.toBase64())}, {"mimeType", "image/png"}}};
    if (!said.isEmpty())
        content.append(QJsonObject{{"type", "text"}, {"text", said}});
    return {{"content", content}};
}

QString McpTools::declare(const QByteArray& manifest)
{
    static const QHash<QString, Kind> kinds{{"read", Kind::Read}, {"write", Kind::Write}, {"control", Kind::Control}};
    QJsonParseError    parse{};
    const QJsonObject  root = QJsonDocument::fromJson(manifest, &parse).object();
    if (parse.error != QJsonParseError::NoError)
        return QStringLiteral("Not JSON: %1.").arg(parse.errorString());
    std::vector<Tool> tools;
    QSet<QString>     names;
    for (const QJsonValue& v : root.value("tools").toArray()) {
        const QJsonObject o = v.toObject();
        Tool t{o.value("name").toString(), o.value("title").toString(), o.value("description").toString(),
               o.value("inputSchema").toObject(), kinds.value(o.value("kind").toString(), Kind::Read), o.value("staged").toBool(false), {}};
        if (t.name.isEmpty() || t.title.isEmpty() || t.description.isEmpty() || !o.value("inputSchema").isObject()
            || !kinds.contains(o.value("kind").toString()))
            return QStringLiteral("Tool %1 lacks a name, title, description, inputSchema or kind (read, write, control).")
                .arg(tools.size() + 1);
        if (names.contains(t.name))
            return QStringLiteral("Tool %1 is declared twice.").arg(t.name);
        names.insert(t.name);
        tools.push_back(std::move(t));
    }
    if (tools.empty())
        return QStringLiteral("No tools.");
    m_instructions = root.value("instructions").toString();
    m_tools        = std::move(tools);
    return {};
}

void McpTools::bind(const QString& name, Run run)
{
    for (Tool& t : m_tools)
        if (t.name == name) {
            t.run = std::move(run);
            return;
        }
    m_unknown << name;
}

QStringList McpTools::mismatches() const
{
    QStringList wrong;
    for (const Tool& t : m_tools)
        if (!t.run)
            wrong << QStringLiteral("%1 is declared but does nothing.").arg(t.name);
    for (const QString& name : m_unknown)
        wrong << QStringLiteral("%1 does something but is not declared.").arg(name);
    return wrong;
}

const McpTools::Tool* McpTools::find(const QString& name) const
{
    for (const Tool& t : m_tools)
        if (t.name == name && t.run)
            return &t;
    return nullptr;
}

bool McpTools::changes(const QByteArray& message) const
{
    const QJsonObject request = QJsonDocument::fromJson(message).object();
    if (request.value("method").toString() != QLatin1String("tools/call"))
        return false;
    const Tool* tool = find(request.value("params").toObject().value("name").toString());
    return tool && tool->kind == Kind::Write;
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
                           {"instructions", m_instructions}});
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
        if (tool->staged && !m_stage)
            return answer(id, text(QStringLiteral("%1 works only in a Platemaker started for it, on a copy of a workspace.")
                                       .arg(tool->name), true));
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
        const bool asks = tool->kind == Kind::Write && m_problems;
        if (asks)
            m_problems();
        const QJsonObject result  = tool->run(params.value("arguments").toObject(), peer);
        const QString     problem = asks ? m_problems() : QString();
        if (problem.isEmpty())
            return answer(id, result);
        const QString said = result.value("content").toArray().first().toObject().value("text").toString();
        return answer(id, text(said + QLatin1Char('\n') + problem, true));
    }
    return failure(id, k_methodNotFound, QStringLiteral("Method not found: %1").arg(method));
}
