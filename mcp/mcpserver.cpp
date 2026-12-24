#include "mcpserver.hpp"

#include <QPointer>
#include <QSettings>
#include <QTimer>

#include <functional>

#include <memory>
#include <utility>

namespace {
constexpr char k_enabledKey[]  = "assistant/enabled";
constexpr char k_readOnlyKey[] = "assistant/readOnly";
constexpr char k_markKey[]     = "assistant/markSeconds";
constexpr char k_anywhereKey[] = "assistant/writeAnywhere";
constexpr char k_paceKey[]     = "assistant/paceMs";
} // namespace

McpSettings McpSettings::load()
{
    const QSettings s;
    return {s.value(k_enabledKey, stage()).toBool(), s.value(k_readOnlyKey, false).toBool(),
            s.value(k_markKey, stage() ? 0 : k_defaultMarkSeconds).toInt(), s.value(k_anywhereKey, false).toBool(),
            s.value(k_paceKey, 0).toInt()};
}

void McpSettings::save() const
{
    QSettings s;
    s.setValue(k_enabledKey, enabled);
    s.setValue(k_readOnlyKey, readOnly);
    s.setValue(k_markKey, markSeconds);
    s.setValue(k_anywhereKey, writeAnywhere);
    s.setValue(k_paceKey, paceMs);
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
    m_tools.setStage(McpSettings::stage());
    m_paceMs = settings.paceMs;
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
    // Its lines in order, one at a time: a change waits until McpSettings::paceMs has passed since the last one ended,
    // on a timer, so the window keeps drawing (and HALT works) meanwhile.
    auto queue = std::make_shared<QList<QByteArray>>();
    auto next  = std::make_shared<std::function<void()>>();
    *next      = [this, connection = QPointer(connection), queue, peer, next] {
        while (connection && !queue->isEmpty()) {
            const QByteArray line = queue->first();
            const qint64     wait = m_tools.changes(line) && m_paceMs > 0 && m_sinceWrite.isValid()
                                        ? m_paceMs - m_sinceWrite.elapsed()
                                        : 0;
            if (wait > 0) {
                QTimer::singleShot(wait, this, [next] {
                    if (*next)
                        (*next)();
                });
                return;
            }
            queue->removeFirst();
            const QByteArray reply = m_tools.handle(line, *peer);
            if (m_tools.changes(line))
                m_sinceWrite.start();
            if (!reply.isEmpty() && connection)
                connection->write(reply + '\n');
        }
    };
    connect(connection, &QObject::destroyed, this, [next] { *next = {}; });   // it holds itself: let it go
    connect(connection, &LocalPipe::Connection::received, this, [pending, queue, next](const QByteArray& bytes) {
        pending->append(bytes);
        const bool idle = queue->isEmpty();   // else one is waiting on its timer, which goes on from there
        *queue += LocalPipe::takeLines(*pending);
        if (idle)
            (*next)();
    });
}
