// The developer option --self-test: starts the server, asks it as the plugin does, prints a result and quits.
#pragma once
#include "CompanionHost.h"
#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace octet {

/// The exit code is 0 if the plugin side gets the state that the tool has.
class SelfTest {
public:
    /// Calls `onEnd` on the message thread.
    SelfTest(CompanionHost&, std::string socketPath, std::function<void(int exitCode)> onEnd);
    ~SelfTest();

private:
    int run(const std::string& socketPath);

    CompanionHost& host_;
    CancelToken stop_;
    std::thread thread_;
};

} // namespace octet
