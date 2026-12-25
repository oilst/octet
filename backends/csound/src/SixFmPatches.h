// The sounds of syn_sixfm (F8). They are own work: the patches of the original have an unclear origin.
#pragma once
#include <algorithm> // patch.h uses it
#include <array>

#include "plaits/dsp/fm/patch.h"

namespace octet::csound {

inline constexpr int kSixFmPatchCount = 32;

/// Makes the patches at the first call, so call it before the audio thread needs them.
const std::array<plaits::fm::Patch, kSixFmPatchCount>& sixFmPatches();

} // namespace octet::csound
