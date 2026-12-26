// One host parameter of a slot (requirements H5, K5). The id never changes. The shown name follows the knob
// label.
#pragma once
#include "octet/core/SessionController.h"
#include <atomic>
#include <bit>
#include <cstdint>
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <string>

namespace octet {

class TrackParameter final : public juce::AudioProcessorParameterWithID {
public:
    using Param = SessionController::Param;

    TrackParameter(int slot, Param);

    int slot() const noexcept { return slot_; }
    Param kind() const noexcept { return kind_; }

    // --- host, any thread ---
    float getValue() const override { return valueOf(state_.load(std::memory_order_acquire)); }
    /// Only the host calls this function. The session gets the value later, from takeHostChange().
    void setValue(float newValue) override;
    float getDefaultValue() const override { return default_.load(std::memory_order_relaxed); }
    juce::String getName(int maximumLength) const override;
    juce::String getText(float normalisedValue, int maximumLength) const override;
    float getValueForText(const juce::String&) const override;
    int getNumSteps() const override;
    bool isDiscrete() const override { return isSwitch(); }
    bool isBoolean() const override { return isSwitch(); }

    // --- session side, called with the session lock ---
    /// The value that the host set since the last call.
    std::optional<float> takeHostChange() noexcept;
    /// Takes the value of the session. A host change that the session does not know yet wins. The host gets
    /// the value later, from notifyHostIfChanged().
    void followSession(float value) noexcept;
    /// Takes the range, the unit and the name for the host. The name comes without the number of the track,
    /// and it can be empty. Null: the sound does not have this knob. Returns true if the host must read the
    /// name again.
    bool describeKnob(const Knob*, const std::string& hostName = {});

    // --- session side. Call it without the session lock: a host can answer with a call to the plugin. ---
    void notifyHostIfChanged();
    /// While the user holds the control, values from the host are ignored, because a host can send old
    /// values back late.
    void beginUserGesture();
    void endUserGesture();

private:
    bool isSwitch() const noexcept { return kind_ == Param::mute || kind_ == Param::solo; }
    bool isKnob() const noexcept { return kind_ >= Param::knob1; }

    // The value and the mark "the host changed it" are in one word. Two steps would leave a moment in which
    // the session sees the new value without the mark and replaces it.
    static constexpr std::uint64_t kHostMark = std::uint64_t{1} << 32;
    static float valueOf(std::uint64_t state) noexcept {
        return std::bit_cast<float>(static_cast<std::uint32_t>(state));
    }
    static std::uint64_t stateOf(float value) noexcept { return std::bit_cast<std::uint32_t>(value); }
    static bool isFromHost(std::uint64_t state) noexcept { return (state & kHostMark) != 0; }

    const int slot_;
    const Param kind_;
    std::atomic<std::uint64_t> state_;
    std::atomic<float> default_;
    std::atomic<bool> heldByUser_{false};
    std::atomic<bool> mustNotify_{false};

    // The audio thread never uses the knob description, so this lock is safe.
    juce::CriticalSection knobLock_;
    std::optional<Knob> knob_;
    std::string hostName_;
};

} // namespace octet
