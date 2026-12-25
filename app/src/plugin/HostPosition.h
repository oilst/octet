// Reads the position of the host (requirements H1, H2).
#pragma once
#include "octet/core/Engine.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>

namespace octet {

struct HostPosition {
    Transport transport;
    bool hasTempo = false; // false: the transport has the replacement tempo
};

/// Empty if there is no play head, or if it gives neither a tempo nor a musical position.
/// `replacementTempo` is used if the host gives a position without a tempo.
std::optional<HostPosition> readHostPosition(juce::AudioPlayHead*, double sampleRate,
                                             double replacementTempo) noexcept;

} // namespace octet
