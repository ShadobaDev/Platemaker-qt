/**
 * \file test_mcp.cpp
 * \brief The AI assistant's way in: the protocol (mcptools.hpp), the local socket (localpipe.hpp, mcpserver.hpp)
 *        and the bridge an MCP client starts (mcpbridge.hpp).
 */

#include "mcpbridge.hpp"
#include "mcpserver.hpp"
#include "mcptools.hpp"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <gtest/gtest.h>

#include <functional>
#include <mutex>
#include <thread>

namespace {

//! How long a test waits for the other end of a socket.
constexpr int k_waitMs = 5000;

QJsonObject parsed(const QByteArray& line)
{
    return QJsonDocument::fromJson(line).object();
}

QByteArray request(const QString& method, const QJsonObject& params = {}, int id = 1)
{
    return QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}})
        .toJson(QJsonDocument::Compact);
}

//! Runs the event loop until @p done, or the wait is over; answers @p done().
bool until(const std::function<bool()>& done)
{
    const QDeadlineTimer deadline(k_waitMs);
    while (!done() && !deadline.hasExpired())
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return done();
}

//! A name no running Platemaker listens under.
QString testSocketName()
{
    return QStringLiteral("platemaker-assistant-test-") + QUuid::createUuid().toString(QUuid::Id128);
}

McpTools withTwoTools()
{
    McpTools tools;
    tools.add({"look", "Reads.", QJsonObject{{"type", "object"}}, false,
               [](const QJsonObject& a) { return McpTools::text("seen " + a.value("what").toString()); }});
    tools.add({"change", "Writes.", QJsonObject{{"type", "object"}}, true,
               [](const QJsonObject&) { return McpTools::text("changed"); }});
    return tools;
}

QStringList listed(const McpTools& tools)
{
    QStringList names;
    for (const QJsonValue& t : parsed(tools.handle(request("tools/list"))).value("result").toObject().value("tools").toArray())
        names << t.toObject().value("name").toString();
    return names;
}

} // namespace

TEST(McpTools, InitializeSaysWhoAndWhichRevision)
{
    const QJsonObject answer = parsed(McpTools{}.handle(request(
        "initialize", {{"protocolVersion", "2025-06-18"}, {"clientInfo", QJsonObject{{"name", "test"}}}}, 7)));
    EXPECT_EQ(answer.value("id").toInt(), 7);
    const QJsonObject result = answer.value("result").toObject();
    EXPECT_EQ(result.value("protocolVersion").toString(), QLatin1String(McpTools::k_protocolVersion));
    EXPECT_EQ(result.value("serverInfo").toObject().value("name").toString(), "Platemaker");
    EXPECT_TRUE(result.value("capabilities").toObject().contains("tools"));
}

TEST(McpTools, ANotificationIsNotAnswered)
{
    EXPECT_TRUE(McpTools{}.handle(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").isEmpty());
}

TEST(McpTools, WhatIsNotARequestIsAnError)
{
    const McpTools tools;
    EXPECT_EQ(parsed(tools.handle("{not json")).value("error").toObject().value("code").toInt(), -32700);
    EXPECT_EQ(parsed(tools.handle(request("resources/list"))).value("error").toObject().value("code").toInt(), -32601);
    EXPECT_EQ(parsed(tools.handle(request("tools/call", {{"name", "nothing"}}))).value("error").toObject().value("code").toInt(),
              -32602);
    EXPECT_TRUE(parsed(tools.handle(request("ping"))).contains("result"));
}

TEST(McpTools, AToolRunsOnItsArguments)
{
    const QJsonObject result = parsed(withTwoTools().handle(
        request("tools/call", {{"name", "look"}, {"arguments", QJsonObject{{"what", "zażółć"}}}}))).value("result").toObject();
    EXPECT_FALSE(result.value("isError").toBool());
    EXPECT_EQ(result.value("content").toArray().first().toObject().value("text").toString(), QStringLiteral("seen zażółć"));
}

TEST(McpTools, ReadOnlyHidesAndRefusesWhatWrites)
{
    McpTools tools = withTwoTools();
    EXPECT_EQ(listed(tools), (QStringList{"look", "change"}));

    tools.setReadOnly(true);
    EXPECT_EQ(listed(tools), QStringList{"look"});
    const QJsonObject refused =
        parsed(tools.handle(request("tools/call", {{"name", "change"}}))).value("result").toObject();
    EXPECT_TRUE(refused.value("isError").toBool());
}

TEST(McpServer, AnswersALineSentInPiecesOverTheLocalSocket)
{
    const QString name = testSocketName();
    McpServer     server(nullptr, name);
    server.apply({true, false});
    ASSERT_TRUE(server.isListening());

    LocalPipe::Client client;
    ASSERT_TRUE(client.connect(name, k_waitMs));
    QByteArray  received;
    std::mutex  lock;
    std::thread reader([&] {
        for (QByteArray b = client.read(); !b.isEmpty(); b = client.read()) {
            const std::lock_guard l(lock);
            received.append(b);
        }
    });
    const auto got = [&] {
        const std::lock_guard l(lock);
        return received;
    };

    const QByteArray line = request("ping", {}, 3) + '\n';
    ASSERT_TRUE(client.write(line.left(5)));
    QCoreApplication::processEvents();
    ASSERT_TRUE(client.write(line.mid(5)));
    ASSERT_TRUE(until([&] { return got().endsWith('\n'); }));
    EXPECT_EQ(parsed(got().trimmed()).value("id").toInt(), 3);

    server.apply({false, false});   // turned off: the client is cut off, its read returns
    EXPECT_FALSE(server.isListening());
    reader.join();
    client.close();
}

TEST(McpServer, ASecondListenerUnderTheSameNameIsRefused)
{
    const QString name = testSocketName();
    McpServer     first(nullptr, name);
    McpServer     second(nullptr, name);
    first.apply({true, false});
    second.apply({true, false});
    EXPECT_TRUE(first.isListening());
    EXPECT_FALSE(second.isListening());
}

TEST(McpBridge, ForwardsWhileTheApplicationListensAndAnswersForItWhileNot)
{
    const QString name = testSocketName();
    QByteArrayList lines;
    std::mutex     lock;
    const auto     got = [&] {
        const std::lock_guard l(lock);
        return lines;
    };
    McpBridge bridge(
        [&](const QByteArray& line) {
            const std::lock_guard l(lock);
            lines << line;
        },
        name);

    bridge.forward(request("ping", {}, 1));
    bridge.forward(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
    ASSERT_EQ(got().size(), 1);   // the notification is not answered, not even with an error
    EXPECT_EQ(parsed(got().first()).value("error").toObject().value("message").toString(),
              QLatin1String(McpBridge::k_unreachable));

    McpServer server(nullptr, name);   // the author turns access on: the same bridge now gets through
    server.apply({true, false});
    bridge.forward(request("ping", {}, 2));
    ASSERT_TRUE(until([&] { return got().size() == 2; }));
    EXPECT_EQ(parsed(got().last()).value("id").toInt(), 2);
    EXPECT_TRUE(parsed(got().last()).contains("result"));

    server.apply({false, false});   // and off again: the bridge answers for it once more
    EXPECT_TRUE(until([&] {
        bridge.forward(request("ping", {}, 3));
        return got().size() >= 3 && parsed(got().last()).contains("error");
    }));
}
