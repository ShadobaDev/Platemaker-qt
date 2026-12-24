/**
 * \file test_mcp.cpp
 * \brief The AI assistant's way in: the protocol (mcptools.hpp), the local socket (localpipe.hpp, mcpserver.hpp)
 *        and the bridge an MCP client starts (mcpbridge.hpp); and how a tool lays part of a look over an object's
 *        (assistant.hpp).
 */

#include "assistant.hpp"
#include "composition.hpp"
#include "mcpbridge.hpp"
#include "mcpserver.hpp"
#include "mcptools.hpp"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <gtest/gtest.h>

#include <atomic>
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

//! Answers @p message as from the peer numbered @p peerId.
QByteArray ask(const McpTools& tools, const QByteArray& message, int peerId = 1)
{
    McpTools::Peer peer{peerId, {}};
    return tools.handle(message, peer);
}

QJsonObject called(const McpTools& tools, const QString& name, int peerId = 1)
{
    return parsed(ask(tools, request("tools/call", {{"name", name}}), peerId)).value("result").toObject();
}

//! A manifest of three tools, one of each kind.
constexpr char k_threeTools[] = R"({"instructions": "Be kind.", "tools": [
    {"name": "look", "title": "looked", "kind": "read", "description": "Reads.", "inputSchema": {"type": "object"}},
    {"name": "change", "title": "changed", "kind": "write", "description": "Writes.", "inputSchema": {"type": "object"}},
    {"name": "take", "title": "took", "kind": "control", "description": "Takes control.", "inputSchema": {"type": "object"}}]})";

McpTools withThreeTools()
{
    McpTools tools;
    EXPECT_TRUE(tools.declare(k_threeTools).isEmpty());
    tools.bind("look", [](const QJsonObject& a, const McpTools::Peer&) { return McpTools::text("seen " + a.value("what").toString()); });
    tools.bind("change", [](const QJsonObject&, const McpTools::Peer&) { return McpTools::text("changed"); });
    tools.bind("take", [](const QJsonObject&, const McpTools::Peer&) { return McpTools::text("taken"); });
    return tools;
}

QStringList listed(const McpTools& tools)
{
    QStringList names;
    for (const QJsonValue& t : parsed(ask(tools, request("tools/list"))).value("result").toObject().value("tools").toArray())
        names << t.toObject().value("name").toString();
    return names;
}

} // namespace

TEST(McpTools, InitializeSaysWhoAndWhichRevisionAndLearnsWhoAsks)
{
    McpTools::Peer    peer{1, {}};
    const QJsonObject answer = parsed(McpTools{}.handle(
        request("initialize", {{"protocolVersion", "2025-06-18"}, {"clientInfo", QJsonObject{{"name", "claude-code"}}}}, 7),
        peer));
    EXPECT_EQ(answer.value("id").toInt(), 7);
    const QJsonObject result = answer.value("result").toObject();
    EXPECT_EQ(result.value("protocolVersion").toString(), QLatin1String(McpTools::k_protocolVersion));
    EXPECT_EQ(result.value("serverInfo").toObject().value("name").toString(), "Platemaker");
    EXPECT_TRUE(result.value("capabilities").toObject().contains("tools"));
    EXPECT_EQ(peer.client, "claude-code");
}

TEST(McpTools, TheManifestIsWhatTheAssistantIsTold)
{
    QFile file(QStringLiteral(PLATEMAKER_MCP_MANIFEST));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    McpTools tools;
    EXPECT_EQ(tools.declare(file.readAll()), QString()) << "mcp/tools.json, as the application reads it";

    McpTools::Peer peer{1, {}};
    EXPECT_EQ(parsed(withThreeTools().handle(request("initialize"), peer)).value("result").toObject()
                  .value("instructions").toString(), "Be kind.");
}

TEST(McpTools, AToolDeclaredAndAToolBoundMustMatch)
{
    McpTools tools;
    ASSERT_TRUE(tools.declare(k_threeTools).isEmpty());
    tools.bind("look", [](const QJsonObject&, const McpTools::Peer&) { return McpTools::text("seen"); });
    tools.bind("ghost", [](const QJsonObject&, const McpTools::Peer&) { return McpTools::text("boo"); });
    EXPECT_EQ(tools.mismatches(), (QStringList{"change is declared but does nothing.", "take is declared but does nothing.",
                                               "ghost does something but is not declared."}));
    EXPECT_EQ(listed(tools), QStringList{"look"}) << "a tool with no work is not offered";
    EXPECT_EQ(parsed(ask(tools, request("tools/call", {{"name", "change"}}))).value("error").toObject().value("code").toInt(),
              -32602);

    EXPECT_FALSE(McpTools().declare(R"({"tools": [{"name": "x", "title": "x", "kind": "maybe", "description": "x",
                                       "inputSchema": {}}]})").isEmpty()) << "an unknown kind";
    const QByteArray twice = R"({"tools": [{"name": "x", "title": "x", "kind": "read", "description": "x", "inputSchema": {}},
                                           {"name": "x", "title": "x", "kind": "read", "description": "x", "inputSchema": {}}]})";
    EXPECT_EQ(McpTools().declare(twice), "Tool x is declared twice.");
}

