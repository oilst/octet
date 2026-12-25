#include "SelfTest.h"
#include "octet/agent/AgentProvider.h"
#include <iostream>
#include <juce_events/juce_events.h>
#include <utility>

namespace octet {
namespace {

int fail(const std::string& reason) {
    std::cout << "Self-test failed: " << reason << std::endl;
    return 1;
}

} // namespace

SelfTest::SelfTest(CompanionHost& host, std::string socketPath, std::function<void(int)> onEnd)
    : host_(host) {
    host_.check();
    thread_ = std::thread([this, path = std::move(socketPath), end = std::move(onEnd)] {
        const int exitCode = run(path);
        juce::MessageManager::callAsync([end, exitCode] { end(exitCode); });
    });
}

SelfTest::~SelfTest() {
    stop_.cancel();
    if (thread_.joinable())
        thread_.join();
}

int SelfTest::run(const std::string& socketPath) {
    CompanionState state = host_.state();
    while (state.isStarting && !stop_.isCancelled()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        state = host_.state();
    }
    if (!state.server.running)
        return fail(state.isServedElsewhere ? CompanionServer::kServedElsewhere : state.problem);
    AgentProvider provider(socketPath);
    provider.refresh(stop_);
    state = host_.state();
    if (provider.status() != state.server.tool)
        return fail("The plugin side has a different state. " + provider.status().message);
    std::cout << "Self-test passed: " << provider.name() << ", version "
              << (state.toolVersion.empty() ? "not known" : state.toolVersion) << ", "
              << name(provider.status().state) << ", " << provider.models().size() - 1 << " models. "
              << provider.status().message << std::endl;
    return 0;
}

} // namespace octet
