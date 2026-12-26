#include "octet/http/ApiProvider.h"
#include "octet/http/api_support.h"
#include <algorithm>
#include <utility>

namespace octet {
namespace {

std::string trim(const std::string& text) {
    constexpr const char* spaces = " \t\r\n";
    const std::size_t start = text.find_first_not_of(spaces);
    return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(spaces) - start + 1);
}

} // namespace

ApiProvider::ApiProvider(std::shared_ptr<HttpTransport> transport, std::function<ApiKey()> readKey,
                         std::string service, std::function<Clock::time_point()> now)
    : transport_(std::move(transport)), readKey_(std::move(readKey)), service_(std::move(service)),
      now_(std::move(now)), status_{ConnectionState::notConnected,
                                    "GrooveLM did not check the connection to " + service_ + " yet."} {}

ConnectionStatus ApiProvider::status() const {
    const std::lock_guard lock(mutex_);
    return status_;
}

void ApiProvider::setLookStatus(ConnectionStatus status, std::uint64_t keyGeneration) {
    const std::lock_guard lock(mutex_);
    if (keyGeneration != keyGeneration_)
        return;
    const bool isHeld = heldProblem_ && now_() < heldProblem_->end;
    changeStatus(isHeld && status.state == ConnectionState::connected ? heldProblem_->status
                                                                      : std::move(status));
}

void ApiProvider::setRequestStatus(ConnectionStatus status, std::chrono::seconds hold, const KeyInUse& used) {
    const std::lock_guard lock(mutex_);
    // After "Check again", the key is often the same. The result of a request that runs is then still
    // correct.
    const bool isSameKey = key_ && key_->text == used.key.text;
    if (used.generation != keyGeneration_ && !isSameKey)
        return;
    heldProblem_.reset();
    if (hold > std::chrono::seconds(0))
        heldProblem_ = {status, now_() + hold};
    changeStatus(std::move(status));
}

void ApiProvider::changeStatus(ConnectionStatus status) {
    status_ = std::move(status);
    // Without a usable key, the next request looks for a new one.
    if (status_.state == ConnectionState::notConnected || status_.state == ConnectionState::notSignedIn)
        dropKey();
}

// --- the key ---

void ApiProvider::forgetKey() {
    const std::lock_guard lock(mutex_);
    dropKey();
}

void ApiProvider::dropKey() {
    ++keyGeneration_;
    key_.reset();
    heldProblem_.reset();
}

ApiKey ApiProvider::readKeySafely() const {
    try {
        ApiKey key = readKey_();
        key.text = trim(key.text);
        key.problem = withoutKey(std::move(key.problem), key.text);
        return key;
    } catch (...) { // the text of the exception can contain the key
        return {{}, "GrooveLM cannot read the key for " + service_ + "."};
    }
}

std::optional<ApiProvider::KeyInUse> ApiProvider::key(CancelToken& token) {
    bool isCancelled = false; // mutex_ protects it, because the token has its own lock
    const CancelToken::Scope scope(token, [&] {
        {
            const std::lock_guard lock(mutex_);
            isCancelled = true;
        }
        keyChanged_.notify_all();
    });
    std::unique_lock lock(mutex_);
    for (;;) {
        keyChanged_.wait(lock, [&] { return isCancelled || !isReadingKey_; });
        if (isCancelled)
            return std::nullopt;
        if (key_)
            return KeyInUse{*key_, keyGeneration_};
        const std::uint64_t generation = keyGeneration_;
        isReadingKey_ = true;
        lock.unlock();
        ApiKey key = readKeySafely();
        lock.lock();
        isReadingKey_ = false;
        // After dropKey() this key is old, so the loop reads the key again.
        if (generation == keyGeneration_)
            key_ = std::move(key);
        keyChanged_.notify_all();
    }
}

/// What is wrong with the key before a request, or nothing.
std::optional<ConnectionStatus> ApiProvider::findKeyProblem(const ApiKey& key) const {
    if (!key.problem.empty())
        return ConnectionStatus{ConnectionState::error, key.problem};
    if (key.text.empty())
        return ConnectionStatus{ConnectionState::notConnected,
                                "There is no key for " + service_ + ". Enter a key in the model settings."};
    // Other characters, for example a line break, can damage the headers of the request.
    const bool isPlain =
        std::all_of(key.text.begin(), key.text.end(), [](char c) { return c > ' ' && c <= '~'; });
    if (!isPlain)
        return ConnectionStatus{ConnectionState::notSignedIn,
                                "The key for " + service_ +
                                    " has characters that are not correct. Enter the "
                                    "key again in the model settings."};
    return std::nullopt;
}

// --- requests ---

void ApiProvider::refresh(CancelToken& token) {
    try {
        const auto inUse = key(token);
        if (!inUse)
            return;
        auto problem = findKeyProblem(inUse->key);
        ConnectionStatus found = problem ? std::move(*problem) : look(inUse->key.text, token);
        if (token.isCancelled())
            return;
        const bool isConnected = found.state == ConnectionState::connected;
        setLookStatus(std::move(found), inUse->generation);
        if (isConnected)
            lookFurther(inUse->key.text, token);
    } catch (...) { // there is not sufficient memory; the status does not change
    }
}

ModelAnswer ApiProvider::send(const ModelRequest& request, CancelToken& token) {
    std::string model;
    try {
        model = request.isSimple        ? simpleModel()
                : request.model.empty() ? models().front().id
                                        : request.model;
        const auto inUse = key(token);
        if (!inUse)
            return {{}, "The request was cancelled.", model};
        if (const auto problem = findKeyProblem(inUse->key)) {
            setRequestStatus(*problem, {}, *inUse);
            return {{}, problem->message, model};
        }
        Result result = ask(request, model, inUse->key.text, token);
        if (token.isCancelled())
            return {{}, "The request was cancelled.", model};
        if (result.status)
            setRequestStatus(std::move(*result.status), result.hold, *inUse);
        return std::move(result.answer);
    } catch (...) {
        return {{}, "The request to " + service_ + " failed because of an unknown problem.", model};
    }
}

} // namespace octet
