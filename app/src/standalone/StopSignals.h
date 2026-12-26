// The signals that ask a program to stop, for example from `kill` or from Control-C in Terminal.
#pragma once
#include <dispatch/dispatch.h>
#include <functional>
#include <vector>

namespace octet {

/// While it exists, these signals do not end the program at once. So it can stop its tools first. Force Quit
/// (SIGKILL) has no such protection.
class StopSignals {
public:
    /// Calls `onStop` on the message thread.
    explicit StopSignals(std::function<void()> onStop);
    StopSignals(const StopSignals&) = delete;
    StopSignals& operator=(const StopSignals&) = delete;
    ~StopSignals();

private:
    std::function<void()> onStop_;
    std::vector<dispatch_source_t> sources_;
};

} // namespace octet
