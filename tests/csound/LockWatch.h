// Counts the mutex locks of one thread (H7).
#pragma once

namespace octet::test {

/// Watches the thread that makes this object, until the destructor. Only one object can exist at a time.
class LockWatch {
public:
    LockWatch();
    ~LockWatch();
    LockWatch(const LockWatch&) = delete;
    LockWatch& operator=(const LockWatch&) = delete;

    /// False if this build has no hook. All counts are then 0.
    static bool works();
    static int locks();
};

} // namespace octet::test
