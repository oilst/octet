// The test program defines pread, in the same way as LockWatch.cpp defines the lock functions.
#include "FileReadHook.h"
#include <atomic>
#include <cerrno>
#include <chrono>
#include <dlfcn.h>
#include <mutex>
#include <unistd.h>
#include <utility>

namespace {

std::mutex mutex;
octet::test::FileReadHook::Action action; // empty: no hook
std::atomic<int> numReads{0};

octet::test::FileReadHook::Action currentAction() {
    const std::lock_guard lock(mutex);
    return action;
}

} // namespace

extern "C" ssize_t pread(int handle, void* out, size_t numBytes, off_t position) {
    static const auto next =
        reinterpret_cast<ssize_t (*)(int, void*, size_t, off_t)>(dlsym(RTLD_NEXT, "pread"));
    if (const auto hook = currentAction())
        if (const int error = hook(++numReads); error != 0) {
            errno = error;
            return -1;
        }
    return next(handle, out, numBytes, position);
}

namespace octet::test {

FileReadHook::FileReadHook(Action newAction) {
    const std::lock_guard lock(mutex);
    numReads = 0;
    action = std::move(newAction);
}
FileReadHook::~FileReadHook() {
    const std::lock_guard lock(mutex);
    action = nullptr;
}
int FileReadHook::reads() {
    return numReads;
}

HeldReads::HeldReads(int first)
    : hook_([this, first, isOpened = isOpened_](int number) {
          if (number == first)
              held_.set_value();
          if (number >= first)
              isOpened.wait();
          return 0;
      }) {}
bool HeldReads::waitForRead() {
    return held_.get_future().wait_for(std::chrono::seconds(10)) == std::future_status::ready;
}
void HeldReads::open() {
    if (!std::exchange(isOpen_, true))
        opened_.set_value();
}

} // namespace octet::test
