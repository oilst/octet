#include "octet/agent/CompanionAddress.h"
#include "AntigravityTool.h"
#include "companion_protocol.h"
#include "program_search.h"

namespace octet {

std::string defaultCompanionSocket() {
    // homeFolder() has the reason why this is not HOME.
    try {
        const std::string home = agent::homeFolder();
        if (home.empty())
            return home;
        return home + "/Library/Application Support/GrooveLM/companion-" +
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
