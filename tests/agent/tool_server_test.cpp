#include "../../providers/agent/src/tool_protocol.h"
#include "AcpTestSupport.h"
#include "octet/core/Base64.h"
#include "octet/core/Model.h"
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;

namespace {

constexpr const char* kVersionMessage =
    "The programs of GrooveLM have different versions. Update the GrooveLM app and the plugin.";

/// A plugin, a server and a fake tool that is a script.
struct Rig {
    explicit Rig(const std::string& run) : server(makeAntigravityTool(folder.script(run)), path) {
        problem = server.start();
    }

    ModelAnswer send(const std::string& prompt) { return provider.send(makeRequest(prompt), token); }

    TestFolder folder;
    std::string path = folder / "s/agent.sock";
    ToolServer server;
    AgentProvider provider{path};
    CancelToken token;
    std::string problem;
};

/// A server with a tool that has no process.
struct FakeRig {
    explicit FakeRig(ToolServer::Limits limits = {}) : server(tool, path, limits) {}

    TestFolder folder;
    std::string path = folder / "agent.sock";
    std::shared_ptr<FakeTool> tool = std::make_shared<FakeTool>();
    ToolServer server;
};

int openDescriptors() {
    int count = 0;
    for (int i = 0; i < 1024; ++i)
        count += ::fcntl(i, F_GETFD) >= 0 ? 1 : 0;
    return count;
}

mode_t modeOf(const std::string& path) {
    struct stat info{};
    ::lstat(path.c_str(), &info);
    return info.st_mode & 0777;
}

/// The first entry of the list. Nobody can see if this model hears audio (F5).
ModelChoice defaultOf(const std::string& tool) {
    return {"", "Default of " + tool, true, false, AudioInput::unknown};
}

/// There is only one app that has the server (F11).
bool namesOneApp(const std::string& message) {
    return contains(message, "the GrooveLM app") && !contains(message, "ompanion");
}

const std::string kStatusLine = "{\"protocol\":2,\"request\":\"status\"}\n";

} // namespace

TEST_CASE("The provider has a name and one model before the first refresh") {
    const AgentProvider provider("/tmp/octet-none/agent.sock");
    CHECK(provider.id() == "agent");
    CHECK(provider.name() == "Antigravity");
    CHECK(provider.status() == ConnectionStatus{});
    CHECK(provider.models() == std::vector<ModelChoice>{defaultOf("Antigravity")});
}

TEST_CASE("A request goes from the provider through the server to the tool and back") {
    const Json result = {{"status", "SUCCESS"}, {"structured_output", {{"title", "Bass"}}}};
    Rig rig("cat > $T/input\n" + printResult(result));
    REQUIRE(rig.problem == "");
    CHECK(modeOf(rig.path) == 0600);
    CHECK(modeOf(rig.folder / "s") == 0700);

    rig.provider.refresh(rig.token);
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::connected, {}});
    CHECK(rig.provider.models() == std::vector<ModelChoice>{defaultOf("Antigravity"),
                                                            {"pro-3", "Pro 3 (High)", false},
                                                            {"flash", "Flash", false}});

    ModelRequest request{"System", "A line\nand \xC3\xA4 \xFF", "{}", "pro-3", false};
    const ModelAnswer answer = rig.provider.send(request, rig.token);
    CHECK(answer.error == "");
    CHECK(answer.text == R"({"title":"Bass"})");
    CHECK(answer.model == "pro-3");
    CHECK(contains(rig.folder.read("input"), "and \xC3\xA4 \xEF\xBF\xBD")); // bad UTF-8 is replaced

    const auto snapshot = rig.server.snapshot();
    CHECK(snapshot.running);
    CHECK(snapshot.activeRequests == 0);
    CHECK(snapshot.finishedRequests == 1);

    rig.server.stop();
    CHECK_FALSE(rig.server.snapshot().running);
    CHECK_FALSE(std::filesystem::exists(rig.path));
}

TEST_CASE("The provider shows the problems of the tool") {
    Rig rig("echo 'authentication required' >&2; exit 1");
    rig.provider.refresh(rig.token); // now the first look has ended also
    const ModelAnswer answer = rig.send("Hello");
    CHECK(answer.text == "");
    CHECK(contains(answer.error, "sign in"));
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::notSignedIn, answer.error});
    rig.provider.lookAgain();
    rig.provider.refresh(rig.token); // the script can list its models
    CHECK(rig.provider.status().state == ConnectionState::connected);
}

