#include "standalone/AgentServer.h"
#include "temporary_folder.h" // a private header of the agent library
#include <filesystem>
#include <system_error>
#include <utility>

namespace octet {

AgentServer::AgentServer(std::string socketPath, std::string tool)
    : server_(makeAntigravityTool(std::move(tool)), std::move(socketPath)) {}

AgentProvider::ServerStart AgentServer::ensure() {
    if (server_.snapshot().running)
        return {};
    std::string problem = server_.start();
    if (problem == CompanionServer::kServedElsewhere)
        return {};
    if (!problem.empty())
        return {false, std::move(problem)};
    std::error_code error;
    if (const auto folder = std::filesystem::temp_directory_path(error); !error)
        agent::removeOldFolders(folder);
    return {true, {}};
}

} // namespace octet