TEST(Assistant, PartOfAStyleIsMergedAndWhatDidNotTakeIsNamed)
{
    const QJsonObject before = toJson(BalloonStyle{});
    const QJsonObject part   = QJsonDocument::fromJson(R"({"line": {"strokeWidth": 7, "width": 4}})").object();
    const QJsonObject after  = toJson(balloonStyleFromJson(Assistant::merged(before, part)));

    EXPECT_EQ(after.value("line").toObject().value("strokeWidth").toInt(), 7);
    EXPECT_EQ(after.value("fill"), before.value("fill")) << "what is not given stays";
    EXPECT_EQ(Assistant::untaken(part, after, "style"), QStringList{"style.line.width"}) << "no such key";
}

TEST(Assistant, AnObjectsPartsAndIdsSurviveBeingToldAndWrittenBack)
{
    Composition c = withBalloon(textObject(QSize(200, 80)), BalloonLook{});
    ASSERT_FALSE(c.words.isEmpty());
    c.balloon->tails.append(BalloonTail{ElementId::mint(), bodyOf(c)->id, Tail{}, {}});

    QJsonObject       told    = Assistant::withIdsAsText(toJson(c)).toObject();
    const QJsonObject balloon = told.value("balloon").toObject();
    EXPECT_EQ(balloon.value("bodies").toArray().first().toObject().value("id").toString(), bodyOf(c)->id.toHex());
    EXPECT_EQ(told.value("words").toArray().first().toObject().value("seat").toString(), c.words.first().seat.toHex());
    EXPECT_EQ(compositionFromJson(told), c) << "the ids in text are the ids";

    // A bigger body alone, a fraction in its size: the words and the tail stay.
    QJsonObject body = balloon.value("bodies").toArray().first().toObject();
    body.insert("size", QJsonArray{300.6, 150.2});
    const QJsonObject part{{"balloon", QJsonObject{{"bodies", QJsonArray{body}}}}};
    Composition       bigger = c;
    bodyOf(bigger)->size     = QSize(301, 150);
    EXPECT_EQ(compositionFromJson(Assistant::withParts(toJson(c), part)), bigger);

    const QJsonObject noTail{{"balloon", QJsonObject{{"tails", QJsonArray{}}}}};
    const Composition bare = compositionFromJson(Assistant::withParts(toJson(c), noTail));
    EXPECT_TRUE(bare.balloon->tails.isEmpty()) << "a part given empty goes";
    EXPECT_EQ(bare.words, c.words);
}

TEST(McpTools, ANotificationIsNotAnswered)
{
    EXPECT_TRUE(ask(McpTools{}, R"({"jsonrpc":"2.0","method":"notifications/initialized"})").isEmpty());
}

TEST(McpTools, WhatIsNotARequestIsAnError)
{
    const McpTools tools;
    EXPECT_EQ(parsed(ask(tools, "{not json")).value("error").toObject().value("code").toInt(), -32700);
    EXPECT_EQ(parsed(ask(tools, request("resources/list"))).value("error").toObject().value("code").toInt(), -32601);
    EXPECT_EQ(parsed(ask(tools, request("tools/call", {{"name", "nothing"}}))).value("error").toObject().value("code").toInt(),
              -32602);
    EXPECT_TRUE(parsed(ask(tools, request("ping"))).contains("result"));
}

TEST(McpTools, AToolRunsOnItsArguments)
{
    const QJsonObject result = parsed(ask(withThreeTools(),
        request("tools/call", {{"name", "look"}, {"arguments", QJsonObject{{"what", "zażółć"}}}}))).value("result").toObject();
    EXPECT_FALSE(result.value("isError").toBool());
    EXPECT_EQ(result.value("content").toArray().first().toObject().value("text").toString(), QStringLiteral("seen zażółć"));
}

