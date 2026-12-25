// Runs work that needs more stack than a normal thread has.
#pragma once
#include <functional>

namespace octet::csound {

/// Runs the work on a new thread with a stack of 8 MB and waits for it. Exceptions go to the caller.
/// Throws std::system_error if the system gives no thread.
void runOnLargeStack(const std::function<void()>& work);

} // namespace octet::csound
