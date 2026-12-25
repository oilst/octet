// The server for the agent tool in the standalone app, with a fake tool and a socket in a new folder (M2).
#include "ShellTestSupport.h"
#include "standalone/AgentServer.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <unistd.h>

using namespace octet;
using namespace octet::test;

namespace {

namespace fs = std::filesystem;

/// A fake `agy`. The path is short, because the path of a socket has 103 characters at most.
class ToolFolder {
public:
    ToolFolder() {
        std::array<char, 32> name{"/tmp/octet-XXXXXX"};
        if (::mkdtemp(name.data()) == nullptr)
            throw std::runtime_error("mkdtemp failed");
        path_ = name.data();
        std::ofstream(tool())
            << "#!/bin/sh\ncase \"$1\" in\nmodels) echo 'pro-3 Pro 3';;\n*) sleep 60;;\nesac\n";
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

private:
    std::string path_;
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
    auto companion = std::make_unique<AgentServer>(folder.socket(), folder.tool());
    CHECK(companion->ensure().isNew);
    CHECK_FALSE(companion->ensure().isNew);
    AgentServer server(folder.socket(), folder.tool());
    const auto start = server.ensure();
    CHECK_FALSE(start.isNew);
    CHECK(start.problem.empty());
    companion.reset();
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

TEST_CASE("The standalone app tells why its server cannot start") {
    const ToolFolder folder;
    std::ofstream(folder.socket()) << "a different file";
    AgentServer server(folder.socket(), folder.tool());
    CHECK(server.ensure().problem.find("a different file has this name") != std::string::npos);
}
