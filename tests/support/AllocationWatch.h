// Counts the calls of the system allocator on one thread (H7). It uses the hook malloc_logger of macOS.
//
// A sanitizer replaces malloc, so the hook then sees nothing. On other systems there is no hook. In both
// cases AllocationWatch::kWorks is false and all counts are 0.
#pragma once
#include <atomic>
#include <cstdint>

#if defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
#define OCTET_SANITIZER 1
#endif
#endif

#if defined(__APPLE__) && !defined(OCTET_SANITIZER)
#include <pthread.h>
extern "C" void (*malloc_logger)(std::uint32_t type, std::uintptr_t, std::uintptr_t, std::uintptr_t,
                                 std::uintptr_t, std::uint32_t);

namespace octet::test {

/// Watches the thread that makes this object, until stop() or the destructor. Only one object can exist at a
/// time.
class AllocationWatch {
public:
    static constexpr bool kWorks = true;

    AllocationWatch() {
        allocations_ = 0;
        frees_ = 0;
        thread_ = pthread_self();
        malloc_logger = count;
    }
    ~AllocationWatch() { stop(); }
    AllocationWatch(const AllocationWatch&) = delete;
    AllocationWatch& operator=(const AllocationWatch&) = delete;

    /// The counts stay after the stop.
    void stop() {
        malloc_logger = nullptr;
        thread_ = nullptr;
    }
    static int allocations() { return allocations_; }
    static int frees() { return frees_; }
    static int calls() { return allocations_ + frees_; }

private:
    // thread_local allocates at its first use. Thus the hook compares the thread identifier.
    static void count(std::uint32_t type, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t,
                      std::uint32_t) {
        constexpr std::uint32_t kAllocate = 2;
        constexpr std::uint32_t kFree = 4;
        if (pthread_self() != thread_.load(std::memory_order_relaxed))
            return;
        if ((type & kAllocate) != 0)
            allocations_.fetch_add(1, std::memory_order_relaxed);
        if ((type & kFree) != 0)
            frees_.fetch_add(1, std::memory_order_relaxed);
    }

    static inline std::atomic<pthread_t> thread_{nullptr};
    static inline std::atomic<int> allocations_{0};
    static inline std::atomic<int> frees_{0};
};

} // namespace octet::test

#else

namespace octet::test {

class AllocationWatch {
public:
    static constexpr bool kWorks = false;
    AllocationWatch() {}
    ~AllocationWatch() {}
    AllocationWatch(const AllocationWatch&) = delete;
    AllocationWatch& operator=(const AllocationWatch&) = delete;
    void stop() {}
    static int allocations() { return 0; }
    static int frees() { return 0; }
    static int calls() { return 0; }
};

} // namespace octet::test

#endif
