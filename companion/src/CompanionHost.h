// The server and the tool of the companion app, without an interface. The message thread never waits for it,
// except in stop().
#pragma once
#include "ObservedTool.h"
#include "octet/agent/CompanionServer.h"
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace octet {

struct CompanionState {
    CompanionServer::Snapshot server;
    bool isStarting = false;
    std::string problem;            // why the server does not run, or empty
    bool isServedElsewhere = false; // the standalone app has the server, so this app has no work
    bool isToolInstalled = false;
    std::string toolVersion;
    bool wasToolExamined = false; // false: `server.tool` has no meaning yet
    bool isChecking = false;      // a check that the user wants is not complete
};

class CompanionHost {
public:
    /// Tests give a socket and a tool, so that they never use those of the user. An empty `tool` means that
    /// the app looks for it.
    CompanionHost(std::string socketPath, std::string tool);
    ~CompanionHost(); // calls stop()

    // --- message thread ---
    /// Starts the server if it does not run, or looks at the tool again. Returns at once.
    void check();
    /// The same start, but the window does not show it, because the app calls it again and again while the
    /// standalone app has the server.
    void tryToTakeOver();
    /// Cancels the requests and stops their tools. This takes about a second at most.
    void stop();
    CompanionState state() const;

private:
    void startOnThread(bool isShown);
    void start();

    const std::shared_ptr<ObservedTool> tool_;
    CompanionServer server_;
    std::uint64_t wantedLook_ = 0; // the user waits for the end of this look
    std::thread starter_;
    mutable std::mutex mutex_; // for the members below
    bool isStarting_ = false;
    bool isStartShown_ = false;
    std::string problem_;
};

} // namespace octet
