#include "clip_frames.h"
#include "fft.h"

namespace octet::analysis {
namespace {

constexpr std::size_t kWindow = 1024;
constexpr double kHzPerBin = kClipSampleRate / static_cast<double>(kWindow);
constexpr std::array<double, 2> kBandLimits{200.0, 2000.0};

std::size_t bandOf(std::size_t bin) {
    const double frequency = static_cast<double>(bin) * kHzPerBin;
    return frequency < kBandLimits[0] ? 0 : frequency < kBandLimits[1] ? 1 : 2;
}

double centreOf(const std::vector<double>& magnitudes) {
    double sum = 0.0;
    double weighted = 0.0;
    for (std::size_t bin = 1; bin < magnitudes.size(); ++bin) {
        sum += magnitudes[bin];
        weighted += magnitudes[bin] * static_cast<double>(bin) * kHzPerBin;
    }
    return sum > 0.0 ? weighted / sum : 0.0;
}

/// The clip can start in the middle of a sound. This start must not hide the other onsets.
void limitStart(std::vector<double>& flux) {
    constexpr std::size_t kStart = 3;
    if (flux.size() <= kStart)
        return;
    const double highest = *std::max_element(flux.begin() + kStart, flux.end());
    for (std::size_t i = 0; i < kStart; ++i)
        flux[i] = std::min(flux[i], highest);
}

} // namespace

std::vector<bool> findLoud(const std::vector<double>& levels) {
    const double highest = levels.empty() ? 0.0 : *std::max_element(levels.begin(), levels.end());
    const double limit = highest * std::pow(10.0, -30.0 / 20.0);
    std::vector<bool> isLoud;
    isLoud.reserve(levels.size());
    for (const double level : levels)
        isLoud.push_back(level > limit);
    return isLoud;
}

ShortFrames measureShortFrames(std::span<const double> samples, Cancelled cancelled) {
    Spectrum spectrum(kWindow);
    std::vector<double> frame(kWindow);
    std::vector<double> before(kWindow / 2 + 1, 0.0);
    std::array<double, 3> numBins{};
    for (std::size_t bin = 0; bin < before.size(); ++bin)
        ++numBins[bandOf(bin)];
    ShortFrames result;
    for (std::size_t middle = 0; middle < samples.size() && !isCancelled(cancelled); middle += kHop) {
        copyAround(samples, static_cast<std::ptrdiff_t>(middle), frame);
        double energy = 0.0;
        for (const double sample : frame)
            energy += sample * sample;
        const std::vector<double>& magnitudes = spectrum.measure(frame);
        std::array<double, 3> increase{};
        for (std::size_t bin = 0; bin < magnitudes.size(); ++bin) {
            const double level = std::log1p(100.0 * magnitudes[bin]);
            increase[bandOf(bin)] += std::max(0.0, level - before[bin]);
            before[bin] = level;
        }
        result.level.push_back(std::sqrt(energy / static_cast<double>(kWindow)));
        result.centre.push_back(centreOf(magnitudes));
        for (std::size_t band = 0; band < increase.size(); ++band)
            result.bandFlux[band].push_back(increase[band] / numBins[band]);
        result.flux.push_back((increase[0] + increase[1] + increase[2]) / static_cast<double>(before.size()));
    }
    limitStart(result.flux);
    for (std::vector<double>& flux : result.bandFlux)
        limitStart(flux);
    result.isLoud = findLoud(result.level);
    return result;
}

std::vector<std::size_t> findOnsets(const ShortFrames& frames) {
    constexpr std::size_t kPeakReach = 3;  // an onset is the highest value in 70 ms
    constexpr std::size_t kMeanReach = 10; // and higher than the mean of 210 ms
    constexpr double kLowest = 0.01;
    constexpr double kAboveMean = 1.6;
    const std::vector<double>& flux = frames.flux;
    const double highest = flux.empty() ? 0.0 : *std::max_element(flux.begin(), flux.end());
    std::vector<std::size_t> onsets;
    for (std::size_t i = 0; i < flux.size(); ++i) {
        const auto range = [&](std::size_t reach) {
            const std::size_t first = i - std::min(i, reach);
            const std::size_t last = std::min(flux.size(), i + reach + 1);
            return std::span(flux).subspan(first, last - first);
        };
        const auto near = range(kPeakReach);
        // Of equal values, the first one is the onset.
        if (std::max_element(near.begin(), near.end()) - near.begin() !=
            static_cast<std::ptrdiff_t>(std::min(i, kPeakReach)))
            continue;
        const auto around = range(kMeanReach);
        double mean = 0.0;
        for (const double value : around)
            mean += value / static_cast<double>(around.size());
        if (flux[i] > std::max({kLowest, 0.05 * highest, kAboveMean * mean}))
            onsets.push_back(i);
    }
    return onsets;
}

} // namespace octet::analysis
