// The notes of a clip with one voice, and the harmonics of its loudest note.
#pragma once
#include "clip_frames.h"

namespace octet::analysis {

/// Fills the notes, their confidence and the harmonics.
void measureNotes(std::span<const double> samples, const ShortFrames&, const std::vector<std::size_t>& onsets,
                  ClipMeasurements&, Cancelled);

} // namespace octet::analysis
