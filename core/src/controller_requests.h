// The requests of the SessionController to a model, away from the message thread (M7).
#pragma once
#include "octet/core/ModelProvider.h"
#include "octet/core/RequestLog.h"
#include <algorithm>
#include <cstdint>
#include <exception>
#include <list>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace octet {

struct RequestResult {
    std::uint64_t trackId = 0;
    std::uint64_t generation = 0; // the same numbers as in Job
    ModelAnswer answer;
};

/// One thread for each request, because a request waits for seconds and there are at most 32: a track can
/// wait for a generation and for an explanation at the same time. All public functions belong to the message
/// thread, and only the destructor waits.
class RequestThreads {
public:
    RequestThreads() = default;
    RequestThreads(const RequestThreads&) = delete;
    RequestThreads& operator=(const RequestThreads&) = delete;
    ~RequestThreads() {
        for (Entry& entry : entries_)
            entry.token.cancel();
        for (Entry& entry : entries_)
            if (entry.thread.joinable())
                entry.thread.join();
    }

    /// For the next requests (F13). Null: no log.
    void setLog(std::shared_ptr<RequestLog> log) { log_ = std::move(log); }

    void submit(std::uint64_t trackId, std::uint64_t generation, std::shared_ptr<ModelProvider> provider,
                ModelRequest request, RequestSource source) {
        Entry& entry = entries_.emplace_back();
        entry.result.trackId = trackId;
        entry.result.generation = generation;
        entry.provider = std::move(provider);
        entry.request = std::move(request);
        entry.source = std::move(source);
        entry.log = log_;
        try {
            entry.thread = std::thread([this, &entry] { run(entry); });
        } catch (const std::system_error&) {
            entry.result.answer.error = "The system has no more threads for a request. Try again later.";
            entry.finished = true;
        }
    }

    /// Tells the request to stop. Its result never arrives.
    void cancel(std::uint64_t generation) {
        for (Entry& entry : entries_)
            if (entry.result.generation == generation) {
                entry.isWanted = false;
                entry.token.cancel();
            }
    }

    std::vector<RequestResult> takeResults() {
        std::vector<RequestResult> results;
        for (auto entry = entries_.begin(); entry != entries_.end();) {
            if (!isFinished(*entry)) {
                ++entry;
                continue;
            }
            if (entry->thread.joinable())
                entry->thread.join(); // it has no more work
            if (entry->isWanted)
                results.push_back(std::move(entry->result));
            entry = entries_.erase(entry);
        }
        return results;
    }

private:
    struct Entry { // a list, so that its address stays
        RequestResult result;
        std::shared_ptr<ModelProvider> provider;
        ModelRequest request;
        RequestSource source;
        std::shared_ptr<RequestLog> log; // can be null
        CancelToken token;
        bool isWanted = true;  // message thread
        bool finished = false; // with mutex_
        std::thread thread;
    };

    void run(Entry& entry) {
        const auto number =
            entry.log != nullptr ? entry.log->begin(entry.source, *entry.provider, entry.request) : 0;
        ModelAnswer answer = send(entry);
        if (entry.log != nullptr)
            entry.log->finish(number, *entry.provider, answer, entry.token.isCancelled());
        const std::lock_guard lock(mutex_);
        entry.result.answer = std::move(answer);
        entry.finished = true;
    }

    /// Never throws: a problem in a provider becomes the error of the answer.
    static ModelAnswer send(Entry& entry) {
        ModelAnswer answer;
        try {
            answer = entry.provider->send(entry.request, entry.token);
        } catch (const std::exception& e) {
            answer = {{}, std::string("The model provider had an error: ") + e.what() + ".", {}};
        } catch (...) {
            answer = {{}, "The model provider had an unknown error.", {}};
        }
        if (answer.error.empty() && answer.text.empty())
            answer.error = "The model gave an empty answer.";
        return answer;
    }

    bool isFinished(const Entry& entry) const {
        const std::lock_guard lock(mutex_);
        return entry.finished;
    }

    std::shared_ptr<RequestLog> log_; // message thread
    mutable std::mutex mutex_;
    std::list<Entry> entries_;
};

} // namespace octet
