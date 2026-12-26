#include "octet/agent/AgentAddress.h"
#include "AntigravityTool.h"
#include "program_search.h"
#include "tool_protocol.h"

namespace octet {

std::string defaultAgentSocket() {
    // homeFolder() has the reason why this is not HOME.
    try {
        const std::string home = agent::homeFolder();
        if (home.empty())
            return home;
        return home + "/Library/Application Support/GrooveLM/agent-" +
               std::to_string(agent::kProtocolVersion) + ".sock";
    } catch (...) {
        return {};
    }
}

std::string findInstalledAgentTool() {
    try {
        return agent::findProgram(agent::kAntigravityProgram);
    } catch (...) {
        return {};
    }
}

} // namespace octet
