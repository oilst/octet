// A model provider for tests. The test gives the answers, and can hold them back. No sleeps.
#pragma once
#include "octet/core/ModelProvider.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace octet::test {

class FakeProvider : public ModelProvider {
public:
    // --- the test controls these ---
    /// The answers in the sequence of the requests. Without an answer in the list, a request waits.
    void answer(std::string text, std::string model = {}) { push({std::move(text), {}, std::move(model)}); }
    /// The model also heard the clip of the request (F5).
    void answerWithAudio(std::string text) { push({std::move(text), {}, {}, false, true}); }
    void answerError(std::string error) { push({{}, std::move(error), {}}); }
    void throwNext() { push({"throw", {}, {}}); }
    void setStatus(ConnectionStatus status) {
        const std::lock_guard lock(mutex_);
        status_ = std::move(status);
    }
    void setModels(std::vector<ModelChoice> models) {
        const std::lock_guard lock(mutex_);
        models_ = std::move(models);
    }

    // --- what the program did ---
    std::vector<ModelRequest> requests() const {
        const std::lock_guard lock(mutex_);
        return requests_;
    }
    ModelRequest lastRequest() const {
        const std::lock_guard lock(mutex_);
        return requests_.empty() ? ModelRequest{} : requests_.back();
    }
    int cancelledRequests() const {
        const std::lock_guard lock(mutex_);
        return cancelled_;
    }
    /// Waits until the program sent this number of requests. False after ten seconds.
    bool waitForRequests(std::size_t count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, std::chrono::seconds(10), [&] { return requests_.size() >= count; });
    }

    // --- ModelProvider ---
    std::string id() const override { return "fake"; }
    std::string name() const override { return "Fake provider"; }
    ConnectionStatus status() const override {
        const std::lock_guard lock(mutex_);
        return status_;
    }
    std::vector<ModelChoice> models() const override {
        const std::lock_guard lock(mutex_);
        return models_;
    }
    void refresh(CancelToken&) override {}
    ModelAnswer send(const ModelRequest& request, CancelToken& token) override {
        bool cancelled = false;
        const CancelToken::Scope scope(token, [&] {
            const std::lock_guard lock(mutex_);
            cancelled = true;
            changed_.notify_all();
        });
        std::unique_lock lock(mutex_);
        requests_.push_back(request);
        changed_.notify_all();
        changed_.wait(lock, [&] { return cancelled || !answers_.empty(); });
        if (cancelled) {
            ++cancelled_;
            return {{}, "cancelled", {}};
        }
        ModelAnswer answer = std::move(answers_.front());
        answers_.pop_front();
        if (answer.text == "throw")
            throw std::runtime_error("The fake provider threw");
        return answer;
    }

private:
    void push(ModelAnswer answer) {
        const std::lock_guard lock(mutex_);
        answers_.push_back(std::move(answer));
        changed_.notify_all();
    }

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<ModelAnswer> answers_;
    std::vector<ModelRequest> requests_;
    int cancelled_ = 0;
    ConnectionStatus status_{ConnectionState::connected, {}};
    std::vector<ModelChoice> models_{{"fake-model", "Fake Model"}};
};

} // namespace octet::test
