#include "ObservedTool.h"
#include "child_process.h" // a private header of the agent library
#include "octet/agent/CompanionAddress.h"
#include "program_search.h" // the same
#include <chrono>
#include <exception>
#include <sstream>
#include <system_error>
#include <utility>

namespace octet {
namespace {

constexpr std::chrono::seconds kVersionPatience{3};
constexpr std::size_t kMaxVersionBytes = 24;

bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

/// The first text such as "1.5" or "1.5.2-beta" in the output.
std::string findVersion(const std::string& output) {
    std::istringstream words(output);
    for (std::string word; words >> word;) {
        word.erase(0, word.find_first_not_of("v("));
        word.erase(word.find_last_not_of(",.)") + 1);
        const std::size_t dot = word.find('.');
        if (word.size() <= kMaxVersionBytes && dot != std::string::npos && dot + 1 < word.size() &&
            isDigit(word.front()) && isDigit(word[dot + 1]))
            return word;
    }
    return {};
}

/// Never waits long: a tool that does not know the argument can wait for its user.
std::string askForVersion(const std::string& program, CancelToken& token) {
    try {
        const agent::ChildCommand command{
            program, {"--version"},   agent::childEnvironment(), std::filesystem::temp_directory_path(),
            {},      kVersionPatience};
        const agent::ChildResult result = agent::runChild(command, token);
        const bool isGood = result.end == agent::ChildResult::End::exited && result.code == 0;
        return isGood ? findVersion(result.output) : std::string();
    } catch (const std::exception&) { // the version is only information
        return {};
    }
}

} // namespace

ObservedTool::ObservedTool(std::unique_ptr<AgentTool> tool, std::string executable)
    : tool_(std::move(tool)), executable_(std::move(executable)) {}

std::string ObservedTool::version() const {
    const std::lock_guard lock(mutex_);
    return version_;
}

void ObservedTool::refresh(CancelToken& token) {
    ++startedLooks_;
    tool_->refresh(token);
    readVersion(token);
    ++finishedLooks_;
}

/// Asks only for a new or a changed program, because the plugin looks at the tool again and again.
void ObservedTool::readVersion(CancelToken& token) {
    const std::string program = !tool_->isInstalled() ? std::string()
                                : executable_.empty() ? findInstalledAgentTool()
                                                      : executable_;
    std::error_code error;
    const auto time = program.empty() ? std::filesystem::file_time_type{}
                                      : std::filesystem::last_write_time(program, error);
    if (token.isCancelled() || (program == knownProgram_ && time == knownTime_))
        return;
    std::string version = program.empty() ? std::string() : askForVersion(program, token);
    if (token.isCancelled())
        return;
    knownProgram_ = program;
    knownTime_ = time;
    const std::lock_guard lock(mutex_);
    version_ = std::move(version);
}

} // namespace octet