TEST_CASE("Without a server the provider gives a clear message") {
    const TestFolder folder;
    std::string path = folder / "agent.sock";
    std::string message =
        "No program starts the agent tool now. Open the newest version of the GrooveLM app, select "
        "Antigravity there, then try again.";
    SECTION("there is no file") {}
    SECTION("there is no folder") {
        path = folder / "none/agent.sock";
    }
    SECTION("the server crashed") {
        ::close(listenAt(path));
        CHECK(std::filesystem::exists(path));
    }
    SECTION("the path is too long") {
        path = folder / std::string(200, 'x');
        message = "The path of the agent socket is too long: " + path;
    }
    SECTION("there is no path") {
        path = "";
        message = "GrooveLM does not know the path of the agent socket.";
    }
    AgentProvider provider(path);
    CancelToken token;
    provider.refresh(token);
    CHECK(provider.status() == ConnectionStatus{ConnectionState::error, message});
    const ModelAnswer answer = provider.send(makeRequest("Hello"), token);
    CHECK(answer.text == "");
    CHECK(answer.error == message);
}

TEST_CASE("A host that blocks the connection gives a clear message") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    const int listener = listenAt(path);
    ::chmod(path.c_str(), 0);
    if (::access(path.c_str(), W_OK) == 0)
        SKIP("The administrator can open all files.");
    AgentProvider provider(path);
    CancelToken token;
    provider.refresh(token);
    CHECK(provider.status().state == ConnectionState::error);
    CHECK(contains(provider.status().message, "host blocks the connection"));
    CHECK(contains(provider.status().message, "Enter an API key"));
    CHECK(namesOneApp(provider.status().message));
    ::close(listener);
}

TEST_CASE("The provider understands bad answers of a server") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    std::string line, message;
    SECTION("a different version") {
        line = "{\"protocol\":" + std::string(GENERATE("1", "3")) + ",\"answer\":7}\n";
        message = kVersionMessage;
    }
    SECTION("an error") {
        line = "{\"protocol\":2,\"error\":\"Some reason.\"}\n";
        message = "Some reason.";
    }
    SECTION("no JSON") {
        line = "hello\n";
        message = "cannot read the answer of the server for the agent tool. Update the GrooveLM app and the "
                  "plugin.";
    }
    SECTION("wrong types") {
        line = "{\"protocol\":2,\"tool\":[],\"answer\":[1]}\n";
        message = "cannot read";
    }
    SECTION("nothing") {
        message = "closed the connection";
    }
    SECTION("only a part") {
        line = "{\"protocol\":2,";
        message = "closed the connection";
    }
    SECTION("too much") {
        line = std::string(5'000'000, ' ');
        message = "too long";
    }
    const FakeServer server(path, [&](RawConnection& client) { client.write(line); });
    AgentProvider provider(path);
    CancelToken token;
    CHECK(contains(provider.send(makeRequest("Hello"), token).error, message));
    CHECK(provider.status().state == ConnectionState::error);
    CHECK(contains(provider.status().message, message));
}

TEST_CASE("A server that does not answer cannot block the provider") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    const FakeServer server(path, [](RawConnection& client) { client.readLine(); });
    CancelToken token;
    SECTION("the time ends") {
        AgentProvider::Limits limits;
        limits.run = std::chrono::milliseconds(20);
        AgentProvider provider(path, limits);
        const std::string error = provider.send(makeRequest("Hello"), token).error;
        CHECK(contains(error, "does not answer"));
        CHECK(namesOneApp(error));
        CHECK(provider.status().state == ConnectionState::error);
    }
    SECTION("the user cancels") {
        AgentProvider provider(path);
        std::thread thread([&] { token.cancel(); });
        CHECK(provider.send(makeRequest("Hello"), token).error == "The request was cancelled.");
        CHECK(provider.status() == ConnectionStatus{});
        thread.join();
        // The cancel can be earlier than the connection, and the fake server waits for one.
        RawConnection(path).write("\n");
    }
}

TEST_CASE("A cancel in the plugin stops the tool and its child") {
    const std::string child = "(trap '' TERM; echo child >&9; read line < $T/never) &\n";
    Rig rig("exec 9> $T/alive\n" + child + "wait");
    Fifo alive(rig.folder, "alive");
    const Fifo never(rig.folder, "never");
    ModelAnswer answer;
    std::thread thread([&] { answer = rig.send("Hello"); });
    CHECK(alive.readLine() == "child");
    CHECK(rig.server.snapshot().activeRequests == 1);
    rig.token.cancel();
    thread.join();
    CHECK(answer.error == "The request was cancelled.");
    CHECK(alive.waitForEnd());
}

