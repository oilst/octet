// Measures an audio clip and writes it as a WAV file (F5). Pure functions for any thread except the audio
// thread. The same input always gives the same result.
#pragma once
#include "octet/core/AudioReference.h"
#include <atomic>
#include <span>
#include <string>

namespace octet {

inline constexpr double kClipSampleRate = 44100.0;

/// The clip has kClipSampleRate. For a mono file, both spans are the same. A clip with silence only, with 0
/// samples or with samples that are not numbers also gives finite values. A clip of 30 seconds needs about
/// 0.25 seconds.
///
/// If `*cancelled` becomes true, the function returns in some milliseconds, and the result has no use.
ClipMeasurements measureClip(std::span<const float> left, std::span<const float> right,
                             const std::atomic<bool>* cancelled = nullptr);

/// The clip for AudioClip::wav: PCM, 16 bits, mono, 44.1 kHz. It has only the chunks "fmt " and "data", so it
/// has no tags. Samples above 1.0 are cut.
std::string makeClipWav(std::span<const float> left, std::span<const float> right);

} // namespace octet
