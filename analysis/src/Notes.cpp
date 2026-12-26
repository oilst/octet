#include "clip_notes.h"
#include "fft.h"
#include <numeric>
#include <optional>

namespace octet::analysis {
namespace {

constexpr std::size_t kWindow = 2048;
constexpr auto kShortestPeriod = static_cast<std::size_t>(kClipSampleRate / 4000.0);
constexpr auto kLongestPeriod = static_cast<std::size_t>(kClipSampleRate / 30.0) + 1;
constexpr std::size_t kHarmonicsWindow = 4096;
constexpr double kClearPitch = 0.15; // below this YIN value
constexpr std::size_t kFramesOfChange = 3;
constexpr std::size_t kFramesOfGap = 5;
constexpr std::size_t kShortestNote = 6; // frames
constexpr std::size_t kMaxClipNotes = 64;

/// The method YIN (de Cheveigne and Kawahara): the period is the shortest step for which a frame is almost
/// equal to the frame after this step.
class PitchFinder {
public:
    /// The pitch as a MIDI number with a fraction. No value without a clear pitch.
    std::optional<double> find(std::span<const double> samples, std::size_t middle) {
        copyAround(samples, static_cast<std::ptrdiff_t>(middle + kLength / 2 - kWindow / 2), frame_);
        correlate();
        measureDifferences();
        const std::size_t period = findPeriod();
        if (period == 0)
            return std::nullopt;
        // A dip of the difference is a peak with the opposite sign.
        const double exact = static_cast<double>(period) + peakOffset(-differences_[period - 1],
                                                                      -differences_[period],
                                                                      -differences_[period + 1]);
        return 69.0 + 12.0 * std::log2(kClipSampleRate / exact / 440.0);
    }

private:
    static constexpr std::size_t kLength = 2 * kWindow; // more than the window and the longest period

    /// real_ gets the sums of frame[i] * frame[i + step] over the window, multiplied with kLength.
    void correlate() {
        for (std::size_t i = 0; i < kLength; ++i) {
            real_[i] = i < kWindow ? frame_[i] : 0.0;
            imaginary_[i] = i < kWindow + kLongestPeriod + 1 ? frame_[i] : 0.0;
        }
        fft_.transform(real_, imaginary_); // two transforms of real values in one
        for (std::size_t i = 0; i <= kLength / 2; ++i) {
            const std::size_t j = (kLength - i) % kLength;
            const double aReal = 0.5 * (real_[i] + real_[j]);
            const double aImaginary = 0.5 * (imaginary_[i] - imaginary_[j]);
            const double bReal = 0.5 * (imaginary_[i] + imaginary_[j]);
            const double bImaginary = 0.5 * (real_[j] - real_[i]);
            // The product of b and the conjugate of a. The second conjugate makes the inverse transform.
            const double real = aReal * bReal + aImaginary * bImaginary;
            const double imaginary = aReal * bImaginary - aImaginary * bReal;
            real_[i] = real_[j] = real;
            imaginary_[i] = -imaginary;
            imaginary_[j] = imaginary;
        }
        fft_.transform(real_, imaginary_);
    }

    /// The difference for each step, divided by the mean of all differences up to this step.
    void measureDifferences() {
        double first = 0.0;
        for (std::size_t i = 0; i < kWindow; ++i)
            first += frame_[i] * frame_[i];
        double moved = first;
        double sum = 0.0;
        differences_[0] = 1.0;
        for (std::size_t step = 1; step < differences_.size(); ++step) {
            const double added = frame_[step + kWindow - 1];
            const double removed = frame_[step - 1];
            moved += added * added - removed * removed;
            const double correlation = real_[step] / static_cast<double>(kLength);
            const double difference = std::max(0.0, first + moved - 2.0 * correlation);
            sum += difference;
            differences_[step] = sum > 0.0 ? difference * static_cast<double>(step) / sum : 1.0;
        }
    }

    /// 0: there is no clear pitch, or it is outside of the limits. A period below the limit also repeats
    /// after two or more periods, so without this check the note is one or more octaves too low.
    std::size_t findPeriod() const {
        for (std::size_t step = 2; step < kLongestPeriod; ++step) {
            if (differences_[step] >= kClearPitch)
                continue;
            while (step < kLongestPeriod && differences_[step + 1] < differences_[step])
                ++step;
            return step >= kShortestPeriod && step < kLongestPeriod ? step : 0;
        }
        return 0;
    }

    Fft fft_{kLength};
    std::vector<double> frame_ = std::vector<double>(kLength);
    std::vector<double> real_ = std::vector<double>(kLength);
    std::vector<double> imaginary_ = std::vector<double>(kLength);
    std::vector<double> differences_ = std::vector<double>(kLongestPeriod + 2);
};

/// A note in frames.
struct Segment {
    std::size_t start = 0;
    std::size_t end = 0;
    std::vector<double> pitches;
    bool startsAtOnset = false;