TEST_CASE("stop() during a run stops the tool and its child") {
    const std::string child = "(trap '' TERM; echo child >&9; read line < $T/never) &\n";
    Rig rig("exec 9> $T/alive\n" + child + "wait");
    Fifo alive(rig.folder, "alive");
    const Fifo never(rig.folder, "never");
    ModelAnswer answer;
    std::thread thread([&] { answer = rig.send("Hello"); });
    CHECK(alive.readLine() == "child");
    rig.server.stop();
    CHECK(alive.waitForEnd());
    thread.join();
    CHECK(contains(answer.error, "closed the connection"));
    CHECK(namesOneApp(answer.error));
    CHECK(rig.provider.status().state == ConnectionState::error);
    const std::string error = rig.send("Again").error;
    CHECK(contains(error, "No program starts the agent tool"));
    CHECK(namesOneApp(error));
}

TEST_CASE("After the app quits during a request, the next request works when the app is open again") { // F11
    FakeRig rig;
    rig.tool->closeRuns();
    REQUIRE(rig.server.start() == "");
    AgentProvider plugin(rig.path);
    ModelAnswer answer;
    std::thread thread([&] {
        CancelToken token;
        answer = plugin.send(makeRequest("first"), token);
    });
    CHECK(rig.tool->waitForRuns(1));
    rig.server.stop();
    thread.join();
    CHECK(answer.text == "");
    CHECK(contains(answer.error, "closed the connection"));
    rig.tool->openRuns();
    REQUIRE(rig.server.start() == "");
    CancelToken token;
    CHECK(plugin.send(makeRequest("next"), token).text == "next");
    CHECK(plugin.status().state == ConnectionState::connected);
}

TEST_CASE("Requests run at the same time") {
    // Each script waits until all of them run.
    const std::string wait = "read line < $T/gate$(cat | tr -dc 0-9)\n";
    Rig rig("exec 9> $T/alive\necho started >&9\n" + wait + printText("fine"));
    Fifo alive(rig.folder, "alive");
    constexpr int count = 6;
    std::vector<ModelAnswer> answers(count);
    std::vector<std::thread> threads;
    for (int i = 0; i < count; ++i)
        ::mkfifo((rig.folder / ("gate" + std::to_string(i))).c_str(), 0600);
    for (int i = 0; i < count; ++i)
        threads.emplace_back([&, i] {
            CancelToken token;
            answers[static_cast<std::size_t>(i)] = rig.provider.send(makeRequest(std::to_string(i)), token);
        });
    int started = 0;
    while (started < count && alive.readLine() == "started")
        ++started;
    CHECK(started == count);
    for (int i = 0; i < count; ++i)
        std::ofstream(rig.folder / ("gate" + std::to_string(i))) << "go\n";
    for (std::thread& thread : threads)
        thread.join();
    for (const ModelAnswer& answer : answers)
        CHECK(answer.text == "fine");
    CHECK(rig.server.snapshot().finishedRequests == count);
}

TEST_CASE("The server works on two requests for each track at the same time, and refuses one more") { // F12
    constexpr int count = 2 * kMaxTracks;
    FakeRig rig;
    rig.tool->closeRuns();
    REQUIRE(rig.server.start() == "");
    AgentProvider provider(rig.path);
    std::vector<ModelAnswer> answers(count);
    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < answers.size(); ++i)
        threads.emplace_back([&, i] {
            CancelToken token;
            answers[i] = provider.send(makeRequest(std::to_string(i)), token);
        });
    CHECK(rig.tool->waitForRuns(count));
    CancelToken token;
    CHECK(contains(provider.send(makeRequest("more"), token).error, "already works on 32 requests"));
    CHECK(provider.status().state == ConnectionState::connected); // the tool has no problem
    CHECK(rig.server.snapshot().activeRequests == count);
    rig.tool->openRuns();
    for (std::thread& thread : threads)
        thread.join();
    for (std::size_t i = 0; i < answers.size(); ++i)
        CHECK(answers[i].text == std::to_string(i));
    CHECK(provider.send(makeRequest("later"), token).text == "later");
}

TEST_CASE("A closed connection cancels only its own request") {
    FakeRig rig;
    rig.tool->closeRuns();
    REQUIRE(rig.server.start() == "");
    const std::string line = "{\"protocol\":2,\"request\":\"run\",\"prompt\":\"x\"}\n";
    RawConnection first(rig.path), second(rig.path);
    first.write(line);
    second.write(line + "more bytes that the server ignores");
    CHECK(rig.tool->waitForRuns(2));
    first.close();
    CHECK(rig.tool->waitForCancels(1));
    rig.tool->openRuns();
    CHECK(second.readJson()["answer"]["text"] == "x");
}

