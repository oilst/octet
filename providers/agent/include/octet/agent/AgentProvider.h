// The agent provider: a CompanionServer starts an agent tool of the user for each request (requirement M2).
// The server runs in the companion app or in the standalone app. This class only talks to it, and never
// starts a process.
#pragma once
#include "octet/core/ModelProvider.h"
#include <chrono>
#include <functional>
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

    struct ServerStart {
        bool isNew = false;  // this call started a server
        std::string problem; // why this program cannot start one, or empty
    };
    /// Makes sure that a server uses the socket, in this program or in a different one. The provider calls it
    /// before each question, from different threads at the same time. So this program also takes over when
    /// the other one ends. A plugin gives none, because it must not start a process.
    using ServerStarter = std::function<ServerStart()>;

    explicit AgentProvider(std::string socketPath, ServerStarter = {});
    AgentProvider(std::string socketPath, Limits, ServerStarter = {});
    ~AgentProvider() override;

    std::string id() const override { return kId; }
    std::string name() const override; // the name of the tool, for example "Antigravity"
    ConnectionStatus status() const override;
    std::vector<ModelChoice> models() const override;
    /// Asks the server for its last result. This is fast, so it can run each second.
    void refresh(CancelToken&) override;
    /// The next refresh() makes the server look at the tool again. Call it if the user asks for a
    /// check, because each look starts the tool. Returns at once.
    void lookAgain();
    ModelAnswer send(const ModelRequest&, CancelToken&) override;

private:
    bool canHear(const std::string& id) const;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace octet
