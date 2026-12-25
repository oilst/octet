// The Claude API with a key of the user (requirement M3).
#pragma once
#include "octet/http/ApiProvider.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace octet {

class ClaudeProvider final : public ApiProvider {
public:
    static constexpr const char* kId = "claude-api";

    /// Tests give their own clock. Request threads call `now`.
    ClaudeProvider(std::shared_ptr<HttpTransport>, std::function<ApiKey()> readKey,
                   std::function<Clock::time_point()> now = Clock::now);

    std::string id() const override { return kId; }
    std::string name() const override { return "Claude API"; }
    std::vector<ModelChoice> models() const override;

private:
    ConnectionStatus look(const std::string& key, CancelToken&) override;
    Result ask(const ModelRequest&, const std::string& model, const std::string& key, CancelToken&) override;
    std::string simpleModel() const override;
};

} // namespace octet
