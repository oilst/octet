#include "CompanionHost.h"
#include "temporary_folder.h" // a private header of the agent library
#include <filesystem>
#include <system_error>
#include <utility>

namespace octet {

CompanionHost::CompanionHost(std::string socketPath, std::string tool)
    : tool_(std::make_shared<ObservedTool>(makeAntigravityTool(tool), tool)),
      server_(tool_, std::move(socketPath)) {}

CompanionHost::~CompanionHost() {
    stop();
}

void CompanionHost::check() {
    {
        const std::lock_guard lock(mutex_);
        if (isStarting_)
            return;
        wantedLook_ = tool_->startedLooks() + 1;
        if (server_.snapshot().running) {
            server_.refreshTool();
            return;
        }
    }
    startOnThread(true);
}

void CompanionHost::tryToTakeOver() {
    if (!server_.snapshot().running)
        startOnThread(false);
}

void CompanionHost::startOnThread(bool isShown) {
    {
        const std::lock_guard lock(mutex_);
        if (isStarting_)
            return;
        isStarting_ = true;
        isStartShown_ = isShown;
    }
    if (starter_.joinable())
        starter_.join(); // it has no more work
    try {
        starter_ = std::thread([this] { start(); });
    } catch (const std::system_error&) {
        const std::lock_guard lock(mutex_);
        isStarting_ = false;
        problem_ = "The system has no more threads. Quit other programs, then try again.";
    }
}

/// The start can wait for a different server, so it has its own thread.
void CompanionHost::start() {
    std::string problem = server_.start();
    std::error_code error;
    if (const auto folder = std::filesystem::temp_directory_path(error); !error && problem.empty())
        agent::removeOldFolders(folder);
    const std::lock_guard lock(mutex_);
    isStarting_ = false;
    problem_ = std::move(problem);
}

void CompanionHost::stop() {
    if (starter_.joinable())
        starter_.join();
    server_.stop();
}

CompanionState CompanionHost::state() const {
    CompanionState state;
    state.server = server_.snapshot();
    state.isToolInstalled = tool_->isInstalled();
    state.toolVersion = tool_->version();
    const std::uint64_t finished = tool_->finishedLooks();
    state.wasToolExamined = finished > 0;
    const std::lock_guard lock(mutex_);
    state.isStarting = isStarting_ && isStartShown_;
    state.isServedElsewhere = problem_ == CompanionServer::kServedElsewhere;
    if (!state.isServedElsewhere)
        state.problem = problem_;
    state.isChecking = state.isStarting || (problem_.empty() && finished < wantedLook_);
    return state;
}

} // namespace octet
