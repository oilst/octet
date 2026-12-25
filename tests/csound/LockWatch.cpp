// The test program defines the lock functions of pthread. The code in the static Csound library then calls
// these functions. They count the call and continue with the function of the system.
#include "LockWatch.h"
#include <atomic>

#if defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
#define OCTET_SANITIZER 1
#endif
#endif

#if defined(__APPLE__) && !defined(OCTET_SANITIZER)
#include <dlfcn.h>
#include <pthread.h>

namespace {

std::atomic<pthread_t> watchedThread{nullptr};
std::atomic<int> lockCount{0};

void count() {
    if (pthread_self() == watchedThread.load(std::memory_order_relaxed))
        lockCount.fetch_add(1, std::memory_order_relaxed);
}

template <typename Function> Function systemFunction(const char* name) {
    return reinterpret_cast<Function>(dlsym(RTLD_NEXT, name));
}

} // namespace

extern "C" int pthread_mutex_lock(pthread_mutex_t* mutex) {
    static const auto next = systemFunction<int (*)(pthread_mutex_t*)>("pthread_mutex_lock");
    count();
    return next(mutex);
}

extern "C" int pthread_mutex_trylock(pthread_mutex_t* mutex) {
    static const auto next = systemFunction<int (*)(pthread_mutex_t*)>("pthread_mutex_trylock");
    count();
    return next(mutex);
}

namespace octet::test {

LockWatch::LockWatch() {
    lockCount = 0;
    watchedThread = pthread_self();
}
LockWatch::~LockWatch() {
    watchedThread = nullptr;
}
bool LockWatch::works() {
    const LockWatch watch;
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mutex);
    pthread_mutex_unlock(&mutex);
    return locks() == 1;
}
int LockWatch::locks() {
    return lockCount;
}

} // namespace octet::test

#else

namespace octet::test {

LockWatch::LockWatch() = default;
LockWatch::~LockWatch() = default;
bool LockWatch::works() {
    return false;
}
int LockWatch::locks() {
    return 0;
}

} // namespace octet::test

#endif