TEST_CASE("The server answers bad requests with a reason") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    const auto errorFor = [&](const std::string& bytes) {
        RawConnection client(rig.path);
        client.write(bytes);
        return client.readJson().value("error", "none");
    };
    const std::string unreadable = "The server for the agent tool received a request that it cannot read.";
    CHECK(errorFor("{\"protocol\":1,\"request\":\"run\"}\n") == kVersionMessage);
    CHECK(errorFor("{\"protocol\":3,\"request\":\"run\"}\n") == kVersionMessage);
    CHECK(errorFor("{\"protocol\":0}\n") == kVersionMessage);
    CHECK(errorFor("\n") == unreadable);
    CHECK(errorFor("GET / HTTP/1.1\n") == unreadable);
    CHECK(errorFor("[1]\n") == unreadable);
    CHECK(errorFor("{\"protocol\":\"2\"}\n") == unreadable);
    CHECK(errorFor("{\"protocol\":2,\"request\":\"other\"}\n") == unreadable);
    CHECK(errorFor("{\"protocol\":2,\"request\":\"run\",\"prompt\":5}\n") == unreadable);
    CHECK(errorFor(std::string("\xFF\0\x01\n", 4)) == unreadable);
    CHECK(errorFor(std::string(400'000, '[') + "\n") == unreadable);
    CHECK(errorFor(std::string(5'300'000, 'x')) == "The request is too long for the agent tool.");
    CHECK(errorFor(kStatusLine) == "none");
}

TEST_CASE("A status request tells the tool, its state and its models") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    RawConnection client(rig.path);
    client.write(kStatusLine);
    const Json reply = client.readJson();
    CHECK(reply["protocol"] == 2);
    CHECK(reply["tool"] == Json{{"name", "Fake"},
                                {"installed", true},
                                {"state", "connected"},
                                {"message", ""},
                                {"models",
                                 {{{"id", "one"}, {"name", "One"}, {"audio", "none"}},
                                  {{"id", "hears"}, {"name", "Hears"}, {"audio", "supported"}}}}});
}

TEST_CASE("The provider uses the name that the server tells") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    AgentProvider provider(rig.path);
    CancelToken token;
    provider.refresh(token);
    CHECK(provider.name() == "Fake");
    CHECK(provider.models() ==
          std::vector<ModelChoice>{defaultOf("Fake"),
                                   {"one", "One", false},
                                   {"hears", "Hears", false, false, AudioInput::supported}});
}

TEST_CASE("A client that sends nothing blocks neither the other clients nor stop()") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    std::vector<RawConnection> silent;
    for (int i = 0; i < 8; ++i)
        silent.emplace_back(rig.path);
    silent.front().write("{\"protocol\":2,");
    RawConnection client(rig.path);
    client.write(kStatusLine);
    CHECK(client.readJson().contains("tool"));
    rig.server.stop();
    CHECK(silent.front().readLine() == "");
    CHECK(silent.back().readLine() == "");
}

TEST_CASE("The server closes a connection that sends no complete request in time") {
    ToolServer::Limits limits;
    limits.transfer = std::chrono::milliseconds(20);
    FakeRig rig(limits);
    REQUIRE(rig.server.start() == "");
    RawConnection silent(rig.path), slow(rig.path);
    slow.write("{\"protocol\":2,");
    CHECK(silent.readLine() == "");
    CHECK(slow.readLine() == "");
}

TEST_CASE("The server limits the number of connections") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    std::vector<RawConnection> silent;
    for (int i = 0; i < 128; ++i)
        silent.emplace_back(rig.path);
    RawConnection client(rig.path);
    CHECK(contains(client.readLine(), "too many connections"));
}

