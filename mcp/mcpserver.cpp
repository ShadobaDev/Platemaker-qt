#include "mcpserver.hpp"

#include <QSettings>

#include <memory>
#include <utility>

namespace {
constexpr char k_enabledKey[]  = "assistant/enabled";
constexpr char k_readOnlyKey[] = "assistant/readOnly";
constexpr char k_markKey[]     = "assistant/markSeconds";
constexpr char k_anywhereKey[] = "assistant/writeAnywhere";
} // namespace

McpSettings McpSettings::load()
{
    const QSettings s;
    return {s.value(k_enabledKey, false).toBool(), s.value(k_readOnlyKey, false).toBool(),
            s.value(k_markKey, k_defaultMarkSeconds).toInt(), s.value(k_anywhereKey, false).toBool()};
}

void McpSettings::save() const
{
    QSettings s;
    s.setValue(k_enabledKey, enabled);
    s.setValue(k_readOnlyKey, readOnly);
    s.setValue(k_markKey, markSeconds);
    s.setValue(k_anywhereKey, writeAnywhere);
}

QString McpServer::socketName()
{
    // Another name for a second instance beside the author's (a test of a fresh build); the bridge reads it too.
    if (const QString asked = qEnvironmentVariable(k_socketVariable); !asked.isEmpty())
        return asked;
    QString user = qEnvironmentVariable("USERNAME");   // Windows
    if (user.isEmpty())
        user = qEnvironmentVariable("USER");
    return QStringLiteral("platemaker-assistant-") + user;
}

McpServer::McpServer(QObject* parent, QString name)
    : QObject(parent), m_name(std::move(name))
{
}

void McpServer::apply(const McpSettings& settings)
{
    m_tools.setReadOnly(settings.readOnly);
    if (settings.enabled != isListening())
        settings.enabled ? listen() : stop();
    emit changed();
}

void McpServer::stop()
{
    delete m_listener;   // its connections are its children: they go with it
    m_listener = nullptr;
}

void McpServer::listen()
{
    auto*   listener = new LocalPipe::Listener(this);
    QString error;
    if (!listener->listen(m_name, error)) {
        qWarning("AI assistant: cannot listen on %s: %s", qPrintable(m_name), qPrintable(error));
        delete listener;
        return;
    }
    m_listener = listener;
    connect(listener, &LocalPipe::Listener::accepted, this, &McpServer::serve);
}

void McpServer::serve(LocalPipe::Connection* connection)
{
    auto pending = std::make_shared<QByteArray>();   // a line may arrive in pieces
    auto peer    = std::make_shared<McpTools::Peer>();
    peer->id      = ++m_lastPeer;
    peer->process = connection->peerProcess();   // the bridge: what the connection itself tells
    // Gone however it goes: the client left, or access was turned off and took its connections along.
    connect(connection, &QObject::destroyed, this, [this, id = peer->id] { emit peerGone(id); });
    connect(connection, &LocalPipe::Connection::closed, connection, &QObject::deleteLater);
    connect(connection, &LocalPipe::Connection::received, this, [this, connection, pending, peer](const QByteArray& bytes) {
        pending->append(bytes);
        for (const QByteArray& line : LocalPipe::takeLines(*pending)) {
            const QByteArray reply = m_tools.handle(line, *peer);
            if (!reply.isEmpty())
                connection->write(reply + '\n');
        }
    });
}
