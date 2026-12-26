// The attack and the decay of the sounds in the clip.
#pragma once
#include "clip_signal.h"

namespace octet::analysis {

/// Fills the attack, the decay and their confidence. The onsets are frames.
void measureEnvelope(std::span<const double> samples, const std::vector<std::size_t>& onsets,
                     ClipMeasurements&);

} // namespace octet::analysis
