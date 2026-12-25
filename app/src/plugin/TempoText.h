// The tempo as text, for the header and for the name of a recording.
#pragma once
#include <cmath>
#include <juce_core/juce_core.h>

namespace octet {

/// With one decimal, only if the tempo is not whole: "120" or "97.3".
inline juce::String tempoNumber(double tempo) {
    const bool isWhole = std::abs(tempo - std::round(tempo)) < 0.05;
    return juce::String(tempo, isWhole ? 0 : 1);
}

} // namespace octet
