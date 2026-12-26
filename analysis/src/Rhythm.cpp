#include "clip_rhythm.h"

namespace octet::analysis {
namespace {

constexpr double kLowestTempo = 60.0;
constexpr double kHighestTempo = 200.0;
constexpr double kCentreTempo = 120.0;
constexpr double kOctavesOfWeight = 1.2;

/// The autocorrelation of a curve, for steps in frames that are not whole numbers.
class Autocorrelation {
public:
    explicit Autocorrelation(std::vector<double> curve) : curve_(std::move(curve)) {
        double mean = 0.0;
        for (const double value : curve_)
            mean += value / static_cast<double>(curve_.size());
        for (double& value : curve_)
            value -= mean;
        for (const double value : curve_)
            energy_ += value * value;
    }
    /// At least two thirds of the curve must overlap.
    double longestStep() const { return static_cast<double>(curve_.size()) / 3.0 - 2.0; }
    /// 1: the curve repeats exactly.
    double at(std::size_t step) const {
        double sum = 0.0;
        for (std::size_t i = step; i < curve_.size(); ++i)
            sum += curve_[i] * curve_[i - step];
        const double overlap = static_cast<double>(curve_.size() - step) / static_cast<double>(curve_.size());
        return energy_ > 0.0 ? sum / (energy_ * overlap) : 0.0;
    }
    double at(double step) const {
        const auto whole = static_cast<std::size_t>(step);
        const double part = step - static_cast<double>(whole);
        return (1.0 - part) * table(whole) + part * table(whole + 1);
    }
    /// The step with the highest value near `step`.
    double findPeak(double step, std::size_t reach) const {
        const auto middle = static_cast<std::size_t>(std::lround(step));
        std::size_t best = middle;
        for (std::size_t i = middle - std::min(middle, reach); i <= middle + reach; ++i)
            if (table(i) > table(best))
                best = i;
        return static_cast<double>(best) + peakOffset(table(best - 1), table(best), table(best + 1));
    }

private:
    double table(std::size_t step) const {
        if (step >= table_.size())
            table_.resize(step + 1, kUnknown);
        if (table_[step] == kUnknown)
            table_[step] = at(step);
        return table_[step];
    }
    static constexpr double kUnknown = 1e9;
    std::vector<double> curve_;
    double energy_ = 0.0;
    mutable std::vector<double> table_;
};

/// A small error of the time must not hide the repeat.
std::vector<double> smooth(const std::vector<double>& curve) {
    std::vector<double> result(curve.size());
    for (std::size_t i = 0; i < curve.size(); ++i) {
        const double before = i > 0 ? curve[i - 1] : 0.0;
        const double after = i + 1 < curve.size() ? curve[i + 1] : 0.0;
        result[i] = 0.25 * before + 0.5 * curve[i] + 0.25 * after;
    }
    return result;
}

/// The frames of one beat.
constexpr double stepOf(double tempo) {
    return 60.0 * kFramesPerSecond / tempo;
}

struct Beat {
    double step = 0.0;     // frames
    double strength = 0.0; // see strengthOf()
};

/// The numbers of beats after which a clip repeats, up to four bars.
constexpr std::array kFourFour{1.0, 2.0, 4.0, 8.0, 16.0};
constexpr std::array kThreeFour{1.0, 3.0, 6.0, 12.0};

/// The mean autocorrelation of this step, its half, and these multiples. One step alone is often wrong: a
/// rhythm with many dotted notes also repeats after three quarters of a beat.
double strengthOf(const Autocorrelation& correlation, double step, std::span<const double> multiples) {
    constexpr double kWeightOfHalf = 0.5;
    double sum = kWeightOfHalf * correlation.at(0.5 * step);
    double weights = kWeightOfHalf;
    for (const double beats : multiples) {
        if (beats * step >= correlation.longestStep())
            break;
        sum += correlation.at(beats * step);
        ++weights;
    }
    return sum / weights;
}

/// GrooveLM looks only for bars with four beats. In a waltz, it can find a beat that has 3/2 of the true
/// length.
bool canBeThreeFour(const Autocorrelation& correlation, double step) {
    return std::max(strengthOf(correlation, step * 2.0 / 3.0, kThreeFour),
                    strengthOf(correlation, step * 3.0 / 2.0, kThreeFour)) >=
           strengthOf(correlation, step, kFourFour);
}

/// False if the flux is almost constant. Its small waves then come from a modulation, for example of a pad,
/// and not from notes. They can repeat very exactly, but not with the tempo.
bool hasClearOnsets(const std::vector<double>& flux) {
    constexpr double kLowestContrast = 3.0;
    double mean = 0.0;
    for (const double value : flux)
        mean += value / static_cast<double>(flux.size());
    return percentile(flux, 0.99) >= kLowestContrast * mean;
}

Beat findBeat(const Autocorrelation& correlation) {
    constexpr double kTempoStep = 1.005;
    Beat best;
    double highest = 0.0;
    for (double tempo = kLowestTempo; tempo <= kHighestTempo; tempo *= kTempoStep) {
        const double step = stepOf(tempo);
        const double octaves = std::log2(tempo / kCentreTempo) / kOctavesOfWeight;
        const double strength = strengthOf(correlation, step, kFourFour);
        const double score = strength * std::exp(-0.5 * octaves * octaves);
        if (score > highest) {
            highest = score;
            best = {step, strength};
        }
    }
    if (best.step == 0.0)
        return best;
    // The error of a long step is divided by its number of beats.
    for (double beats = 1.0; beats * best.step < correlation.longestStep(); beats *= 2.0)
        best.step = correlation.findPeak(beats * best.step, 1) / beats;
    best.step = std::clamp(best.step, stepOf(kHighestTempo), stepOf(kLowestTempo));
    return best;
}

/// The highest value near a time, because the flux of a sound is in several frames.
double valueNear(const std::vector<double>& curve, double time) {
    double highest = 0.0;
    const auto middle = static_cast<std::ptrdiff_t>(std::lround(time));
    for (std::ptrdiff_t i = middle - 2; i <= middle + 2; ++i)
        if (i >= 0 && i < static_cast<std::ptrdiff_t>(curve.size()))
            highest = std::max(highest, curve[static_cast<std::size_t>(i)]);
    return highest;
}

/// The time of the first beat, in frames: the one with the most flux on all beats. The three bands have the
/// same weight, because a hat between the beats often has more flux in all bins than the kick on the beat.
double findFirstBeat(const ShortFrames& frames, double step) {
    std::vector<double> sums(static_cast<std::size_t>(std::ceil(step)), 0.0);
    for (const std::vector<double>& flux : frames.bandFlux) {
        const std::vector<double> curve = smooth(flux);
        const double weight = 1.0 / std::max(1e-9, *std::max_element(curve.begin(), curve.end()));
        const auto end = static_cast<double>(curve.size());
        for (std::size_t first = 0; first < sums.size(); ++first)
            for (double time = static_cast<double>(first); time < end; time += step)
                sums[first] += weight * curve[static_cast<std::size_t>(time)];
    }
    return static_cast<double>(std::max_element(sums.begin(), sums.end()) - sums.begin());
}

/// The mean flux on each sixteenth note of the bar. The first beat is the one with the most low flux.
void measureAccents(const ShortFrames& frames, double step, ClipMeasurements& result) {
    const double start = findFirstBeat(frames, step);
    std::array<std::array<double, 16>, 3> means{};
    double highest = 0.0;
    for (std::size_t band = 0; band < means.size(); ++band)
        for (std::size_t digit = 0; digit < 16; ++digit) {
            double count = 0.0;
            // One bar earlier, because the clip can start in the middle of a beat.
            for (double time = start + (static_cast<double>(digit) / 4.0 - 4.0) * step;
                 time < static_cast<double>(frames.size()); time += 4.0 * step) {
                if (time < -0.5)
                    continue;
                means[band][digit] += valueNear(frames.bandFlux[band], time);
                ++count;
            }
            means[band][digit] /= std::max(1.0, count);
            highest = std::max(highest, means[band][digit]);
        }
    std::size_t firstBeat = 0;
    for (std::size_t beat = 1; beat < 4; ++beat)
        if (means[0][4 * beat] > means[0][4 * firstBeat])
            firstBeat = beat;
    for (std::size_t band = 0; band < means.size(); ++band)
        for (std::size_t digit = 0; digit < 16; ++digit) {
            const double value = means[band][(digit + 4 * firstBeat) % 16];
            result.accents[band][digit] =
                highest > 0.0 ? static_cast<int>(std::lround(9.0 * value / highest)) : 0;
        }
}

} // namespace

void measureRhythm(const ShortFrames& frames, const std::vector<std::size_t>& onsets,
                   ClipMeasurements& result) {
    constexpr std::size_t kFewestOnsets = 4;
    constexpr double kShortestClip = 2.0; // seconds
    if (onsets.size() < kFewestOnsets || result.length < kShortestClip)
        return;
    const Autocorrelation correlation(smooth(frames.flux));
    const Beat beat = findBeat(correlation);
    if (beat.step <= 0.0)
        return;
    result.tempo = 60.0 * kFramesPerSecond / beat.step;
    const double numBeats = result.length * result.tempo / 60.0;
    const bool isStrong = beat.strength >= 0.5 && numBeats >= 8.0;
    const bool isUnclear = canBeThreeFour(correlation, beat.step);
    if (!hasClearOnsets(frames.flux) || beat.strength < 0.25 || (isUnclear && !isStrong))
        result.tempoConfidence = Confidence::low;
    else
        result.tempoConfidence = isStrong && !isUnclear ? Confidence::high : Confidence::medium;
    measureAccents(frames, beat.step, result);
}

} // namespace octet::analysis
