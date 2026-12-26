// The tempo and the accents of the clip.
#pragma once
#include "clip_frames.h"

namespace octet::analysis {

/// Fills the tempo, its confidence and the accents.
void measureRhythm(const ShortFrames&, const std::vector<std::size_t>& onsets, ClipMeasurements&);

} // namespace octet::analysis
