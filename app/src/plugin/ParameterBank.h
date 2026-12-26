// All 320 host parameters, and the exchange of values between them and the session (requirements H5, K4, K5).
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
    /// Adds two parameter groups for each slot: the first 8 parameters of all slots, and after them the knobs
    /// 5 to 16. The processor owns the parameters.
    ///
    /// Rule for K5: never remove a parameter, never change an id, and never insert a parameter before an old
    /// one. Each new set gets the next version hint and its own groups at the end.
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
    static constexpr std::size_t kPerSlot = static_cast<std::size_t>(TrackParameter::Param::knob16) + 1;
    using SlotParameters = std::array<TrackParameter*, kPerSlot>;

    void addGroup(juce::AudioProcessor&, int slot, const juce::String& id, const juce::String& name,
                  TrackParameter::Param first, TrackParameter::Param last);

    std::array<SlotParameters, kMaxTracks> slots_{};
    std::atomic<std::uint32_t> usedSlots_{0};
    std::atomic<bool> descriptionChanged_{false};
};

} // namespace octet
