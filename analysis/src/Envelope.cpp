#include "clip_envelope.h"

namespace octet::analysis {
namespace {

constexpr std::size_t kBlock = 44; // about 1 ms
constexpr double kBlockMilliseconds = 1000.0 * static_cast<double>(kBlock) / kClipSampleRate;
/// Longer than one half period of the lowest note, so the wave itself is not in the level.
constexpr std::size_t kHold = 13; // blocks

constexpr std::size_t kMeanBlocks = 40;

/// Three curves with one value for each block.
struct Levels {
    std::vector<double> rising;  // the highest sample of the last blocks: exact when the level increases
    std::vector<double> falling; // the highest sample of the next blocks: exact when the level decreases
    /// RMS of the last kMeanBlocks blocks. The voices of a chord and detuned oscillators beat, so their
    /// highest samples can come long after the attack. This curve is almost free of it.
    std::vector<double> mean;
};

std::vector<double> measureMeans(std::span<const double> samples, std::size_t numBlocks) {
    std::vector<double> sums(numBlocks + 1, 0.0); // of the squares before each block
    for (std::size_t i = 0; i < samples.size(); ++i)
        sums[i / kBlock + 1] += samples[i] * samples[i];
    for (std::size_t i = 0; i < numBlocks; ++i)
        sums[i + 1] += sums[i];
    std::vector<double> means(numBlocks);
    for (std::size_t i = 0; i < numBlocks; ++i) {
        const double energy = sums[i + 1] - sums[i + 1 - std::min(i + 1, kMeanBlocks)];
        means[i] = std::sqrt(std::max(0.0, energy) / static_cast<double>(kMeanBlocks * kBlock));
    }
    return means;
}

Levels measureLevels(std::span<const double> samples) {
    std::vector<double> peaks((samples.size() + kBlock - 1) / kBlock, 0.0);
    for (std::size_t i = 0; i < samples.size(); ++i)
        peaks[i / kBlock] = std::max(peaks[i / kBlock], std::abs(samples[i]));
    Levels levels{peaks, peaks, measureMeans(samples, peaks.size())};
    for (std::size_t i = 0; i < peaks.size(); ++i)
        for (std::size_t j = 1; j < kHold; ++j) {
            if (i >= j)
                levels.rising[i] = std::max(levels.rising[i], peaks[i - j]);
            if (i + j < peaks.size())
                levels.falling[i] = std::max(levels.falling[i], peaks[i + j]);
        }
    return levels;
}

struct Envelope {
    double attack = 0.0; // blocks
    double decay = 0.0;
};

constexpr std::size_t kStep = 10; // blocks
/// From this block to kStep blocks later.
bool isRising(const std::vector<double>& means, std::size_t block) {
    constexpr double kLowestRise = 1.01;
    return means[block + kStep] > kLowestRise * means[block];
}

/// The block after which the level does not increase any more. `end` is after the last block of the sound.
std::size_t findEndOfAttack(const std::vector<double>& means, std::size_t first, std::size_t end) {
    const double highest = *std::max_element(means.begin() + static_cast<std::ptrdiff_t>(first),
                                             means.begin() + static_cast<std::ptrdiff_t>(end));
    std::vector<double> held; // without the attack and the end of the sound
    for (std::size_t i = first; i < end; ++i)
        if (means[i] >= 0.5 * highest)
            held.push_back(means[i]);
    const double level = 0.9 * median(std::move(held));
    std::size_t block = first;
    while (block + 1 < end && (means[block] < level || (block + kStep < end && isRising(means, block))))
        ++block;
    return block;
}

/// The sound from the block `first` to the block before `end`, which is the start of the next sound.
Envelope measureSound(const Levels& levels, std::size_t first, std::size_t end) {
    const auto from = levels.rising.begin() + static_cast<std::ptrdiff_t>(first);
    const std::size_t endOfAttack = findEndOfAttack(levels.mean, first, end);
    const double highest =
        *std::max_element(from, from + static_cast<std::ptrdiff_t>(endOfAttack - first + 1));
    const double base = std::min(*from, highest); // the sound before can still ring
    const auto timeOf = [&](double part) {
        std::size_t time = first;
        while (time + 1 < end && levels.rising[time] < base + part * (highest - base))
            ++time;
        return time;
    };
    const std::size_t start = timeOf(0.1);
    const std::size_t peak = std::max(start, timeOf(0.9));
    std::size_t fallen = peak;
    while (fallen < end && levels.falling[fallen] > 0.1 * highest) // -20 dB
        ++fallen;
    return {static_cast<double>(peak - start), static_cast<double>(fallen - peak)};
}

/// The block in which the sound of this frame starts. The flux of a sound can start 20 ms before the sound,
/// because of the length of the frames. In a slow attack, its peak can be long after the start.
std::size_t findStart(const std::vector<double>& means, std::size_t frame) {
    std::size_t block = std::min(means.size() - 1, (frame - std::min<std::size_t>(frame, 2)) * kHop / kBlock);
    while (block >= kStep && isRising(means, block - kStep))
        --block;
    return block;
}

/// False for the beating of a chord, which also gives onsets, and for a note without a gap before it.
bool hasClearStart(const std::vector<double>& means, std::size_t block) {
    constexpr double kLowestRise = 2.0; // 6 dB
    constexpr std::size_t kReach = 2 * kMeanBlocks;
    const auto from = means.begin() + static_cast<std::ptrdiff_t>(block);
    const auto to = from + static_cast<std::ptrdiff_t>(std::min(kReach, means.size() - block));
    return *std::max_element(from, to) >= kLowestRise * *from;
}

/// The blocks in which a sound starts, ascending. In a clip with one voice, these are its notes. In all other
/// clips, these are the onsets with a clear start.
std::vector<std::size_t> findStarts(const std::vector<double>& means, const std::vector<std::size_t>& onsets,
                                    const std::vector<ClipNote>& notes) {
    std::vector<std::size_t> starts;
    const auto add = [&](std::size_t frame) {
        const std::size_t block = findStart(means, frame);
        if ((starts.empty() || block > starts.back()) && (!notes.empty() || hasClearStart(means, block)))
            starts.push_back(block);
    };
    for (const ClipNote& note : notes)
        add(static_cast<std::size_t>(std::lround(note.start * kFramesPerSecond)));
    if (notes.empty())
        std::for_each(onsets.begin(), onsets.end(), add);
    return starts;
}

} // namespace

void measureEnvelope(std::span<const double> samples, const std::vector<std::size_t>& onsets,
                     ClipMeasurements& result) {
    if (onsets.empty())
        return;
    const Levels levels = measureLevels(samples);
    const std::vector<std::size_t> starts = findStarts(levels.mean, onsets, result.notes);
    std::vector<double> attacks;
    std::vector<double> decays;
    for (std::size_t i = 0; i < starts.size(); ++i) {
        const std::size_t end = i + 1 < starts.size() ? starts[i + 1] : levels.mean.size();
        const Envelope envelope = measureSound(levels, starts[i], end);
        decays.push_back(envelope.decay * kBlockMilliseconds);
        if (hasClearStart(levels.mean, starts[i]))
            attacks.push_back(envelope.attack * kBlockMilliseconds);
    }
    if (attacks.empty())
        return;
    result.attack = median(attacks);
    result.decay = median(decays);
    const bool isSafe = attacks.size() >= 4 && result.notesConfidence != Confidence::none;
    result.envelopeConfidence = isSafe ? Confidence::high : Confidence::medium;
}

} // namespace octet::analysis
