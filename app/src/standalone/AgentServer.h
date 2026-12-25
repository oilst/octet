// The server for the agent tool in the standalone app (requirement M2). With it, Antigravity works without
// the companion app. A plugin in a different program can also use it while the standalone app is open.
#pragma once
#include "octet/agent/AgentProvider.h"
#include "octet/agent/CompanionServer.h"
#include <string>

namespace octet {

class AgentServer {
public:
    /// An empty `tool` means that the server looks for the installed one. Tests give a socket and a tool, so
    /// that they never use those of the user.
    explicit AgentServer(std::string socketPath, std::string tool = {});

    /// Starts the server, if it does not run and no other program has one. Any thread. The destructor stops
    /// the server and its tools, which takes about a second at most.
    AgentProvider::ServerStart ensure();

private:
    CompanionServer server_;
};

} // namespace octet
