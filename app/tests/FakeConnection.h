// A model connection for tests. It never uses the keychain, the network, the companion app or the settings
// of the user.
#pragma once
#include "FakeProvider.h"
#include "model/ModelConnection.h"
#include "octet/claude/ClaudeProvider.h"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace octet::test {

/// Keeps the key in memory. The test can add a problem.
class FakeKeyStore final : public KeyStore {
public:
    ApiKey read() override {
        const std::lock_guard lock(mutex_);
        ++reads_;
        return problem_.empty() ? ApiKey{key_, {}} : ApiKey{{}, problem_};
    }
    std::string write(const std::string& key) override {
        const std::lock_guard lock(mutex_);
        if (problem_.empty())
            key_ = key;
        return problem_;
    }
    std::string remove() override { return write({}); }

    std::string key() const {
        const std::lock_guard lock(mutex_);
        return key_;
    }
    int reads() const {
        const std::lock_guard lock(mutex_);
        return reads_;
    }
    void setProblem(std::string problem) {
        const std::lock_guard lock(mutex_);
        problem_ = std::move(problem);
    }

private:
    mutable std::mutex mutex_;
    std::string key_;
    std::string problem_;
    int reads_ = 0;
};

/// Accepts one key and answers only the requests that look at the connection.
class FakeApi final : public HttpTransport {
public:
    static constexpr const char* kGoodKey = "good-key";
    HttpResponse send(const HttpRequest& request, const std::function<void(std::string_view)>& onData,
                      CancelToken&) override {
        {
            const std::lock_guard lock(mutex_);
            ++requests_;
        }
        for (const auto& [name, value] : request.headers)
            if (name == "x-api-key" && value == kGoodKey) {
                onData(R"({"data":[]})");
                return {200, {}, {}};
            }
        onData(R"({"type":"error","error":{"type":"authentication_error","message":"no"}})");
        return {401, {}, {}};
    }
    int requests() const {
        const std::lock_guard lock(mutex_);
        return requests_;
    }

private:
    mutable std::mutex mutex_;
    int requests_ = 0;
};

/// The provider of the route "OpenRouter". The common code of the API providers reads the key and has the
/// status. The test gives the models and can hold a look at the connection.
class FakeRouter final : public ApiProvider {
public:
    static constexpr const char* kGoodKey = "good-router-key";
    FakeRouter(std::shared_ptr<HttpTransport> unused, std::function<ApiKey()> readKey)
        : ApiProvider(std::move(unused), std::move(readKey), "OpenRouter", Clock::now) {}

    std::string id() const override { return "openrouter"; }
    std::string name() const override { return "OpenRouter"; }
    std::vector<ModelChoice> models() const override {
        const std::lock_guard lock(mutex_);
        return models_;
    }
    void setModels(std::vector<ModelChoice> models) {
        const std::lock_guard lock(mutex_);
        models_ = std::move(models);
    }
    std::vector<ModelRequest> requests() const {
        const std::lock_guard lock(mutex_);
        return requests_;
    }
    int looks() const {
        const std::lock_guard lock(mutex_);
        return looks_;
    }
    /// The next looks wait until the test calls the function again with false.
    void holdLooks(bool isHeld) {
        const std::lock_guard lock(mutex_);
        isHeld_ = isHeld;
        changed_.notify_all();
    }

private:
    ConnectionStatus look(const std::string& key, CancelToken& token) override {
        bool isCancelled = false;
        const CancelToken::Scope scope(token, [&] {
            const std::lock_guard lock(mutex_);
            isCancelled = true;
            changed_.notify_all();
        });
        std::unique_lock lock(mutex_);
        ++looks_;
        changed_.wait(lock, [&] { return isCancelled || !isHeld_; });
        if (key == kGoodKey)
            return {ConnectionState::connected, {}};
        return {ConnectionState::notSignedIn, "The fake router refuses the key."};
    }
    Result ask(const ModelRequest& request, const std::string& model, const std::string&,
               CancelToken&) override {
        {
            const std::lock_guard lock(mutex_);
            requests_.push_back(request);
        }
        return {{{}, "The fake router has no answers.", model},
                ConnectionStatus{ConnectionState::connected, {}}};
    }
    std::string simpleModel() const override { return "anthropic/claude-haiku-5.5"; }

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<ModelChoice> models_{{"anthropic/claude-opus-5.6", "Claude Opus 5.6"},
                                     {"anthropic/claude-sonnet-5.6", "Claude Sonnet 5.6"}};
    std::vector<ModelRequest> requests_;
    int looks_ = 0;
    bool isHeld_ = false;
};

/// For ModelConnection::permitAudio().
inline bool isAnyView(const ModelConnection::View&) {
    return true;
}

struct FakeConnection {
    static ModelConnection::Api makeClaude(std::shared_ptr<FakeApi> api, std::shared_ptr<FakeKeyStore> keys) {
        return {std::make_shared<ClaudeProvider>(std::move(api), [keys] { return keys->read(); }), keys};
    }
    static std::shared_ptr<FakeRouter> makeRouter(std::shared_ptr<FakeKeyStore> keys) {
        return std::make_shared<FakeRouter>(nullptr, [keys] { return keys->read(); });
    }

    /// `agent` is the provider of the route "agent". Before setUp(), the first-run screen shows.
    explicit FakeConnection(bool isSetUp = true) {
        parts.agent = agent;
        parts.apis[ModelConnection::Route::claudeApi] = makeClaude(api, keys);
        parts.apis[ModelConnection::Route::openRouter] = {router, routerKeys};
        parts.settingsFile = folder.getFile().getChildFile("model.json");
        parts.isAgentInstalled = [installed = isAgentInstalled] { return installed->load(); };
        parts.lookAgainAtAgent = [looks = newAgentLooks] { ++*looks; };
        connection = std::make_shared<ModelConnection>(parts);
        if (isSetUp)
            connection->chooseRoute(ModelConnection::Route::agent);
    }

    /// The parts of a different program on this computer: the same keychain and the same settings file, but
    /// providers with their own memory.
    ModelConnection::Parts partsOfOtherProgram() const {
        ModelConnection::Parts other = parts;
        other.apis[ModelConnection::Route::claudeApi] = makeClaude(api, keys);
        other.apis[ModelConnection::Route::openRouter] = {makeRouter(routerKeys), routerKeys};
        return other;
    }

    std::shared_ptr<FakeProvider> agent = std::make_shared<FakeProvider>();
    std::shared_ptr<FakeKeyStore> keys = std::make_shared<FakeKeyStore>(); // of the Claude API
    std::shared_ptr<FakeApi> api = std::make_shared<FakeApi>();
    std::shared_ptr<FakeKeyStore> routerKeys = std::make_shared<FakeKeyStore>();
    std::shared_ptr<FakeRouter> router = makeRouter(routerKeys);
    std::shared_ptr<std::atomic<bool>> isAgentInstalled = std::make_shared<std::atomic<bool>>(true);
    std::shared_ptr<std::atomic<int>> newAgentLooks = std::make_shared<std::atomic<int>>(0);
    juce::TemporaryFile folder; // only its name: a folder that this test makes
    ModelConnection::Parts parts;
    std::shared_ptr<ModelConnection> connection;

    ~FakeConnection() {
        connection.reset();
        folder.getFile().deleteRecursively();
    }
};

} // namespace octet::test
