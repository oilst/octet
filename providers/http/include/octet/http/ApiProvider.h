// The common part of the providers that use a model API with a key of the user (requirement M3): the key, the
// status and the errors before a request.
#pragma once
#include "octet/core/ModelProvider.h"
#include "octet/http/HttpTransport.h"
#include "octet/http/KeyStore.h"
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace octet {

class ApiProvider : public ModelProvider {
public:
    using Clock = std::chrono::steady_clock;

    ConnectionStatus status() const final;
    void refresh(CancelToken&) final;
    ModelAnswer send(const ModelRequest&, CancelToken&) final;

    /// Call it after the user changed or removed the key, or to try again after a problem. The next request
    /// reads the key again, and the next refresh() can end each problem. Returns at once and does not change
    /// status(): call refresh() after it.
    void forgetKey();

protected:
    /// `readKey` is called on request threads only, because the system can ask the user for permission. The
    /// provider keeps the result in memory until forgetKey(), also a problem: the system would else ask the
    /// user again and again. It does not keep a missing key or a key that the service refuses, because the
    /// user can enter the correct one in a different program. A request that waits in `readKey` cannot return
    /// before `readKey` returns. `service` is a part of sentences, for example "the Claude API".
    ApiProvider(std::shared_ptr<HttpTransport>, std::function<ApiKey()> readKey, std::string service,
                std::function<Clock::time_point()> now);

    HttpTransport& transport() const noexcept { return *transport_; }

    struct Result {
        ModelAnswer answer;
        /// Empty if the request did not go to the service. Not used if the token is cancelled.
        std::optional<ConnectionStatus> status;
        /// For a problem that look() cannot see, for example a limit: for this time, a good look does not
        /// end the problem. The end of a different request or forgetKey() ends it earlier.
        std::chrono::seconds hold{0};
    };
    // The key is not empty and has only characters that a header can have. Both functions can throw. They
    // return soon after token.cancel().
    /// Finds out if the service accepts the key, without a request to a model.
    virtual ConnectionStatus look(const std::string& key, CancelToken&) = 0;
    /// For more facts about the service, for example its models. refresh() calls it after look() found a good
    /// connection. status() shows this connection already, and the result here does not change it.
    virtual void lookFurther(const std::string& /*key*/, CancelToken&) {}
    /// Sends the request to `model`, which is not empty.
    virtual Result ask(const ModelRequest&, const std::string& model, const std::string& key,
                       CancelToken&) = 0;
    /// The model for a request with isSimple. The model that the user selected can be slow or expensive.
    virtual std::string simpleModel() const = 0;

private:
    struct KeyInUse {
        ApiKey key;
        std::uint64_t generation = 0;
    };
    /// Empty if the request was cancelled.
    std::optional<KeyInUse> key(CancelToken&);
    ApiKey readKeySafely() const;
    std::optional<ConnectionStatus> findKeyProblem(const ApiKey&) const;
    // Both drop the status of a request with a key that the user changed after the request started.
    void setLookStatus(ConnectionStatus, std::uint64_t keyGeneration);
    void setRequestStatus(ConnectionStatus, std::chrono::seconds hold, const KeyInUse&);
    // Only with mutex_.
    void changeStatus(ConnectionStatus);
    void dropKey();

    const std::shared_ptr<HttpTransport> transport_;
    const std::function<ApiKey()> readKey_;
    const std::string service_;
    const std::function<Clock::time_point()> now_;

    /// Protects the members below. No thread keeps it during readKey_ or during a request.
    mutable std::mutex mutex_;
    std::condition_variable keyChanged_;
    bool isReadingKey_ = false;
    std::uint64_t keyGeneration_ = 0; // each drop of the key makes it higher
    std::optional<ApiKey> key_;
    ConnectionStatus status_;
    struct HeldProblem {
        ConnectionStatus status;
        Clock::time_point end;
    };
    std::optional<HeldProblem> heldProblem_; // see Result::hold
};

} // namespace octet
