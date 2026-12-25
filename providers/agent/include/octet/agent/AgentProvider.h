// The agent provider: the companion app starts an agent tool of the user for each request (requirement M2).
// This class only talks to the companion. It never starts a process.
#pragma once
#include "octet/core/ModelProvider.h"
#include <chrono>
#include <memory>
#include <string>

namespace octet {

class AgentProvider final : public ModelProvider {
public:
    static constexpr const char* kId = "agent";

    /// How long the provider waits for the companion. They are longer than the limits of the companion, so
    /// that they only matter if the companion hangs.
    struct Limits {
        std::chrono::milliseconds status{40'000};
        std::chrono::milliseconds run{200'000};
    };

    explicit AgentProvider(std::string socketPath);
    AgentProvider(std::string socketPath, Limits);
    ~AgentProvider() override;

    std::string id() const override { return kId; }
    std::string name() const override; // the name of the tool, for example "Antigravity"
    ConnectionStatus status() const override;
    std::vector<ModelChoice> models() const override;
    /// Asks the companion app for its last result. This is fast, so it can run each second.
    void refresh(CancelToken&) override;
    /// The next refresh() makes the companion app look at the tool again. Call it if the user asks for a
    /// check, because each look starts the tool. Returns at once.
    void lookAgain();
    ModelAnswer send(const ModelRequest&, CancelToken&) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace octet
