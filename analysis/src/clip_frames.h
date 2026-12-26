// The short frames of the clip: the level, the spectral centre and the flux each 10 ms.
#pragma once
#include "clip_signal.h"
#include <array>

namespace octet::analysis {

/// Each list has one value for each frame. The middle of the frame n is the sample n * kHop.
struct ShortFrames {
    std::vector<double> level; // RMS
    std::vector<bool> isLoud;  // less than 30 dB below the loudest frame
    std::vector<double> centre; // Hz, the spectral centre
    /// The sum of the increases of log(1 + 100 * magnitude), divided by the number of bins. A band with few
    /// bins has thus the same weight as a wide one.
    std::vector<double> flux;
    std::array<std::vector<double>, 3> bandFlux; // below 200 Hz, 200 to 2000 Hz, and above

    std::size_t size() const { return level.size(); }
};

/// True for each level that is less than 30 dB below the highest one.
std::vector<bool> findLoud(const std::vector<double>& levels);

/// `samples` must have the highest value 1, so that the flux does not depend on the level of the clip.
ShortFrames measureShortFrames(std::span<const double> samples, Cancelled);

/// The frames in which a sound starts, ascending.
std::vector<std::size_t> findOnsets(const ShortFrames&);

} // namespace octet::analysis