    bool isShort() const { return end < start + kShortestNote; }
};

/// Puts the frames with a pitch together to notes.
class NoteBuilder {
public:
    void addFrame(std::size_t frame, std::optional<double> pitch, bool isLoud, bool isOnset) {
        if (isOnset) {
            close(frame);
            open(frame);
            current_->startsAtOnset = true;
        }
        if (!pitch) {
            changed_.clear();
            if (current_ && (!isLoud || frame >= lastPitch_ + kFramesOfGap))
                close(std::max(current_->start, lastPitch_ + 1));
            return;
        }
        if (!current_)
            open(frame);
        lastPitch_ = frame;
        std::vector<double>& pitches = current_->pitches;
        if (pitches.empty() || std::abs(*pitch - median(pitches)) <= 0.5) {
            changed_.clear();
            pitches.push_back(*pitch);
            return;
        }
        changed_.push_back(*pitch);
        if (changed_.size() >= kFramesOfChange)
            changePitch(frame + 1 - changed_.size());
    }
    std::vector<Segment> finish(std::size_t numFrames) {
        close(std::min(numFrames, lastPitch_ + 1));
        return std::move(segments_);
    }

private:
    void open(std::size_t frame) {
        current_.emplace().start = frame;
        lastPitch_ = frame;
        changed_.clear();
    }
    void close(std::size_t frame) {
        if (current_ && !current_->pitches.empty()) {
            current_->end = frame;
            segments_.push_back(std::move(*current_));
        }
        current_.reset();
    }
    /// Directly after an onset, a frame can still have the pitch of the note before. The new note then starts
    /// at the onset.
    void changePitch(std::size_t frame) {
        const std::vector<double> pitches = std::exchange(changed_, {});
        const bool isRest = current_->startsAtOnset && frame < current_->start + kShortestNote;
        if (isRest) {
            current_->pitches = pitches;
            return;
        }
        close(frame);
        open(frame);
        current_->pitches = pitches;
        lastPitch_ = frame + pitches.size() - 1;
    }

