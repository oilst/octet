// An agent tool that also tells its version and when it was examined, for the window of the companion.
#pragma once
#include "octet/agent/AgentTool.h"
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

namespace octet {

class ObservedTool final : public AgentTool {
public:
    /// If `executable` is empty, the version comes from the program that the tool finds by itself.
    ObservedTool(std::unique_ptr<AgentTool>, std::string executable);

    std::string name() const override { return tool_->name(); }
    void refresh(CancelToken&) override;
    void forgetLimit() override { tool_->forgetLimit(); }
    ConnectionStatus status() const override { return tool_->status(); }
    bool isInstalled() const override { return tool_->isInstalled(); }
    std::vector<ModelChoice> models() const override { return tool_->models(); }
    ModelAnswer run(const ModelRequest& request, CancelToken& token) override {
        return tool_->run(request, token);
    }

    /// For example "1.5.2", or empty if the tool does not tell it.
    std::string version() const;
    std::uint64_t startedLooks() const noexcept { return startedLooks_; }
    std::uint64_t finishedLooks() const noexcept { return finishedLooks_; }

private:
    void readVersion(CancelToken&);

    const std::unique_ptr<AgentTool> tool_;
    const std::string executable_;
    std::atomic<std::uint64_t> startedLooks_{0};
    std::atomic<std::uint64_t> finishedLooks_{0};
    mutable std::mutex mutex_;
    std::string version_;
    // The program that gave the version. Only refresh() uses these, on the one thread for looks.
    std::string knownProgram_;
    std::filesystem::file_time_type knownTime_{};
};

} // namespace octet
