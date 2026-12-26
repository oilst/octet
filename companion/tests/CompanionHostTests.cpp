// The server and the texts of the companion app, with fake tools and a socket in a new folder (M2).
#include "CompanionHost.h"
#include "CompanionText.h"
#include "octet/agent/AgentProvider.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <unistd.h>

using namespace octet;

namespace {

namespace fs = std::filesystem;

/// The path is short, because the path of a socket has 103 characters at most.
class Folder {
public:
    Folder() {
        std::array<char, 32> name{"/tmp/octet-XXXXXX"};
        if (::mkdtemp(name.data()) == nullptr)
            throw std::runtime_error("mkdtemp failed");
        path_ = name.data();
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    ~Folder() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    std::string operator/(const std::string& name) const { return path_ + "/" + name; }

    /// A fake `agy` with this code for `agy models`, `agy --version` and a request.
    std::string tool(const std::string& models, const std::string& version, const std::string& run) const {
        const std::string path = *this / "agy";
        std::ofstream(path) << "#!/bin/sh\ncase \"$1\" in\nmodels) " << models << ";;\n--version) " << version
                            << ";;\n*) " << run << ";;\nesac\n";
        fs::permissions(path, fs::perms::owner_all);
        return path;
    }

private:
    std::string path_;
};

template <typename Condition> bool waitUntil(Condition condition) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!condition()) {
        if (std::chrono::steady_clock::now() > end)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}

/// Checks as the button does, and waits for the result.
CompanionState check(CompanionHost& host) {
    host.check();
    REQUIRE(waitUntil([&] { return !host.state().isChecking; }));
    return host.state();
}

const StatusLine& line(const CompanionText& text, const std::string& label) {
    for (const StatusLine& candidate : text.lines)
        if (candidate.label == label)
            return candidate;
    throw std::runtime_error("There is no line " + label);
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("The host starts the server and finds the tool with its version") {
    const Folder folder;
    CompanionHost host(folder / "s",
                       folder.tool("echo 'pro-3 Pro 3'", "echo 'agy v1.5.2-beta, build 7'", "exit 1"));
    CHECK(describe(host.state()).summary == "Starts");
    const CompanionText text = describe(check(host));
    CHECK(text.summary == "Ready");
    CHECK(text.notice.empty());
    CHECK(line(text, "Antigravity").value == "Version 1.5.2-beta");
    CHECK(line(text, "Sign-in").value == "Signed in");
    CHECK(line(text, "Requests").value == "0 active, 0 finished");
}

TEST_CASE("The user can install the tool and sign in while the app runs") {
    const Folder folder;
    CompanionHost host(folder / "s", folder / "agy");
    CompanionText text = describe(check(host));
    CHECK(line(text, "Antigravity").value == "Not found");
    CHECK(text.summary == "Antigravity is not installed");
    CHECK(contains(text.notice, "Install Antigravity"));

    folder.tool("echo 'authentication required' >&2; exit 1", "echo 1.0", "exit 1");
    text = describe(check(host));
    CHECK(line(text, "Antigravity").value == "Version 1.0");
    CHECK(line(text, "Sign-in").value == "Not signed in");
    CHECK(contains(text.notice, "Open Terminal, start agy one time and sign in."));

    folder.tool("echo 'pro-3 Pro 3'", "echo 1.0", "exit 1");
    CHECK(describe(check(host)).summary == "Ready");
}

TEST_CASE("A limit and a problem of the tool show its message") {
    const Folder folder;
    CompanionHost host(folder / "s", folder.tool("echo 'quota exceeded' >&2; exit 1", "exit 1", "exit 1"));
    CompanionText text = describe(check(host));
    CHECK(line(text, "Antigravity").value == "Installed"); // it does not tell a version
    CHECK(text.tone == Tone::warning);
    CHECK(contains(text.notice, "quota exceeded"));

    folder.tool("echo 'strange failure' >&2; exit 1", "exit 1", "exit 1");
    text = describe(check(host));
    CHECK(text.summary == "Antigravity has a problem");
    CHECK(contains(text.notice, "strange failure"));
}

TEST_CASE("If the server cannot start, the app shows the reason and can try again") {
    const Folder folder;
    std::ofstream(folder / "s") << "a different file";
    CompanionHost host(folder / "s", folder.tool("echo 'pro-3 Pro 3'", "echo 1.0", "exit 1"));
    const CompanionText text = describe(check(host));
    CHECK(text.summary == "The server does not run");
    CHECK(contains(text.notice, "a different file has this name"));
    CHECK(line(text, "Server").tone == Tone::bad);

    fs::remove(folder / "s");
    CHECK(describe(check(host)).summary == "Ready");
}

TEST_CASE("While the standalone app has the server, the companion has no problem and can take over later") {
    const Folder folder;
    const std::string tool = folder.tool("echo 'pro-3 Pro 3'", "echo 1.0", "exit 1");
    CompanionServer standalone(makeAntigravityTool(tool), folder / "s");
    REQUIRE(standalone.start().empty());
    CompanionHost host(folder / "s", tool);
    CHECK(check(host).isServedElsewhere);
    const CompanionText text = describe(host.state());
    CHECK(text.summary == "The GrooveLM app is open");
    CHECK(text.tone == Tone::good);
    CHECK(line(text, "Server").value == "Runs in the GrooveLM app");

    standalone.stop();
    CHECK_FALSE(check(host).isServedElsewhere);
    CHECK(describe(host.state()).summary == "Ready");
}

TEST_CASE("A stop cancels a request and a slow check at once") {
    const Folder folder;
    CompanionHost host(folder / "s", folder.tool("echo 'pro-3 Pro 3'", "echo 1.0", "sleep 60"));
    check(host);
    std::string error;
    std::thread plugin([&] {
        AgentProvider provider(folder / "s");
        CancelToken token;
        error = provider.send({"system", "prompt", "", "", false}, token).error;
    });
    CHECK(waitUntil([&] { return host.state().server.activeRequests == 1; }));
    CHECK(describe(host.state()).summary == "Works on 1 request");
    folder.tool("sleep 60", "sleep 60", "sleep 60");
    host.check();
    const auto start = std::chrono::steady_clock::now();
    host.stop();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    plugin.join();
    CHECK_FALSE(error.empty());
    CHECK_FALSE(host.state().server.running);
    CHECK_FALSE(fs::exists(folder / "s"));
}
