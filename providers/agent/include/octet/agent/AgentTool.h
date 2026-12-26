// Runs a command line agent of the user for one request. Only the companion app and the
// standalone app use this code, because a plugin must not start a process.
#pragma once
#include "octet/core/ModelProvider.h"
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace octet {

/// All functions can be called from different threads at the same time.
class AgentTool {
public:
    virtual ~AgentTool() = default;
    virtual std::string name() const = 0;
    /// Finds the tool, its models and its sign-in state. Does not send a request to a model.
    virtual void refresh(CancelToken&) = 0;
    /// The user wants a new check: the next refresh() can end each problem, also a limit that only a request
    /// can see. Returns at once.
    virtual void forgetLimit() {}
    virtual ConnectionStatus status() const = 0;
    /// False if the last look did not find the program on this computer.
    virtual bool isInstalled() const { return true; }
    virtual std::vector<ModelChoice> models() const = 0;
    /// Starts the tool and waits for its end. Stops the tool and all its child processes after
    /// token.cancel().
    virtual ModelAnswer run(const ModelRequest&, CancelToken&) = 0;
};

/// After this time, the server stops the tool.
struct AgentToolLimits {
    std::chrono::milliseconds run{165'000}; // the tool has its own, shorter limit
    std::chrono::milliseconds look{15'000};
    /// A look cannot see that the plan of the user is at a limit. So a good look does not end this state
    /// before this time after the request.
    std::chrono::milliseconds limitHold{300'000};
    /// For the command that deletes the conversation of a request with audio (F5).
    std::chrono::milliseconds clean{5'000};
};

/// The Antigravity command line tool, `agy`. If `executable` is empty, refresh() looks for it.
std::unique_ptr<AgentTool> makeAntigravityTool(std::string executable = {}, AgentToolLimits = {});

} // namespace octet
