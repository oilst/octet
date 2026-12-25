// The pitch and the frequency ratios of the modules from Plaits (F8).
#pragma once
#include "ModuleRunner.h"
#include "plaits/resources.h"

namespace octet::csound {

/// The MIDI note for an engine. The engines calculate the pitch for a different rate than 48000 Hz, so
/// without the correction each note is 4.6 cents too high.
inline float plaitsNote(double frequency) {
    constexpr double kPitchRate = 47872.34;
    const double corrected = limited(frequency, 1.0, 20000.0) * kPitchRate / 48000.0;
    return static_cast<float>(69.0 + 12.0 * std::log2(corrected / 440.0));
}

/// The position in the table with the frequency ratios of the FM modules, from 0 to 1. The table has steps at
/// the simple ratios, and the result is the end of a step.
inline float ratioPosition(double ratio) {
    const float semitones = static_cast<float>(12.0 * std::log2(limited(ratio, 0.5, 8.0)));
    const float* const table = plaits::lut_fm_frequency_quantizer;
    constexpr int kSize = 128;
    int i = 1;
    while (i < kSize && table[i] < semitones)
        ++i;
    const float step = table[i] - table[i - 1];
    const float fraction = step > 0.0F ? (semitones - table[i - 1]) / step : 0.0F;
    return unit((static_cast<float>(i - 1) + std::clamp(fraction, 0.0F, 1.0F)) / kSize);
}

} // namespace octet::csound
