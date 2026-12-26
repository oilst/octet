#include "clip_tonality.h"
#include "clip_frames.h"
#include "fft.h"

namespace octet::analysis {
namespace {

constexpr std::size_t kWindow = 8192;
constexpr std::size_t kStep = kWindow / 4;
constexpr double kHzPerBin = kClipSampleRate / static_cast<double>(kWindow);
constexpr double kLowestDecibelsOfBand = -90.0;

using Chroma = std::array<double, 12>;

/// How well each pitch class fits in a key, C first (Krumhansl and Kessler).
constexpr Chroma kMajor{6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
constexpr Chroma kMinor{6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};

std::size_t binOf(double frequency) {
    return static_cast<std::size_t>(std::lround(frequency / kHzPerBin));
}

/// Adds each peak of the spectrum from 55 to 2000 Hz to its pitch class. A low peak has more weight, because
/// the high ones are often harmonics, for example the fifth of the note.
void addPeaks(const std::vector<double>& magnitudes, Chroma& chroma) {
    constexpr double kLowestPart = 0.01; // of the highest peak
    const std::size_t last = binOf(2000.0);
    const double limit =
        kLowestPart * *std::max_element(magnitudes.begin(), magnitudes.begin() + static_cast<long>(last));
    for (std::size_t bin = binOf(55.0); bin <= last; ++bin) {
        const double value = magnitudes[bin];
        if (value <= limit || value < magnitudes[bin - 1] || value <= magnitudes[bin + 1])
            continue;
        const double offset = peakOffset(magnitudes[bin - 1], value, magnitudes[bin + 1]);
        const double frequency = (static_cast<double>(bin) + offset) * kHzPerBin;
        const long note = std::lround(69.0 + 12.0 * std::log2(frequency / 440.0));
        chroma[static_cast<std::size_t>(note % 12)] += value / frequency;
    }
}

/// The mean of the spectral flatness in groups of bins. The energy is the weight, so that the result does not
/// depend on the colour of a noise.
double noiseOf(const std::vector<double>& magnitudes) {
    constexpr std::size_t kGroup = 32;
    double flatness = 0.0;
    double energies = 0.0;
    for (std::size_t first = 1; first + kGroup <= magnitudes.size(); first += kGroup) {
        double logarithms = 0.0;
        double sum = 0.0;
        double energy = 0.0;
        for (std::size_t bin = first; bin < first + kGroup; ++bin) {
            logarithms += std::log(magnitudes[bin] + 1e-12);
            sum += magnitudes[bin] + 1e-12;
            energy += magnitudes[bin] * magnitudes[bin];
        }
        constexpr auto kCount = static_cast<double>(kGroup);
        flatness += energy * std::exp(logarithms / kCount) / (sum / kCount);
        energies += energy;
    }
    return energies > 0.0 ? flatness / energies : 0.0;
}

double correlation(const Chroma& chroma, const Chroma& profile, std::size_t root) {
    double chromaMean = 0.0;
    double profileMean = 0.0;
    for (std::size_t i = 0; i < chroma.size(); ++i) {
        chromaMean += chroma[i] / 12.0;
        profileMean += profile[i] / 12.0;
    }
    double product = 0.0;
    double chromaEnergy = 0.0;
    double profileEnergy = 0.0;
    for (std::size_t i = 0; i < chroma.size(); ++i) {
        const double a = chroma[(i + root) % 12] - chromaMean;
        const double b = profile[i] - profileMean;
        product += a * b;
        chromaEnergy += a * a;
        profileEnergy += b * b;
    }
    const double energy = std::sqrt(chromaEnergy * profileEnergy);
    return energy > 0.0 ? product / energy : 0.0;
}

/// Both keys have the same notes, for example A minor and C major.
bool areRelative(const Scale& a, const Scale& b) {
    if (a.type == b.type)
        return false;
    const Scale& minor = a.type == ScaleType::minor ? a : b;
    const Scale& major = a.type == ScaleType::minor ? b : a;
    return (minor.root + 3) % 12 == major.root;
}

void findKey(const Chroma& chroma, ClipMeasurements& result) {
    constexpr double kHighestNoise = 70.0; // percent
    const double highest = *std::max_element(chroma.begin(), chroma.end());
    if (highest <= 0.0 || result.noiseShare > kHighestNoise)
        return;
    struct Candidate {
        Scale key;
        double fit = 0.0;
    };
    std::vector<Candidate> candidates;
    for (int root = 0; root < 12; ++root) {
        const auto index = static_cast<std::size_t>(root);
        candidates.push_back({{root, ScaleType::minor}, correlation(chroma, kMinor, index)});
        candidates.push_back({{root, ScaleType::major}, correlation(chroma, kMajor, index)});
    }
    const auto isWorse = [](const Candidate& a, const Candidate& b) { return a.fit < b.fit; };
    const Candidate best = *std::max_element(candidates.begin(), candidates.end(), isWorse);
    std::erase_if(candidates, [&](const Candidate& other) {
        return other.key == best.key || areRelative(other.key, best.key);
    });
    const double next = std::max_element(candidates.begin(), candidates.end(), isWorse)->fit;
    result.key = best.key;
    result.keyConfidence = best.fit >= 0.7 && best.fit >= next + 0.1 ? Confidence::high
                           : best.fit >= 0.6                          ? Confidence::medium
                                                                      : Confidence::low;
    for (std::size_t i = 0; i < chroma.size(); ++i)
        result.pitchClasses[i] = static_cast<int>(std::lround(9.0 * chroma[i] / highest));
}

/// `energies` has the sum of the squares of all frames for each bin.
void measureBands(const std::vector<double>& energies, ClipMeasurements& result) {
    constexpr std::array<double, 7> kLimits{20.0, 60.0, 200.0, 600.0, 2000.0, 6000.0, 20000.0};
    double highest = 0.0;
    for (std::size_t band = 0; band < result.bands.size(); ++band) {
        double sum = 0.0;
        for (std::size_t bin = binOf(kLimits[band]); bin < binOf(kLimits[band + 1]); ++bin)
            sum += energies[bin];
        result.bands[band] = std::sqrt(sum);
        highest = std::max(highest, result.bands[band]);
    }
    for (double& band : result.bands)
        band = toDecibels(highest > 0.0 ? band / highest : 0.0, kLowestDecibelsOfBand);
}

} // namespace

void measureTonality(std::span<const double> samples, ClipMeasurements& result, Cancelled cancelled) {
    Spectrum spectrum(kWindow);
    std::vector<double> frame(kWindow);
    std::vector<double> energies(kWindow / 2 + 1, 0.0);
    std::vector<double> levels;
    std::vector<double> noises;
    Chroma chroma{};
    for (std::size_t middle = 0; middle < samples.size(); middle += kStep) {
        if (isCancelled(cancelled))
            return;
        copyAround(samples, static_cast<std::ptrdiff_t>(middle), frame);
        const std::vector<double>& magnitudes = spectrum.measure(frame);
        double energy = 0.0;
        for (std::size_t bin = 0; bin < magnitudes.size(); ++bin) {
            energies[bin] += magnitudes[bin] * magnitudes[bin];
            energy += magnitudes[bin] * magnitudes[bin];
        }
        addPeaks(magnitudes, chroma);
        levels.push_back(std::sqrt(energy));
        noises.push_back(noiseOf(magnitudes));
    }
    const std::vector<bool> isLoud = findLoud(levels);
    double count = 0.0;
    double sum = 0.0;
    for (std::size_t i = 0; i < noises.size(); ++i)
        if (isLoud[i]) {
            sum += noises[i];
            ++count;
        }
    result.noiseShare = count > 0.0 ? 100.0 * sum / count : 0.0;
    findKey(chroma, result);
    measureBands(energies, result);
}

} // namespace octet::analysis
