// Time for the sequencer and the engine: which beat belongs to which sample.
#pragma once
#include "octet/core/Engine.h"
#include "octet/core/Sequencer.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace octet {

/// Relates sample numbers to beats at one tempo. Sample i owns the beats in [edge(i), edge(i + 1)). Two
/// blocks that meet at sample i calculate the same number for edge(i). Thus no beat is lost and no beat
/// counts twice.
struct BeatGrid {
    double origin = 0.0; // beat of sample 0, if phase is 0
    double beatsPerSample = 0.0;
    double phase = 0.0; // fraction of a sample

    double position(std::int64_t sample) const noexcept {
        return origin + (static_cast<double>(sample) + phase) * beatsPerSample;
    }
    double edge(std::int64_t sample) const noexcept {
        return origin + (static_cast<double>(sample) + phase - 0.5) * beatsPerSample;
    }
};

/// A range of samples of a grid, and the beats [fromBeat, toBeat) whose notes start in it.
struct NoteWindow {
    double fromBeat = 0.0;
    double toBeat = 0.0;
    std::int64_t firstIndex = 0; // sample number on the grid
    int numSamples = 0;
    double tempo = 120.0;
};

/// Adds the notes of the window. A note that is up to one sample outside the sample range moves to its end.
void collectWindow(const Pattern&, const BeatGrid&, const NoteWindow&, int firstSample,
                   std::vector<NoteEvent>& out) noexcept;

/// Follows the host transport. sync() reads the host position one time for each host block. next() then
/// divides the block into segments without a position jump. The clock counts samples from the last jump or
/// tempo change, so the note positions do not depend on the block size or on rounding in the host.
class Timeline {
public:
    struct Segment {
        int numSamples = 0;
        bool playing = false;
        bool releaseFirst = false; // the position jumps at the first sample
        NoteWindow notes;
    };

    void reset(double sampleRate) noexcept {
        *this = Timeline{};
        sampleRate_ = sampleRate;
        grid_.beatsPerSample = beatsPerSample();
    }

    /// Returns true if the notes that sound now must be released: after a stop or a position jump.
    bool sync(const Transport& host) noexcept {
        const bool wasPlaying = playing_;
        playing_ = host.playing;
        if (host.tempo >= kMinTempoFromHost && host.tempo <= kMaxTempoFromHost)
            tempo_ = host.tempo;
        if (!playing_)
            return wasPlaying;

        readLoop(host);
        const double beat = std::abs(host.beat) <= kMaxBeat ? host.beat : position();
        const Move move = wasPlaying ? classify(beat) : Move::jump;
        if (move == Move::jump)
            jumpTo(beat);
        else if (move == Move::loopWrap)
            wrapTo(std::abs(beat - wrappedPosition()) < kRoundingError * beatsPerSample() ? wrappedPosition()
                                                                                          : beat);
        else
            follow(beat);
        hostError_ = beat - position();
        samplesSinceSync_ = 0;
        wrappedSinceSync_ = false;
        return wasPlaying && move != Move::none;
    }

    /// The next part of the block. A host loop that ends inside the block ends the segment at that sample.
    Segment next(int maxSamples) noexcept {
        Segment segment;
        segment.numSamples = maxSamples;
        segment.playing = playing_;
        if (!playing_)
            return segment;

        if (looping_ && !afterJump_ && loopEndIndex() == index_) {
            wrapTo(wrappedPosition());
            wrappedSinceSync_ = true;
            segment.releaseFirst = true;
        }
        double toBeat = grid_.edge(index_ + maxSamples);
        const std::int64_t untilWrap = loopEndIndex() - index_;
        if (looping_ && untilWrap > 0 && untilWrap <= maxSamples) {
            segment.numSamples = static_cast<int>(untilWrap);
            toBeat = loopEnd_;
        }
        segment.notes = {nextBeat_, toBeat, index_, segment.numSamples, tempo_};
        advance(segment.numSamples, toBeat);
        return segment;
    }

    /// The grid of the segment from the last call of next().
    const BeatGrid& grid() const noexcept { return grid_; }
    bool playing() const noexcept { return playing_; }
    double tempo() const noexcept { return tempo_; }
    double position() const noexcept { return grid_.position(index_); }

private:
    enum class Move { none, loopWrap, jump };

