#include "clip_envelope.h"
#include "clip_frames.h"
#include "clip_notes.h"
#include "clip_rhythm.h"
#include "clip_signal.h"
#include "clip_tonality.h"

namespace octet {
namespace {

using namespace analysis;

double rootMeanSquare(std::span<const double> samples) {
    double sum = 0.0;
    for (const double sample : samples)
        sum += sample * sample;
    return samples.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(samples.size()));
}

/// A constant value has no sound.
void removeMean(std::vector<double>& samples) {
    double mean = 0.0;
    for (const double sample : samples)
        mean += sample / static_cast<double>(samples.size());
    for (double& sample : samples)
        sample -= mean;
}

void measureBrightness(const ShortFrames& frames, ClipMeasurements& result) {
    std::vector<double> centres;
    for (std::size_t i = 0; i < frames.size(); ++i)
        if (frames.isLoud[i])
            centres.push_back(frames.centre[i]);
    result.brightness = median(centres);
    result.lowestBrightness = percentile(centres, 0.1);
    result.highestBrightness = percentile(centres, 0.9);
}

} // namespace

ClipMeasurements measureClip(std::span<const float> left, std::span<const float> right,
                             const std::atomic<bool>* cancelled) {
    const std::size_t numSamples = std::min(left.size(), right.size());
    std::vector<double> samples(numSamples); // the mono mix
    std::vector<double> side(numSamples);
    for (std::size_t i = 0; i < numSamples; ++i) {
        samples[i] = (cleanSample(left[i]) + cleanSample(right[i])) / 2.0;
        side[i] = (cleanSample(left[i]) - cleanSample(right[i])) / 2.0;
    }
    removeMean(samples);
    removeMean(side);
    ClipMeasurements result;
    result.length = static_cast<double>(numSamples) / kClipSampleRate;
    const double middleLevel = rootMeanSquare(samples);
    const double sideLevel = rootMeanSquare(side);
    if (middleLevel + sideLevel > 0.0)
        result.stereoWidth = 100.0 * sideLevel / (middleLevel + sideLevel);
    double highest = 0.0;
    for (const double sample : samples)
        highest = std::max(highest, std::abs(sample));
    result.loudness = toDecibels(middleLevel, kLowestDecibels);
    result.peak = toDecibels(highest, kLowestDecibels);
    constexpr double kSilence = 1e-5; // only the rounding errors of removeMean() are smaller
    if (highest < kSilence)
        return result;

    for (double& sample : samples)
        sample /= highest;
    const ShortFrames frames = measureShortFrames(samples, cancelled);
    if (isCancelled(cancelled))
        return result;
    const std::vector<std::size_t> onsets = findOnsets(frames);
    measureBrightness(frames, result);
    measureRhythm(frames, onsets, result);
    measureTonality(samples, result, cancelled);
    if (!isCancelled(cancelled))
        measureNotes(samples, frames, onsets, result, cancelled);
    measureEnvelope(samples, onsets, result);
    return result;
}

} // namespace octet