    std::optional<Segment> current_;
    std::vector<double> changed_; // the last pitches, if they do not fit to the current note
    std::size_t lastPitch_ = 0;
    std::vector<Segment> segments_;
};

/// The level of the loudest frame of the segment.
double levelOf(const Segment& segment, const ShortFrames& frames) {
    const auto first = frames.level.begin();
    return *std::max_element(first + static_cast<std::ptrdiff_t>(segment.start),
                             first + static_cast<std::ptrdiff_t>(segment.end));
}

/// The number of frames in one period or a little more. The level of a very low note changes in each period.
std::size_t framesOfPeriod(const Segment& segment) {
    const double frequency = 440.0 * std::exp2((median(segment.pitches) - 69.0) / 12.0);
    return static_cast<std::size_t>(std::ceil(kFramesPerSecond / frequency));
}

/// An echo, a modulation or a low note gives onsets, but not new notes. If the pitch stays, a new note needs
/// a level that increases.
void joinEqualNotes(std::vector<Segment>& segments, const ShortFrames& frames) {
    constexpr std::size_t kFramesOfRise = 5;
    constexpr double kLowestRise = 1.3;
    const auto isSameNote = [&](const Segment& before, const Segment& next) {
        if (next.start > before.end + 2 ||
            std::lround(median(before.pitches)) != std::lround(median(next.pitches)))
            return false;
        const std::size_t numFrames = framesOfPeriod(next);
        const auto levelAt = [&](std::size_t frame) {
            const std::size_t end = std::min(frames.size(), frame + numFrames);
            return std::accumulate(frames.level.begin() + static_cast<std::ptrdiff_t>(frame),
                                   frames.level.begin() + static_cast<std::ptrdiff_t>(end), 0.0) /
                   static_cast<double>(end - frame);
        };
        double level = levelAt(next.start);
        for (std::size_t i = next.start - std::min<std::size_t>(next.start, 3); i < next.start; ++i)
            level = std::min(level, levelAt(i));
        double highest = 0.0;
        for (std::size_t i = next.start; i < std::min(frames.size(), next.start + kFramesOfRise); ++i)
            highest = std::max(highest, levelAt(i));
        return highest < kLowestRise * level;
    };
    std::vector<Segment> joined;
    for (Segment& segment : segments) {
        if (joined.empty() || !isSameNote(joined.back(), segment)) {
            joined.push_back(std::move(segment));
            continue;
        }
        Segment& before = joined.back();
        before.end = segment.end;
        before.pitches.insert(before.pitches.end(), segment.pitches.begin(), segment.pitches.end());
    }
    segments = std::move(joined);
}

using Harmonics = std::array<double, 8>;

/// The levels of the harmonics 1 to 8 in the middle of the segment. The highest one is 1.
Harmonics harmonicsOf(std::span<const double> samples, const Segment& segment, Spectrum& spectrum) {
    std::vector<double> frame(kHarmonicsWindow);
    copyAround(samples, static_cast<std::ptrdiff_t>((segment.start + segment.end) / 2 * kHop), frame);
    const std::vector<double>& magnitudes = spectrum.measure(frame);
    const double frequency = 440.0 * std::exp2((median(segment.pitches) - 69.0) / 12.0);
    const double binsPerHarmonic = frequency * static_cast<double>(kHarmonicsWindow) / kClipSampleRate;
    Harmonics harmonics{};
    for (std::size_t i = 0; i < harmonics.size(); ++i) {
        const double middle = binsPerHarmonic * static_cast<double>(i + 1);
        const double reach = std::min(0.4 * binsPerHarmonic, 1.0 + 0.03 * middle);
        for (auto bin = static_cast<std::size_t>(std::ceil(middle - reach));
             static_cast<double>(bin) <= middle + reach && bin < magnitudes.size(); ++bin)
            harmonics[i] = std::max(harmonics[i], magnitudes[bin]);
    }
    const double highest = *std::max_element(harmonics.begin(), harmonics.end());
    for (double& level : harmonics)
        level = highest > 0.0 ? level / highest : 0.0;
    return harmonics;
}

/// A chord also repeats after a common period, for example a fifth one octave below its lower note. Its
/// voices are only at the multiples of their own numbers: a fifth at 2 and 3, a major chord at 4, 5 and 6. A
/// single voice without its first harmonic still has all the others.
bool isSingleVoice(const Harmonics& harmonics) {
    constexpr double kLowestPart = 0.03; // -30 dB
    const auto has = [&](std::size_t number) { return harmonics[number - 1] >= kLowestPart; };
    return has(1) || (has(2) && has(3) && has(5) && has(7));
}

std::size_t removeChords(std::vector<Segment>& segments, std::span<const double> samples,
                         Spectrum& spectrum) {
    std::size_t numFrames = 0;
    std::erase_if(segments, [&](const Segment& segment) {
        if (isSingleVoice(harmonicsOf(samples, segment, spectrum)))
            return false;
        numFrames += segment.pitches.size();
        return true;
    });
    return numFrames;
}

} // namespace

void measureNotes(std::span<const double> samples, const ShortFrames& frames,
                  const std::vector<std::size_t>& onsets, ClipMeasurements& result, Cancelled cancelled) {
    PitchFinder finder;
    NoteBuilder builder;
    std::size_t numLoud = 0;
    std::size_t numClear = 0;
    auto onset = onsets.begin();
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (isCancelled(cancelled))
            return;
        const auto pitch = frames.isLoud[i] ? finder.find(samples, i * kHop) : std::nullopt;
        numLoud += frames.isLoud[i] ? 1 : 0;
        numClear += pitch ? 1 : 0;
        const bool isOnset = onset != onsets.end() && *onset == i;
        if (isOnset)
            ++onset;
        builder.addFrame(i, pitch, frames.isLoud[i], isOnset);
    }
    std::vector<Segment> segments = builder.finish(frames.size());
    joinEqualNotes(segments, frames);
    std::erase_if(segments, [](const Segment& segment) { return segment.isShort(); });
    Spectrum spectrum(kHarmonicsWindow);
    numClear -= removeChords(segments, samples, spectrum);
    const double share = numLoud > 0 ? static_cast<double>(numClear) / static_cast<double>(numLoud) : 0.0;
    if (share < 0.6 || segments.empty())
        return;
    result.notesConfidence = share >= 0.85 ? Confidence::high : Confidence::medium;
    segments.resize(std::min(segments.size(), kMaxClipNotes));
    const auto loudest =
        std::max_element(segments.begin(), segments.end(), [&](const Segment& a, const Segment& b) {
            return levelOf(a, frames) < levelOf(b, frames);
        });
    const double highest = levelOf(*loudest, frames);
    for (const Segment& segment : segments) {
        const double level = levelOf(segment, frames);
        result.notes.push_back({static_cast<double>(segment.start) / kFramesPerSecond,
                                static_cast<double>(segment.end - segment.start) / kFramesPerSecond,
                                static_cast<int>(std::lround(median(segment.pitches))),
                                highest > 0.0 ? std::sqrt(level / highest) : 0.0});
    }
    constexpr double kLowestHarmonic = -90.0; // dB
    const Harmonics harmonics = harmonicsOf(samples, *loudest, spectrum);
    for (std::size_t i = 0; i < harmonics.size(); ++i)
        result.harmonics[i] = toDecibels(harmonics[i], kLowestHarmonic);
}

} // namespace octet::analysis