TEST_CASE("Requests and answers that are too long give an error") {
    FakeRig rig;
    rig.tool->prefix = std::string(5'000'000, 'x');
    REQUIRE(rig.server.start() == "");
    AgentProvider provider(rig.path);
    CancelToken token;
    CHECK(contains(provider.send(makeRequest("Hello"), token).error, "The answer of Fake is too long"));
    CHECK(provider.status().state == ConnectionState::connected);
    const ModelRequest request = makeRequest(std::string(600'000, 'x'));
    CHECK(contains(provider.send(request, token).error, "request is too long"));
    CHECK(provider.status().state == ConnectionState::connected);
}

TEST_CASE("An exception in the tool becomes an error") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    AgentProvider provider(rig.path);
    CancelToken token;
    CHECK(provider.send(makeRequest("throw"), token).error == "Fake had an error: broken");
    CHECK(provider.send(makeRequest("next"), token).text == "next");
}

TEST_CASE("A refresh waits for a look that starts after it") {
    FakeRig rig;
    rig.tool->closeLooks();
    REQUIRE(rig.server.start() == ""); // starts the first look
    CHECK(rig.tool->waitForLooks(1));
    AgentProvider provider(rig.path);
    CancelToken token;
    std::thread thread([&] { provider.refresh(token); });
    SECTION("the look ends") {
        rig.tool->openLooks();
        thread.join();
        CHECK(rig.tool->waitForLooks(2));
        CHECK(provider.name() == "Fake");
    }
    SECTION("the user cancels") {
        token.cancel();
        thread.join();
        CHECK(provider.name() == "Antigravity");
    }
    SECTION("the server stops") {
        rig.server.stop();
        thread.join();
        CHECK(rig.tool->waitForCancels(1));
        CHECK(provider.status().state == ConnectionState::error);
    }
}

TEST_CASE("Only the first refresh and a check of the user start the tool") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    CHECK(rig.tool->waitForLooks(1));
    AgentProvider provider(rig.path);
    CancelToken token;
    provider.refresh(token); // it can also wait for the first look of the server and then for its own
    CHECK(provider.status().state == ConnectionState::connected);
    CHECK(rig.tool->looks() == 2);
    CHECK(rig.tool->checks == 0);
    for (int i = 0; i < 5; ++i)
        provider.refresh(token);
    CHECK(rig.tool->looks() == 2);
    provider.lookAgain();
    CHECK(rig.tool->looks() == 2);
    provider.refresh(token);
    CHECK(rig.tool->looks() == 3);
    CHECK(rig.tool->checks == 1);
    provider.refresh(token);
    CHECK(rig.tool->looks() == 3);
}

TEST_CASE("A refresh without a server does not lose the check of the user") {
    FakeRig rig;
    AgentProvider provider(rig.path);
    CancelToken token;
    provider.lookAgain();
    provider.refresh(token);
    CHECK(provider.status().state == ConnectionState::error);
    REQUIRE(rig.server.start() == "");
    provider.refresh(token);
    CHECK(rig.tool->checks == 1);

    // A new server knows nothing about the tool, so the provider waits for a look again.
    rig.server.stop();
    provider.refresh(token);
    CHECK(provider.status().state == ConnectionState::error);
    REQUIRE(rig.server.start() == "");
    const int looks = rig.tool->looks();
    provider.refresh(token);
    CHECK(rig.tool->looks() > looks);
    CHECK(rig.tool->checks == 1);
}

TEST_CASE("A provider that can start a server needs no other program") {
    FakeRig rig;
    int starts = 0;
    AgentProvider provider(rig.path, [&]() -> AgentProvider::ServerStart {
        ++starts;
        const bool wasRunning = rig.server.snapshot().running;
        std::string problem = rig.server.start();
        return {!wasRunning && problem.empty(), problem};
    });
    CancelToken token;
    SECTION("the first question is a look") {
        provider.refresh(token);
        CHECK(provider.status().state == ConnectionState::connected);
        CHECK(rig.tool->looks() >= 1);
    }
    SECTION("the first question is a request") {
        CHECK(provider.send(makeRequest("Hello"), token).text == "Hello");
    }
    CHECK(starts == 1);
}

TEST_CASE("A provider that takes over from a server looks at the tool again") {
    FakeRig rig;
    auto other = std::make_unique<ToolServer>(rig.tool, rig.path);
    REQUIRE(other->start() == "");
    AgentProvider provider(rig.path,
                           [&]() -> AgentProvider::ServerStart { return {rig.server.start().empty(), {}}; });
    CancelToken token;
    provider.refresh(token);
    CHECK(provider.status().state == ConnectionState::connected);
    CHECK_FALSE(rig.server.snapshot().running);
    other.reset();
    const int looks = rig.tool->looks();
    provider.refresh(token);
    CHECK(rig.server.snapshot().running);
    CHECK(provider.status().state == ConnectionState::connected);
    CHECK(rig.tool->looks() > looks);
}

TEST_CASE("If a program cannot start its server, the user sees the reason") {
    const TestFolder folder;
    const bool isException = GENERATE(false, true);
    AgentProvider provider(folder / "agent.sock", [&]() -> AgentProvider::ServerStart {
        if (isException)
            throw std::runtime_error("Some reason");
        return {false, "Some reason."};
    });
    CancelToken token;
    provider.refresh(token);
    CHECK(provider.status().state == ConnectionState::error);
    CHECK(contains(provider.status().message, "Some reason."));
    CHECK(contains(provider.send(makeRequest("Hello"), token).error, "Some reason."));
}

