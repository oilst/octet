#include "octet/agent/CompanionAddress.h"
#include "AntigravityTool.h"
#include "program_search.h"

namespace octet {

std::string defaultCompanionSocket() {
    // homeFolder() has the reason why this is not HOME.
    try {
        const std::string home = agent::homeFolder();
        return home.empty() ? home : home + "/Library/Application Support/Octet/companion.sock";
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
