// The test program defines fopen, in the same way as LockWatch.cpp defines the lock functions.
#include "FileCallGate.h"
#include <atomic>
#include <cstdio>
#include <dlfcn.h>
#include <pthread.h>

namespace {

std::atomic<bool> isClosed{false};
std::atomic<int> numHeld{0};
std::atomic<int> numCompleted{0};
std::atomic<pthread_t> testThread{nullptr};

} // namespace

extern "C" FILE* fopen(const char* path, const char* mode) {
    static const auto next = reinterpret_cast<FILE* (*)(const char*, const char*)>(dlsym(RTLD_NEXT, "fopen"));
    if (!isClosed || pthread_self() == testThread.load())
        return next(path, mode);
    ++numHeld;
    isClosed.wait(true);
    auto* file = next(path, mode);
    ++numCompleted;
    return file;
}

namespace octet::test {

FileCallGate::FileCallGate() {
    testThread = pthread_self();
    numHeld = numCompleted = 0;
    isClosed = true;
}
void FileCallGate::open() {
    isClosed = false;
    isClosed.notify_all();
}
int FileCallGate::held() {
    return numHeld;
}
int FileCallGate::completed() {
    return numCompleted;
}

} // namespace octet::test