TEST_CASE("The reason of a server that cannot start is also there if a different file has the name") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    std::ofstream(path) << "a different file";
    ToolServer server(std::make_shared<FakeTool>(), path);
    AgentProvider provider(path, [&]() -> AgentProvider::ServerStart { return {false, server.start()}; });
    CancelToken token;
    provider.refresh(token);
    CHECK(contains(provider.status().message, "a different file has this name"));
}

TEST_CASE("The first look of a new server is good enough for the first question") {
    FakeRig rig;
    AgentProvider provider(rig.path, [&]() -> AgentProvider::ServerStart {
        return {rig.server.start().empty() && rig.tool->looks() == 0, {}};
    });
    CancelToken token;
    provider.refresh(token);
    CHECK(provider.status().state == ConnectionState::connected);
    CHECK(rig.tool->looks() <= 2); // 2 only if the first look ended before the question
}

TEST_CASE("The limit of the tool stays in the plugin until the user wants a check (M8)") {
    Rig rig("echo 'quota exceeded' >&2; exit 1");
    rig.provider.refresh(rig.token);
    rig.send("Hello");
    CHECK(rig.provider.status().state == ConnectionState::rateLimited);
    rig.provider.refresh(rig.token);
    CHECK(rig.provider.status().state == ConnectionState::rateLimited);
    AgentProvider other(rig.path); // for example in a different host. Its first refresh starts a look
    other.refresh(rig.token);
    CHECK(other.status().state == ConnectionState::rateLimited);
    other.lookAgain();
    other.refresh(rig.token);
    CHECK(other.status().state == ConnectionState::connected);
    rig.provider.refresh(rig.token);
    CHECK(rig.provider.status().state == ConnectionState::connected);
}

TEST_CASE("The server looks at the tool again if the last look is old") {
    ToolServer::Limits limits;
    limits.lookAge = std::chrono::milliseconds(0);
    FakeRig rig(limits);
    REQUIRE(rig.server.start() == "");
    AgentProvider provider(rig.path);
    CancelToken token;
    provider.refresh(token);
    const int looks = rig.tool->looks();
    rig.tool->closeLooks();
    provider.refresh(token); // does not wait for the look
    CHECK(provider.status().state == ConnectionState::connected);
    CHECK(rig.tool->waitForLooks(looks + 1));
    provider.refresh(token); // the look continues, so there is no second one
    provider.refresh(token);
    rig.tool->openLooks();
    CHECK(rig.tool->looks() == looks + 1);
}

TEST_CASE("A status request can ask for a new look") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    CHECK(rig.tool->waitForLooks(1));
    RawConnection client(rig.path);
    client.write("{\"protocol\":2,\"request\":\"status\",\"look\":true}\n");
    CHECK(client.readJson().contains("tool"));
    CHECK(rig.tool->waitForLooks(2));
}

TEST_CASE("A second server does not disturb the first one") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    CHECK(rig.server.start() == ""); // it already runs
    {
        ToolServer second(rig.tool, rig.path);
        CHECK(contains(second.start(), "already runs"));
        CHECK_FALSE(second.snapshot().running);
    }
    AgentProvider provider(rig.path);
    CancelToken token;
    CHECK(provider.send(makeRequest("Hello"), token).text == "Hello");
    rig.server.stop();
    ToolServer next(rig.tool, rig.path);
    CHECK(next.start() == "");
    CHECK(provider.send(makeRequest("Hello"), token).text == "Hello");
}

TEST_CASE("A live socket without a lock is also a second server") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    const int listener = listenAt(path);
    ToolServer server(std::make_shared<FakeTool>(), path);
    CHECK(contains(server.start(), "already runs"));
    CHECK(std::filesystem::exists(path));
    ::close(listener);
    CHECK(server.start() == ""); // now it is an old file
}

TEST_CASE("Only one of many servers starts") {
    const TestFolder folder;
    const std::string path = folder / "new/agent.sock";
    const auto tool = std::make_shared<FakeTool>();
    std::vector<std::unique_ptr<ToolServer>> servers;
    for (int i = 0; i < 8; ++i)
        servers.push_back(std::make_unique<ToolServer>(tool, path));
    std::atomic<int> started{0};
    std::vector<std::thread> threads;
    for (const auto& server : servers)
        threads.emplace_back([&started, &server] { started += server->start().empty() ? 1 : 0; });
    for (std::thread& thread : threads)
        thread.join();
    CHECK(started == 1);
}

