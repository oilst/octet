// Runs code of the test before each read of an audio file, for example as a slow or a removed volume (F5).
#pragma once
#include <functional>
#include <future>

namespace octet::test {

/// Watches the calls of `pread`. Only the class AudioFile uses it. Only one object can exist at a time.
class FileReadHook {
public:
    /// Runs on the thread that reads, with the number of the read since the constructor, from 1. The result
    /// is 0, or the error that the read gives.
    using Action = std::function<int(int number)>;
    explicit FileReadHook(Action);
    /// Do not call it while a thread is in the action.
    ~FileReadHook();
    FileReadHook(const FileReadHook&) = delete;
    FileReadHook& operator=(const FileReadHook&) = delete;

    static int reads();
};

/// Each read from this number waits until open().
class HeldReads {
public:
    explicit HeldReads(int first = 1);
    ~HeldReads() { open(); }

    /// False if no read waits after 10 seconds.
    bool waitForRead();
    void open();

private:
    std::promise<void> held_;
    std::promise<void> opened_;
    std::shared_future<void> isOpened_{opened_.get_future()};
    bool isOpen_ = false;
    const FileReadHook hook_;
};

} // namespace octet::test
