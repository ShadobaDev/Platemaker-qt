#include "mcpbridge.hpp"
#include "mcpserver.hpp"

#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>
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

McpBridge::McpBridge(Out out, QString name)
    : m_out(std::move(out)), m_name(std::move(name))
{
}

McpBridge::~McpBridge()
{
    if (m_client)
        m_client->interrupt();
    for (std::thread& reader : m_readers)
        reader.join();
}

void McpBridge::write(const QByteArray& line)
{
    const std::lock_guard lock(m_outLock);
    m_out(line);
}

void McpBridge::read(const std::shared_ptr<LocalPipe::Client>& client)
{
    QByteArray pending;
    for (QByteArray bytes = client->read(); !bytes.isEmpty(); bytes = client->read()) {
        pending.append(bytes);
        for (const QByteArray& line : LocalPipe::takeLines(pending))
            write(line);
    }
    client->close();   // the application is gone: the next forward() connects again
}

void McpBridge::forward(const QByteArray& line)
{
    if (!m_client || !m_client->isOpen()) {
        auto client = std::make_shared<LocalPipe::Client>();
        if (client->connect(m_name, k_connectMs)) {
            m_client = client;
            m_readers.emplace_back([this, client] { read(client); });
        }
    }
    if (m_client && m_client->write(line + '\n'))
        return;

    const QJsonObject request = QJsonDocument::fromJson(line).object();
    if (request.contains("id"))   // a notification gets no answer, not even an error
        write(QJsonDocument(QJsonObject{{"jsonrpc", "2.0"},
                                        {"id", request.value("id")},
                                        {"error", QJsonObject{{"code", k_serverError}, {"message", k_unreachable}}}})
                  .toJson(QJsonDocument::Compact));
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