TEST(McpTools, ReadOnlyHidesAndRefusesAllButReading)
{
    McpTools tools = withThreeTools();
    tools.setWriteGate([](const McpTools::Peer&) { return QString(); });
    EXPECT_EQ(listed(tools), (QStringList{"look", "change", "take"}));

    tools.setReadOnly(true);
    EXPECT_EQ(listed(tools), QStringList{"look"});
    EXPECT_TRUE(called(tools, "change").value("isError").toBool());
    EXPECT_TRUE(called(tools, "take").value("isError").toBool());
}

TEST(McpTools, AToolOfAStageIsOfferedAndRunOnlyThere)
{
    McpTools tools;
    ASSERT_TRUE(tools.declare(R"({"tools": [{"name": "press", "title": "pressed", "kind": "control", "staged": true,
        "description": "Presses.", "inputSchema": {"type": "object"}}]})").isEmpty());
    tools.bind("press", [](const QJsonObject&, const McpTools::Peer&) { return McpTools::text("pressed"); });
    EXPECT_TRUE(listed(tools).isEmpty());
    EXPECT_TRUE(called(tools, "press").value("isError").toBool()) << "nor when asked for by name";
    tools.setStage(true);
    EXPECT_EQ(listed(tools), QStringList{"press"});
    EXPECT_FALSE(called(tools, "press").value("isError").toBool());
}

