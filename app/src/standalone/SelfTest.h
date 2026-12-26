// The developer option --self-test of the standalone app: plays for some seconds, prints a result and quits.
//
//     GrooveLM.app/Contents/MacOS/GrooveLM [session.groovelm] --self-test
//
// The exit code is 0 if the audio device ran, the position moved and the session made sound.
#pragma once
#include "plugin/PluginProcessor.h"
#include <iostream>

namespace octet {

class SelfTest final : private juce::Timer {
public:
    static constexpr const char* kOption = "--self-test";

    SelfTest(PluginProcessor& processor, std::function<void(int exitCode)> onEnd)
        : processor_(processor), onEnd_(std::move(onEnd)) {
        startTimerHz(kUpdatesPerSecond);
    }

private:
    static constexpr int kUpdatesPerSecond = 50;
    static constexpr int kStartUpdate = kUpdatesPerSecond; // the device gets one second to start
    static constexpr int kEndUpdate = 6 * kUpdatesPerSecond;

    void timerCallback() override {
        if (++updates_ == kStartUpdate) {
            firstBlock_ = processor_.blockCount();
            processor_.transport().play();
        }
        // The editor also takes peaks, so this sees only a part of them. That is sufficient.
        peak_ = juce::jmax(peak_, processor_.engine().takeMainPeak());
        if (updates_ < kEndUpdate)
            return;
        stopTimer();
        const auto blocks = processor_.blockCount() - firstBlock_;
        const double beat = processor_.engine().playPosition();
        processor_.transport().stop();
        const bool passed = blocks > 0 && beat > 1.0 && peak_ > 0.0f;
        std::cout << (passed ? "Self-test passed" : "Self-test failed") << ": " << blocks << " blocks at "
                  << processor_.getSampleRate() << " Hz, beat " << beat << ", peak " << peak_ << std::endl;
        onEnd_(passed ? 0 : 1);
    }

    PluginProcessor& processor_;
    std::function<void(int)> onEnd_;
    int updates_ = 0;
    std::uint32_t firstBlock_ = 0;
    float peak_ = 0.0f;
};

} // namespace octet
