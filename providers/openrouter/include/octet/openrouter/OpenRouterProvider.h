// OpenRouter with a key of the user (requirement M3): one API for the models of many companies.
#pragma once
#include "octet/http/ApiProvider.h"
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace octet {

class OpenRouterProvider final : public ApiProvider {
public:
    static constexpr const char* kId = "openrouter";

    /// Tests give their own clock. Request threads call `now`.
    OpenRouterProvider(std::shared_ptr<HttpTransport>, std::function<ApiKey()> readKey,
                       std::function<Clock::time_point()> now = Clock::now);

    std::string id() const override { return kId; }
    std::string name() const override { return "OpenRouter"; }
    /// The tested models first. The other models come after the first successful refresh().
    std::vector<ModelChoice> models() const override;

private:
    /// A model from the list of OpenRouter that nobody tested.
    struct OtherModel {
        ModelChoice choice;
        bool hasMediumEffort = false;
    };

    ConnectionStatus look(const std::string& key, CancelToken&) override;
    /// Gets the list of the models, one time per hour at most.
    void lookFurther(const std::string& key, CancelToken&) override;
    Result ask(const ModelRequest&, const std::string& model, const std::string& key, CancelToken&) override;
    std::string simpleModel() const override;

    /// Empty if there is no usable list.
    std::vector<OtherModel> loadModels(const std::string& key, CancelToken&) const;
    bool canSendEffort(const std::string& model) const;
    /// F5. Without the list of OpenRouter, no model is known to accept audio.
    bool canHear(const std::string& model) const;

    const std::function<Clock::time_point()> now_;

    /// Protects the members below. No thread keeps it during a request.
    mutable std::mutex listMutex_;
    std::vector<OtherModel> otherModels_;
    std::optional<Clock::time_point> listTime_;
    bool isLoadingList_ = false;
};

} // namespace octet
