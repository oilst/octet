// A transport for tests. The test decides each reply, and how its body is cut. No network and no sleeps.
#pragma once
#include "octet/http/HttpTransport.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace octet::test {

/// Threads wait at it until the test opens it.
class Barrier {
public:
    void open() {
        {
            const std::lock_guard lock(mutex_);
            isOpen_ = true;
        }
        changed_.notify_all();
    }
    void pass() {
        std::unique_lock lock(mutex_);
        ++arrivals_;
        changed_.notify_all();
        changed_.wait(lock, [&] { return isOpen_; });
    }
    /// False after ten seconds.
    bool waitForArrivals(int count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, std::chrono::seconds(10), [&] { return arrivals_ >= count; });
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool isOpen_ = false;
    int arrivals_ = 0;
};

struct FakeReply {
    int status = 200;
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string error;
    bool isEndless = false; // after the body, it waits until the token is cancelled
};

class FakeTransport : public HttpTransport {
public:
    void add(FakeReply reply) {
        const std::lock_guard lock(mutex_);
        replies_.push_back(std::move(reply));
    }
    /// The body arrives in pieces of this size.
    void setPieceSize(std::size_t bytes) {
        const std::lock_guard lock(mutex_);
        pieceSize_ = bytes;
    }
    std::vector<HttpRequest> requests() const {
        const std::lock_guard lock(mutex_);
        return requests_;
    }
    /// The number of bytes that the provider accepted before it stopped the last reply.
    std::size_t sentBytes() const {
        const std::lock_guard lock(mutex_);
        return sentBytes_;
    }
    /// Waits until this number of replies wait for their token. False after ten seconds.
    bool waitForWaiting(int count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, std::chrono::seconds(10), [&] { return waiting_ >= count; });
    }

    HttpResponse send(const HttpRequest& request, const std::function<void(std::string_view)>& onData,
                      CancelToken& token) override {
        FakeReply reply{0, {}, {}, "The test has no reply for this request.", false};
        std::size_t pieceSize = 0;
        {
            const std::lock_guard lock(mutex_);
            requests_.push_back(request);
            pieceSize = pieceSize_;
            sentBytes_ = 0;
            if (!replies_.empty()) {
                reply = std::move(replies_.front());
                replies_.pop_front();
            }
        }
        for (std::size_t at = 0; at < reply.body.size() && !token.isCancelled(); at += pieceSize) {
            const std::string piece = reply.body.substr(at, pieceSize); // its own memory, for the sanitizer
            onData(piece);
            const std::lock_guard lock(mutex_);
            sentBytes_ += piece.size();
        }
        if (reply.isEndless)
            waitForCancel(token);
        if (token.isCancelled())
            return {0, "The fake transport stopped.", {}};
        return {reply.status, reply.error, reply.headers};
    }

private:
    void waitForCancel(CancelToken& token) {
        bool isCancelled = false;
        const CancelToken::Scope scope(token, [&] {
            {
                const std::lock_guard lock(mutex_);
                isCancelled = true;
            }
            changed_.notify_all();
        });
        std::unique_lock lock(mutex_);
        ++waiting_;
        changed_.notify_all();
        changed_.wait(lock, [&] { return isCancelled; });
        --waiting_;
    }

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<FakeReply> replies_;
    std::vector<HttpRequest> requests_;
    std::size_t pieceSize_ = 1'000'000;
    std::size_t sentBytes_ = 0;
    int waiting_ = 0;
};

} // namespace octet::test
