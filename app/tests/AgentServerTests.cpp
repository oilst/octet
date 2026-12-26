// The server for the agent tool in the standalone app, with a fake tool and a socket in a new folder (M2).
#include "ShellTestSupport.h"
#include "standalone/AgentServer.h"
#include "standalone/StopSignals.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <unistd.h>

using namespace octet;
using namespace octet::test;

namespace {

namespace fs = std::filesystem;

/// A fake `agy`. The path is short, because the path of a socket has 103 characters at most.
class ToolFolder {
public:
    /// `models` is the shell code of `agy models`.
    explicit ToolFolder(const std::string& models = "echo 'pro-3 Pro 3'") {
        std::array<char, 32> name{"/tmp/octet-XXXXXX"};
        if (::mkdtemp(name.data()) == nullptr)
            throw std::runtime_error("mkdtemp failed");
        path_ = name.data();
        std::ofstream(tool())
            << "#!/bin/sh\ncase \"$1\" in\nmodels) " << models << ";;\n*) sleep 60;;\nesac\n";
        fs::permissions(tool(), fs::perms::owner_all);
    }
    ToolFolder(const ToolFolder&) = delete;
    ToolFolder& operator=(const ToolFolder&) = delete;
    ~ToolFolder() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    std::string tool() const { return path_ + "/agy"; }
    std::string socket() const { return path_ + "/s"; }
    std::string path() const { return path_; }

private:
    std::string path_;
};

/// The folder for the temporary folders of the server, instead of the one of the user.
class OwnTemporaryFolder {
public:
    explicit OwnTemporaryFolder(const ToolFolder& folder) : path_(folder.path() + "/tmp") {
        if (const char* before = std::getenv("TMPDIR"))
            before_ = before;
        fs::create_directory(path_);
        ::setenv("TMPDIR", path_.c_str(), 1);
    }
    OwnTemporaryFolder(const OwnTemporaryFolder&) = delete;
    OwnTemporaryFolder& operator=(const OwnTemporaryFolder&) = delete;
    ~OwnTemporaryFolder() {
        if (before_)
            ::setenv("TMPDIR", before_->c_str(), 1);
        else
            ::unsetenv("TMPDIR");
    }
    const fs::path& path() const { return path_; }

private:
    const fs::path path_;
    std::optional<std::string> before_;
};

} // namespace

TEST_CASE("The standalone app serves its own provider and a plugin in a different program") {
    const ToolFolder folder;
    AgentServer server(folder.socket(), folder.tool());
    CHECK_FALSE(fs::exists(folder.socket())); // nothing starts before a provider asks
    AgentProvider own(folder.socket(), [&] { return server.ensure(); });
    AgentProvider plugin(folder.socket());
    CancelToken token;
    plugin.refresh(token);
    CHECK(plugin.status().state == ConnectionState::error);
    own.refresh(token);
    CHECK(own.status().state == ConnectionState::connected);
    CHECK(own.models().size() == 2);
    plugin.refresh(token);
    CHECK(plugin.status().state == ConnectionState::connected);
}

TEST_CASE("The standalone app uses a server that already runs, and takes over when it ends") {
    const ToolFolder folder;
    auto other = std::make_unique<AgentServer>(folder.socket(), folder.tool());
    CHECK(other->ensure().isNew);
    CHECK_FALSE(other->ensure().isNew);
    AgentServer server(folder.socket(), folder.tool());
    const auto start = server.ensure();
    CHECK_FALSE(start.isNew);
    CHECK(start.problem.empty());
    other.reset();
    CHECK(server.ensure().isNew);
}

TEST_CASE("The end of the standalone app stops a request at once") {
    const ToolFolder folder;
    auto server = std::make_unique<AgentServer>(folder.socket(), folder.tool());
    REQUIRE(server->ensure().isNew);
    std::string error;
    std::thread plugin([&] {
        AgentProvider provider(folder.socket());
        CancelToken token;
        error = provider.send({"system", "prompt", "", "", false}, token).error;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(300)); // also good if the request is not there yet
    const auto start = std::chrono::steady_clock::now();
    server.reset();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    plugin.join();
    CHECK_FALSE(error.empty());
    CHECK_FALSE(fs::exists(folder.socket()));
}

TEST_CASE("A signal stops the tool of the standalone app, and nothing of it stays") {
    const int signal = GENERATE(SIGTERM, SIGINT, SIGHUP);
    CAPTURE(signal);
    const ToolFolder folder("echo $$ > \"$(dirname \"$0\")/process\"; exec sleep 60");
    const OwnTemporaryFolder temporary(folder);
    auto server = std::make_unique<AgentServer>(folder.socket(), folder.tool());
    const StopSignals signals([&server] { server.reset(); });
    REQUIRE(server->ensure().isNew); // it looks at the tool
    pid_t process = 0;
    REQUIRE(runUntil([&] { return bool(std::ifstream(folder.path() + "/process") >> process); }));
    CHECK(::kill(process, 0) == 0);
    CHECK_FALSE(fs::is_empty(temporary.path()));

    ::kill(::getpid(), signal);
    CHECK(runUntil([&] { return server == nullptr; }));
    CHECK(::kill(process, 0) != 0);
    CHECK_FALSE(fs::exists(folder.socket()));
    CHECK(fs::is_empty(temporary.path()));
}

TEST_CASE("The server removes the folders of a program that did not end normally") {
    const ToolFolder folder;
    const OwnTemporaryFolder temporary(folder);
    const fs::path old = temporary.path() / "octet-agent-99999999-abcdef"; // no process has this number
    const fs::path other = temporary.path() / "octet-abcdef";
    fs::create_directories(old / "work");
    fs::create_directory(other);
    AgentServer server(folder.socket(), folder.tool());
    REQUIRE(server.ensure().isNew);
    CHECK_FALSE(fs::exists(old));
    CHECK(fs::exists(other));
}

TEST_CASE("The standalone app tells why its server cannot start, and can try again") {
    const ToolFolder folder;
    std::ofstream(folder.socket()) << "a different file";
    AgentServer server(folder.socket(), folder.tool());
    CHECK(server.ensure().problem.find("a different file has this name") != std::string::npos);
    fs::remove(folder.socket());
    CHECK(server.ensure().isNew);
}
