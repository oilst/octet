// The key, the pitch classes, the noise share and the bands of the clip.
#pragma once
#include "clip_signal.h"

namespace octet::analysis {

/// Fills the members for the key, the noise share and the bands.
void measureTonality(std::span<const double> samples, ClipMeasurements&, Cancelled);

} // namespace octet::analysis