    static constexpr double kMinTempoFromHost = 1.0;
    static constexpr double kMaxTempoFromHost = 10000.0;
    static constexpr double kMaxBeat = 1e9;
    static constexpr double kTolerance = 0.75;     // samples: a larger error is a jump
    static constexpr double kRoundingError = 0.01; // samples: a smaller error is only rounding in the host
    static constexpr double kMinLoopSamples =
        32.0; // a shorter host loop has no musical use and costs much time

    double beatsPerSample() const noexcept { return tempo_ / (60.0 * sampleRate_); }
    double wrappedPosition() const noexcept { return loopStart_ + (position() - loopEnd_); }

    void readLoop(const Transport& host) noexcept {
        looping_ = host.looping && std::abs(host.loopStartBeat) <= kMaxBeat &&
                   std::abs(host.loopEndBeat) <= kMaxBeat &&
                   host.loopEndBeat - host.loopStartBeat >= kMinLoopSamples * beatsPerSample();
        loopStart_ = host.loopStartBeat;
        loopEnd_ = host.loopEndBeat;
    }

    /// The sample where the position goes back to the loop start: the one nearest to the loop end. The value
    /// comes from the origin and not from the current sample, so it is the same for each block size.
    std::int64_t loopEndIndex() const noexcept {
        if (!looping_)
            return -1;
        const double samples = (loopEnd_ - grid_.origin) / grid_.beatsPerSample;
        return static_cast<std::int64_t>(std::clamp(std::ceil(samples - 0.5 - 1e-6), -1e15, 1e15));
    }

    Move classify(double hostBeat) const noexcept {
        // If the tempo changed inside the last block, the host moved at a speed between the two tempos.
        const double tempoSlack = std::abs(beatsPerSample() - grid_.beatsPerSample) * samplesSinceSync_;
        const double tolerance = kTolerance * beatsPerSample() + tempoSlack;
        // At a loop wrap some hosts round the position to a full sample.
        const double wrapTolerance = tolerance + beatsPerSample();
        const double error = std::abs(hostBeat - position() - hostError_);
        if (error < (wrappedSinceSync_ ? wrapTolerance : tolerance))
            return Move::none;
        const std::int64_t untilWrap = loopEndIndex() - index_;
        const bool atLoopEnd = looping_ && !afterJump_ && (untilWrap == 0 || untilWrap == 1);
        if (atLoopEnd && std::abs(hostBeat - wrappedPosition()) < wrapTolerance)
            return Move::loopWrap;
        return Move::jump;
    }

    /// Continues from our position. A tempo change starts a new grid there. If small differences add up to a
    /// full sample, the grid moves to the host position. nextBeat_ stays, so each note still plays one time.
    void follow(double hostBeat) noexcept {
        const bool moved = std::abs(hostBeat - position()) >= kTolerance * beatsPerSample();
        if (moved || grid_.beatsPerSample != beatsPerSample())
            startGrid(moved ? hostBeat : position());
    }

    void jumpTo(double beat) noexcept {
        startGrid(beat);
        nextBeat_ = grid_.edge(0);
        afterJump_ = true;
    }

    void wrapTo(double beat) noexcept {
        startGrid(beat);
        nextBeat_ = loopStart_;
    }

    void startGrid(double beat) noexcept {
        grid_.origin = beat;
        grid_.beatsPerSample = beatsPerSample();
        index_ = 0;
    }

    void advance(int numSamples, double toBeat) noexcept {
        index_ += numSamples;
        samplesSinceSync_ += numSamples;
        nextBeat_ = std::max(nextBeat_, toBeat);
        if (numSamples > 0)
            afterJump_ = false;
    }

    double sampleRate_ = 48000.0;
    double tempo_ = 120.0;
    bool playing_ = false;
    BeatGrid grid_;
    std::int64_t index_ = 0; // next sample on the grid
    double nextBeat_ = 0.0;  // the notes before this beat are done
    double hostError_ = 0.0; // host position minus our position at the last sync
    int samplesSinceSync_ = 0;
    bool afterJump_ = false; // no sample since the start or the last jump
    bool wrappedSinceSync_ = false;
    bool looping_ = false;
    double loopStart_ = 0.0;
    double loopEnd_ = 0.0;
};

} // namespace octet