TEST_CASE("The server does not remove a file that is not a socket") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    std::ofstream(path) << "text of the user";
    ToolServer server(std::make_shared<FakeTool>(), path);
    CHECK(contains(server.start(), "a different file has this name"));
    server.stop();
    CHECK(folder.read("agent.sock") == "text of the user");
}

TEST_CASE("The server tells why it cannot start") {
    const TestFolder folder;
    ToolServer longPath(std::make_shared<FakeTool>(), folder / std::string(150, 'x'));
    CHECK(contains(longPath.start(), "too long"));
    std::ofstream(folder / "file") << "x";
    ToolServer noFolder(std::make_shared<FakeTool>(), folder / "file/agent.sock");
    CHECK(contains(noFolder.start(), "cannot make the folder"));
}

TEST_CASE("The server can start again, and it keeps no descriptors") {
    const int before = openDescriptors();
    {
        Rig rig(printText("fine"));
        for (int i = 0; i < 3; ++i) {
            CHECK(rig.send("Hello").text == "fine");
            rig.server.stop();
            rig.server.stop();
            CHECK(rig.server.start() == "");
        }
    }
    CHECK(openDescriptors() == before);
}

// --- the audio of a request (F5) ---

namespace {

/// The reason of the server for this clip, as a different program would send it.
std::string errorForClip(const std::string& path, const Json& clip) {
    RawConnection client(path);
    const Json request{
        {"protocol", 2}, {"request", "run"}, {"prompt", "x"}, {"model", "hears"}, {"clip", clip}};
    client.write(request.dump() + "\n");
    return client.readJson().value("error", "none");
}

} // namespace

TEST_CASE("A clip of 30 seconds goes to the tool without a change (F5)") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    AgentProvider provider(rig.path);
    CancelToken token;
    provider.refresh(token);
    const ModelRequest request = requestWithClip("hears", 2'646'044);
    const ModelAnswer answer = provider.send(request, token);
    CHECK(answer.text == "PROMPT");
    CHECK(answer.usedAudio);
    const ModelRequest received = rig.tool->lastRequest();
    REQUIRE(received.clip != nullptr);
    CHECK((received.clip->wav == request.clip->wav)); // with brackets, so that a failure does not print it
    CHECK(received.system == "SYSTEM");
    CHECK(received.schema == request.schema);
}

TEST_CASE("The clip goes to the server only if the model can perhaps hear it (F5)") {
    const auto [model, sends] = GENERATE(
        table<std::string, bool>({{"", true}, {"hears", true}, {"one", false}, {"not-in-the-list", false}}));
    CAPTURE(model);
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    AgentProvider provider(rig.path);
    CancelToken token;
    provider.refresh(token);
    const ModelAnswer answer = provider.send(requestWithClip(model), token);
    CHECK(answer.text == "PROMPT");
    CHECK(answer.usedAudio == sends);
    CHECK((rig.tool->lastRequest().clip != nullptr) == sends);
}

