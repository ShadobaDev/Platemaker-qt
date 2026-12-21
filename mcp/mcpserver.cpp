#include "mcpserver.hpp"

#include <QSettings>

#include <memory>
#include <utility>

namespace {
constexpr char k_enabledKey[]  = "assistant/enabled";
constexpr char k_readOnlyKey[] = "assistant/readOnly";
} // namespace

McpSettings McpSettings::load()
{
    const QSettings s;
    return {s.value(k_enabledKey, false).toBool(), s.value(k_readOnlyKey, false).toBool()};
}

void McpSettings::save() const
{
    QSettings s;
    s.setValue(k_enabledKey, enabled);
    s.setValue(k_readOnlyKey, readOnly);
}

QString McpServer::socketName()
{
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
    connect(connection, &LocalPipe::Connection::closed, connection, &QObject::deleteLater);
    connect(connection, &LocalPipe::Connection::received, this, [this, connection, pending](const QByteArray& bytes) {
        pending->append(bytes);
        for (const QByteArray& line : LocalPipe::takeLines(*pending)) {
            const QByteArray reply = m_tools.handle(line);
            if (!reply.isEmpty())
                connection->write(reply + '\n');
        }
    });
}
