// A clock for the overload protection of the engine. Only the test moves it, so the tests do not depend on
// the speed of the computer.
#pragma once
#include <atomic>
#include <cstdint>

namespace octet::test {

/// One clock for the test program: Engine::Clock is a plain function.
struct FakeClock {
    static std::int64_t now() noexcept { return time_.load(std::memory_order_relaxed); }
    static void moveSeconds(double seconds) noexcept {
        time_.fetch_add(static_cast<std::int64_t>(seconds * 1e9), std::memory_order_relaxed);
    }

private:
    static inline std::atomic<std::int64_t> time_{0};
};

} // namespace octet::test