TEST_CASE("The largest text and the largest clip fit together, and nothing above (F5)") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    AgentProvider provider(rig.path);
    CancelToken token;
    provider.refresh(token);
    ModelRequest request = requestWithClip("hears", agent::kMaxClipBytes);
    request.prompt = std::string(500'000, 'x');
    CHECK(provider.send(request, token).error == "");
    SECTION("the text") {
        request.prompt = std::string(600'000, 'x');
    }
    SECTION("the clip") {
        request.clip = makeClip(agent::kMaxClipBytes + 1);
    }
    CHECK(provider.send(request, token).error == "The request is too long for the agent tool.");
    CHECK(provider.status().state == ConnectionState::connected);
}

TEST_CASE("The server refuses a clip that is too large or not a WAV file (F5)") {
    FakeRig rig;
    REQUIRE(rig.server.start() == "");
    const std::string unreadable = "The server for the agent tool received a request that it cannot read.";
    const std::string good = encodeBase64(clipBytes());
    CHECK(errorForClip(rig.path, good) == "none");
    CHECK(errorForClip(rig.path, nullptr) == "none");
    CHECK(rig.tool->waitForRuns(2));
    CHECK(errorForClip(rig.path, 5) == unreadable);
    CHECK(errorForClip(rig.path, "") == unreadable);
    CHECK(errorForClip(rig.path, good.substr(1)) == unreadable);
    CHECK(errorForClip(rig.path, good + "\n") == unreadable);
    CHECK(errorForClip(rig.path, " " + good) == unreadable);
    CHECK(errorForClip(rig.path, encodeBase64("RIFF")) == unreadable);
    CHECK(errorForClip(rig.path, encodeBase64("RIFX" + std::string(100, 'x'))) == unreadable);
    CHECK(errorForClip(rig.path, encodeBase64(clipBytes(agent::kMaxClipBytes + 1))) ==
          "The request is too long for the agent tool.");
    RawConnection client(rig.path); // a long text cannot use the space of the clip
    client.write("{\"protocol\":2,\"request\":\"run\",\"prompt\":\"" + std::string(600'000, 'x') + "\"}\n");
    CHECK(client.readJson().value("error", "none") == "The request is too long for the agent tool.");
    CHECK(rig.server.snapshot().finishedRequests == 2); // the tool got only the two good requests
}

TEST_CASE("The server of the version 1 and a clip give the message about the versions (F5)") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    // It closes the connection in the middle of the clip, because its limit is 512 KB.
    const int listener = listenAt(path);
    std::thread server([&] {
        RawConnection client(::accept(listener, nullptr, nullptr));
        client.readBytes(512 * 1024 + 1);
        client.write("{\"protocol\":1,\"error\":\"The request is too long for the agent tool.\"}\n");
    });
    AgentProvider provider(path);
    CancelToken token;
    const ModelAnswer answer = provider.send(requestWithClip("", 2'646'044), token);
    server.join();
    ::close(listener);
    CHECK(answer.error == kVersionMessage);
    CHECK_FALSE(answer.usedAudio);
    CHECK(provider.status() == ConnectionStatus{ConnectionState::error, kVersionMessage});
}

TEST_CASE("The provider reads the audio ability of the models (F5)") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    const FakeServer server(path, [&](RawConnection& client) {
        client.write(R"({"protocol":2,"tool":{"state":"connected","models":[{"id":"a","audio":"supported"},)"
                     R"({"id":"b","audio":"unknown"},{"id":"c","audio":"none"},{"id":"d"},)"
                     R"({"id":"e","audio":"other"},{"id":"f","audio":true}]}})"
                     "\n");
    });
    AgentProvider provider(path);
    CancelToken token;
    provider.refresh(token);
    std::vector<AudioInput> found;
    for (const ModelChoice& model : provider.models())
        found.push_back(model.audio);
    using enum AudioInput;
    CHECK(found == std::vector<AudioInput>{unknown, supported, unknown, none, none, none, none});
}

TEST_CASE("The time to read a message is linear, and its depth has a limit (F5)") {
    // The reader before needed quadratic time for a list of objects: 1.7 seconds for 120 KB.
    std::string objects = "[";
    while (objects.size() < 5'000'000)
        objects += "{},";
    const auto start = std::chrono::steady_clock::now();
    const auto list = agent::parseJson(objects + "0]");
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(20));
    REQUIRE(list);
    CHECK(list->size() == 1'666'668); // the objects and the zero

    const std::string deep = std::string(1'000'000, '[') + std::string(1'000'000, ']');
    auto value = agent::parseJson(deep);
    REQUIRE(value);
    int depth = 0;
    for (const Json* level = &*value; !level->empty(); level = &level->front())
        ++depth;
    CHECK(depth == 64);
    CHECK_FALSE(agent::parseJson(std::string(5'000'000, '[')));
    CHECK_FALSE(agent::parseJson("[1e999]"));
}

TEST_CASE("The complete way of a clip: plugin, server, tool and back (F5)") {
    const TestFolder folder;
    const std::string path = folder / "agent.sock";
    ToolServer server(makeAntigravityTool(acpTool(folder)), path);
    REQUIRE(server.start() == "");
    AgentProvider provider(path);
    CancelToken token;
    provider.refresh(token);
    CHECK(provider.models() ==
          std::vector<ModelChoice>{defaultOf("Antigravity"),
                                   {"gemini-4-neon", "Neon", false, false, AudioInput::supported},
                                   {"gemini-4-orchestrator", "Orchestra", false, false, AudioInput::none},
                                   {"claude-5", "Claude", false, false, AudioInput::none}});
    const ModelRequest request = requestWithClip("gemini-4-neon", 2'646'044);
    const ModelAnswer answer = provider.send(request, token);
    CHECK(answer.error == "");
    CHECK(answer.text == R"({"title":"Bass"})");
    CHECK(answer.usedAudio);
    CHECK((folder.read("data") == encodeBase64(request.clip->wav)));
}
