// The mono mix that all measurements use, and small functions for it.
#pragma once
#include "octet/analysis/ClipAnalysis.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace octet::analysis {

inline constexpr std::size_t kHop = 441; // the step of all short frames
inline constexpr double kFramesPerSecond = kClipSampleRate / static_cast<double>(kHop);

using Cancelled = const std::atomic<bool>*;
inline bool isCancelled(Cancelled cancelled) {
    return cancelled != nullptr && cancelled->load(std::memory_order_relaxed);
}

/// A float file can have samples that are not numbers, or very large ones. Their squares must stay finite.
inline double cleanSample(float sample) {
    constexpr float kHighest = 100.0f;
    return std::isfinite(sample) ? static_cast<double>(std::clamp(sample, -kHighest, kHighest)) : 0.0;
}

inline double toDecibels(double amplitude, double lowest) {
    return amplitude > 0.0 ? std::max(lowest, 20.0 * std::log10(amplitude)) : lowest;
}

/// The value at this part (0..1) of the sorted list. 0 for an empty list.
inline double percentile(std::vector<double> values, double part) {
    if (values.empty())
        return 0.0;
    const auto index = static_cast<std::ptrdiff_t>(part * static_cast<double>(values.size() - 1) + 0.5);
    std::nth_element(values.begin(), values.begin() + index, values.end());
    return values[static_cast<std::size_t>(index)];
}
inline double median(std::vector<double> values) {
    return percentile(std::move(values), 0.5);
}

/// The place of the highest point between samples, from -0.5 to 0.5, for a peak at `middle`.
inline double peakOffset(double before, double middle, double after) {
    const double curve = before - 2.0 * middle + after;
    return curve < 0.0 ? std::clamp(0.5 * (before - after) / curve, -0.5, 0.5) : 0.0;
}

/// Puts `size` samples around `centre` into `out`. Samples outside of the clip are 0.
inline void copyAround(std::span<const double> samples, std::ptrdiff_t centre, std::span<double> out) {
    const std::ptrdiff_t first = centre - static_cast<std::ptrdiff_t>(out.size() / 2);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::ptrdiff_t index = first + static_cast<std::ptrdiff_t>(i);
        const bool isInside = index >= 0 && index < static_cast<std::ptrdiff_t>(samples.size());
        out[i] = isInside ? samples[static_cast<std::size_t>(index)] : 0.0;
    }
}

} // namespace octet::analysis
