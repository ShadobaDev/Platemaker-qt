#include "mcpbridge.hpp"
#include "mcpserver.hpp"

#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
//! JSON-RPC 2.0's first implementation-defined server error.
constexpr int k_serverError = -32000;
} // namespace

McpBridge::McpBridge(Out out, std::function<void()> gone, QString name)
    : m_out(std::move(out)), m_gone(std::move(gone)), m_name(std::move(name))
{
}

McpBridge::~McpBridge()
{
    if (m_client)
        m_client->interrupt();
    if (m_reader.joinable())
        m_reader.join();
}

void McpBridge::write(const QByteArray& line)
{
    const std::lock_guard lock(m_outLock);
    m_out(line);
}

void McpBridge::read()
{
    QByteArray pending;
    for (QByteArray bytes = m_client->read(); !bytes.isEmpty(); bytes = m_client->read()) {
        pending.append(bytes);
        for (const QByteArray& line : LocalPipe::takeLines(pending))
            write(line);
    }
    m_client->close();
    gone();   // the application closed, or access was turned off
}

void McpBridge::forward(const QByteArray& line)
{
    if (!m_client) {
        m_client = std::make_unique<LocalPipe::Client>();
        if (!m_client->connect(m_name, k_connectMs))
            return unreachable(line);
        m_reader = std::thread([this] { read(); });
    }
    if (!m_client->write(line + '\n'))
        unreachable(line);
}

void McpBridge::unreachable(const QByteArray& line)
{
    const QJsonObject request = QJsonDocument::fromJson(line).object();
    if (request.contains("id"))   // a notification gets no answer, not even an error
        write(QJsonDocument(QJsonObject{{"jsonrpc", "2.0"},
                                        {"id", request.value("id")},
                                        {"error", QJsonObject{{"code", k_serverError}, {"message", k_unreachable}}}})
                  .toJson(QJsonDocument::Compact));
    gone();
}

void McpBridge::gone()
{
    const std::lock_guard lock(m_outLock);   // never in the middle of a line being written
    m_gone();
}

int runMcpBridge()
{
#ifdef _WIN32
    // Lines as sent: the client splits on '\n', and the C runtime's text mode would write "\r\n".
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    McpBridge   bridge(
        [](const QByteArray& line) {
            std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
            std::fputc('\n', stdout);
            std::fflush(stdout);
        },
        [] {
            // Out at once, from whichever thread found it out: the other may be blocked reading stdin.
            std::fflush(stdout);
            std::_Exit(0);
        },
        McpServer::socketName());
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty())
            bridge.forward(QByteArray::fromStdString(line));
    }
    return 0;
}