TEST(McpTools, AWriteRunsOnlyWhereTheGateLetsIt)
{
    McpTools tools = withThreeTools();
    EXPECT_TRUE(called(tools, "change").value("isError").toBool()) << "without a gate, nothing may write";

    QStringList ran;
    tools.setObserver([&](const McpTools::Peer& p, const McpTools::Tool& t) { ran << QStringLiteral("%1:%2").arg(p.id).arg(t.title); });
    tools.setWriteGate([](const McpTools::Peer& p) { return p.id == 1 ? QString() : QStringLiteral("not you"); });
    EXPECT_FALSE(called(tools, "change", 1).value("isError").toBool());
    const QJsonObject refused = called(tools, "change", 2);
    EXPECT_TRUE(refused.value("isError").toBool());
    EXPECT_EQ(refused.value("content").toArray().first().toObject().value("text").toString(), "not you");
    EXPECT_FALSE(called(tools, "take", 2).value("isError").toBool()) << "control is not a write: the gate is not asked";
    EXPECT_EQ(ran, (QStringList{"1:changed", "2:took"})) << "told of what runs, not of what is refused";

    QStringList problems{QStringLiteral("left from before"), QStringLiteral("not written")};
    tools.setProblems([&] { return problems.isEmpty() ? QString() : problems.takeFirst(); });
    const QJsonObject failed = called(tools, "change", 1);
    EXPECT_TRUE(failed.value("isError").toBool()) << "what went wrong beside the tool makes its answer an error";
    EXPECT_TRUE(failed.value("content").toArray().first().toObject().value("text").toString().endsWith("\nnot written"));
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

TEST(McpServer, ChangesWaitThePaceBetweenThemAndReadingDoesNot)
{
    //! The pace set, and how early a timer may fire on a busy machine.
    constexpr int k_paceMs        = 300;
    constexpr int k_timerSlackMs  = 30;
    const QString name = testSocketName();
    McpServer     server(nullptr, name);
    server.tools() = withThreeTools();
    server.tools().setWriteGate([](const McpTools::Peer&) { return QString(); });
    McpSettings settings{true, false};
    settings.paceMs = k_paceMs;
    server.apply(settings);
    ASSERT_TRUE(server.isListening());

    LocalPipe::Client client;
    ASSERT_TRUE(client.connect(name, k_waitMs));
    QElapsedTimer      clock;
    QHash<int, qint64> arrived;   // id → ms after the requests were sent
    std::mutex         lock;
    std::thread        reader([&] {
        QByteArray pending;
        for (QByteArray b = client.read(); !b.isEmpty(); b = client.read()) {
            pending.append(b);
            for (qsizetype end = pending.indexOf('\n'); end >= 0; end = pending.indexOf('\n')) {
                const std::lock_guard l(lock);
                arrived.insert(parsed(pending.left(end)).value("id").toInt(), clock.elapsed());
                pending.remove(0, end + 1);
            }
        }
    });
    const auto count = [&] {
        const std::lock_guard l(lock);
        return arrived.size();
    };

    // Sent at once: two changes, then a reading, answered in that order.
    clock.start();
    ASSERT_TRUE(client.write(request("tools/call", {{"name", "change"}}, 1) + '\n'
                             + request("tools/call", {{"name", "change"}}, 2) + '\n'
                             + request("tools/call", {{"name", "look"}}, 3) + '\n'));
    ASSERT_TRUE(until([&] { return count() == 3; }));
    {
        const std::lock_guard l(lock);
        EXPECT_LT(arrived[1], k_paceMs) << "the first change waits for no change before it";
        EXPECT_GE(arrived[2] - arrived[1], k_paceMs - k_timerSlackMs) << "the second waits the pace";
        EXPECT_GE(arrived[3], arrived[2]) << "answered in order";
        EXPECT_LT(arrived[3] - arrived[2], k_paceMs) << "a reading does not wait";
    }

    server.apply({false, false});
    reader.join();
    client.close();
}

TEST(LocalPipe, TheListenerKnowsWhichProcessConnected)
{
    LocalPipe::Listener    listener;
    QString                error;
    LocalPipe::Connection* accepted = nullptr;
    const QString          name     = testSocketName();
    ASSERT_TRUE(listener.listen(name, error)) << error.toStdString();
    QObject::connect(&listener, &LocalPipe::Listener::accepted, [&](LocalPipe::Connection* c) { accepted = c; });

    LocalPipe::Client client;
    ASSERT_TRUE(client.connect(name, k_waitMs));
    ASSERT_TRUE(until([&] { return accepted != nullptr; }));
    EXPECT_EQ(accepted->peerProcess(), QCoreApplication::applicationPid()) << "the client is this test";
    client.close();
}

TEST(LocalPipe, AClientInterruptedBeforeItReadsDoesNotWait)
{
    LocalPipe::Listener listener;
    QString             error;
    const QString       name = testSocketName();
    ASSERT_TRUE(listener.listen(name, error)) << error.toStdString();
    LocalPipe::Client client;
    ASSERT_TRUE(client.connect(name, k_waitMs));
    // The bridge's way out when its input ends: the reader may not have begun its read yet, and must not then
    // wait for an answer for ever.
    client.interrupt();
    EXPECT_TRUE(client.read().isEmpty());
    client.close();
}

#ifdef Q_OS_UNIX
TEST(LocalPipe, ANameTooLongForASocketIsRefusedNotCut)
{
    constexpr int       k_longerThanAnAddress = 200;   // a socket's address holds 108 bytes, or 104 on macOS
    const QString       name(k_longerThanAnAddress, QLatin1Char('n'));
    LocalPipe::Listener listener;
    QString             error;
    EXPECT_FALSE(listener.listen(name, error));
    EXPECT_FALSE(error.isEmpty());
    LocalPipe::Client client;
    EXPECT_FALSE(client.connect(name, k_waitMs));
}
#endif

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

TEST(McpBridge, AnswersForTheApplicationItCannotReachAndIsGone)
{
    QByteArrayList   lines;
    std::atomic<int> gone{0};
    McpBridge        bridge([&](const QByteArray& line) { lines << line; }, [&] { ++gone; }, testSocketName());

    bridge.forward(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
    EXPECT_TRUE(lines.isEmpty()) << "a notification is not answered, not even with an error";
    bridge.forward(request("ping", {}, 1));
    ASSERT_EQ(lines.size(), 1);
    EXPECT_EQ(parsed(lines.first()).value("error").toObject().value("message").toString(),
              QLatin1String(McpBridge::k_unreachable));
    EXPECT_GE(gone.load(), 1);
}

TEST(McpBridge, ForwardsWhileTheApplicationListensAndIsGoneWhenItStops)
{
    const QString    name = testSocketName();
    McpServer        server(nullptr, name);
    server.apply({true, false});
    QByteArrayList   lines;
    std::mutex       lock;
    std::atomic<int> gone{0};
    const auto       got = [&] {
        const std::lock_guard l(lock);
        return lines;
    };
    McpBridge bridge(
        [&](const QByteArray& line) {
            const std::lock_guard l(lock);
            lines << line;
        },
        [&] { ++gone; }, name);

    bridge.forward(request("ping", {}, 2));
    ASSERT_TRUE(until([&] { return got().size() == 1; }));
    EXPECT_EQ(parsed(got().last()).value("id").toInt(), 2);
    EXPECT_TRUE(parsed(got().last()).contains("result"));
    EXPECT_EQ(gone.load(), 0);

    server.apply({false, false});   // the author turns access off, or closes Platemaker: the bridge goes too
    EXPECT_TRUE(until([&] { return gone.load() > 0; }));
}
