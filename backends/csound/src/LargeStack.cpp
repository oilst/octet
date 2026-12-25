#include "LargeStack.h"
#include <cstddef>
#include <exception>
#include <system_error>

#ifdef _WIN32
#include <cerrno>
#include <process.h>
#include <windows.h>
#else
#include <pthread.h>
#endif

namespace octet::csound {
namespace {

// The default is 512 KB on macOS.
constexpr std::size_t kStackSize = std::size_t{8} << 20;

struct Job {
    const std::function<void()>& work;
    std::exception_ptr exception;

    void run() noexcept {
        try {
            work();
        } catch (...) {
            exception = std::current_exception();
        }
    }
};

[[noreturn]] void reportNoThread(int code) {
    throw std::system_error(code, std::generic_category(), "the system gives no thread");
}

#ifdef _WIN32

void runOnThread(Job& job) {
    const auto entry = [](void* argument) -> unsigned {
        static_cast<Job*>(argument)->run();
        return 0;
    };
    const auto thread = reinterpret_cast<HANDLE>(_beginthreadex(
        nullptr, static_cast<unsigned>(kStackSize), entry, &job, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr));
    if (thread == nullptr)
        reportNoThread(errno);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
}

#else

void runOnThread(Job& job) {
    pthread_attr_t attributes;
    if (const int code = pthread_attr_init(&attributes); code != 0)
        reportNoThread(code);
    const auto entry = [](void* argument) -> void* {
        static_cast<Job*>(argument)->run();
        return nullptr;
    };
    pthread_t thread{};
    int code = pthread_attr_setstacksize(&attributes, kStackSize);
    if (code == 0)
        code = pthread_create(&thread, &attributes, entry, &job);
    pthread_attr_destroy(&attributes);
    if (code != 0)
        reportNoThread(code);
    pthread_join(thread, nullptr);
}

#endif

} // namespace

void runOnLargeStack(const std::function<void()>& work) {
    Job job{work, nullptr};
    runOnThread(job);
    if (job.exception)
        std::rethrow_exception(job.exception);
}

} // namespace octet::csound
