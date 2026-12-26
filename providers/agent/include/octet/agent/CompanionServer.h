// The server that starts the agent tool for each request. It runs in the companion app or in the standalone
// app. The window of the companion shows its snapshot.
#pragma once
#include "octet/agent/AgentTool.h"
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace octet {

class CompanionServer {
public:
    /// The result of start() if a different program has the socket. GrooveLM can use that server.
    static constexpr const char* kServedElsewhere =
        "The server for the agent tool already runs, in the GrooveLM app or in GrooveLM Companion.";

    struct Limits {
        /// The time for a client to send its complete request, and to take the answer.
        std::chrono::milliseconds transfer{10'000};
        /// If a client asks for the status and the last look is older, the server looks again. The client
        /// does not wait for it. Each look starts the tool, so it must not come with each question.
        std::chrono::milliseconds lookAge{30'000};
    };

    CompanionServer(std::shared_ptr<AgentTool>, std::string socketPath);
    CompanionServer(std::shared_ptr<AgentTool>, std::string socketPath, Limits);
    ~CompanionServer(); // calls stop()

    /// Returns an empty text, or the reason why the server cannot run. See also
    /// kServedElsewhere. A socket file that a crash left behind is not a problem. A server that runs
    /// also looks for the tool.
    std::string start();
    /// Cancels all requests and waits for them. Removes the socket file.
    void stop();

    struct Snapshot {
        bool running = false;
        std::string toolName;
        ConnectionStatus tool;
        int activeRequests = 0;
        std::uint64_t finishedRequests = 0;
    };
    Snapshot snapshot() const; // any thread, returns at once
    /// Looks for the tool and its sign-in state again, on a thread of the server, because the user wants it.
    /// Does nothing if the server does not run.
    void refreshTool();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace octet
