// Stops work that waits on a different thread, for example a network request (requirement G10).
#pragma once
#include <functional>
#include <mutex>
#include <utility>

namespace octet {

/// One token belongs to one request. All functions can be called from any thread.
class CancelToken {
public:
    CancelToken() = default;
    CancelToken(const CancelToken&) = delete;
    CancelToken& operator=(const CancelToken&) = delete;

    /// Calls the function that waits in a Scope. More calls do nothing.
    void cancel() {
        const std::lock_guard lock(mutex_);
        if (std::exchange(cancelled_, true))
            return;
        if (wake_)
            wake_();
    }
    bool isCancelled() const {
        const std::lock_guard lock(mutex_);
        return cancelled_;
    }

    /// While it exists, cancel() calls `wake`, which must stop the wait of the current thread. If the token
    /// is already cancelled, the constructor calls it. After the destructor returns, no call runs. `wake`
    /// must be short, and it must not use the token. A token has one Scope at a time.
    class Scope {
    public:
        Scope(CancelToken& token, std::function<void()> wake) : token_(token) {
            const std::lock_guard lock(token_.mutex_);
            token_.wake_ = std::move(wake);
            if (token_.cancelled_ && token_.wake_)
                token_.wake_();
        }
        ~Scope() {
            const std::lock_guard lock(token_.mutex_);
            token_.wake_ = nullptr;
        }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        CancelToken& token_;
    };

private:
    mutable std::mutex mutex_;
    bool cancelled_ = false;
    std::function<void()> wake_;
};

} // namespace octet
