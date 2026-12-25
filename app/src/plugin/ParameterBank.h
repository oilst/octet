// All 128 host parameters, and the exchange of values between them and the session (requirements H5, K4, K5).
#pragma once
#include "plugin/TrackParameter.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace octet {

/// There is no feedback loop, because each direction has its own entry:
/// host -> setValue() -> applyHostChanges() -> controller, and controller -> followSession() or followValue()
/// -> notifyHost().
class ParameterBank {
public:
    /// Adds one parameter group for each slot. The processor owns the parameters.
    explicit ParameterBank(juce::AudioProcessor&);

    TrackParameter& at(int slot, TrackParameter::Param) const;

    /// Audio thread, wait-free. Automation acts on the engine in the same block, also in an offline bounce.
    void pushTo(Engine&) const noexcept;

    // With the session lock.
    void applyHostChanges(SessionController&);
    void followSession(const Session&);
    /// Takes one value directly after the controller changed it, before the engine gets the new instrument.
    /// If not, pushTo() writes the old value to the engine again. The value has the unit of
    /// onParameterChanged.
    void followValue(int slot, TrackParameter::Param, float value) noexcept;

    // Without the session lock.
    void notifyHost();
    /// True once after a knob got a new name, range or unit.
    bool takeDescriptionChange() noexcept { return descriptionChanged_.exchange(false); }

private:
    static constexpr std::size_t kPerSlot = 8;
    using SlotParameters = std::array<TrackParameter*, kPerSlot>;

    std::array<SlotParameters, kMaxTracks> slots_{};
    std::atomic<std::uint32_t> usedSlots_{0};
    std::atomic<bool> descriptionChanged_{false};
};

} // namespace octet
