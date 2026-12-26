// Finds a press that is too early to be the answer to a question: the second click of a double-click, or a
// key that repeats. The user did not see the question before such a press.
#pragma once
#include <juce_core/juce_core.h>
#include <utility>

namespace octet {

class EarlyPress {
public:
    /// The question shows now. The user can still hold the Return key that brought it.
    void start(bool isReturnDown) {
        lastPress_ = juce::Time::getMillisecondCounter();
        isReturnHeld_ = isReturnDown;
    }
    /// Call it for each press. It also restarts the time in which a press does not count.
    bool isTooEarly() {
        const auto now = juce::Time::getMillisecondCounter();
        return now - std::exchange(lastPress_, now) < (isReturnHeld_ ? kHeldKeyPause : kPressPause);
    }
    /// Call it after each event of the keyboard.
    void followReturnKey(bool isDown) noexcept { isReturnHeld_ = isReturnHeld_ && isDown; }

private:
    /// Longer than the time between the two clicks of a double-click.
    static constexpr juce::uint32 kPressPause = 500; // milliseconds
    /// Longer than the slowest repeat of a key that the user holds (1.8 seconds in the settings of macOS). A
    /// host can keep the event of the release, so the time must have an end.
    static constexpr juce::uint32 kHeldKeyPause = 2500;

    juce::uint32 lastPress_ = 0;
    bool isReturnHeld_ = false; // since before the question
};

} // namespace octet
