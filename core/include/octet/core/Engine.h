// The audio engine: plays the loaded instruments, mixes them and measures levels.
//
// Threads: process() belongs to the audio thread and is real-time safe (H7). All other functions belong to
// one control thread (the message thread), except the functions marked "any thread".
#pragma once
#include "octet/core/Backend.h"
#include "octet/core/Sequencer.h"
#include <array>
#include <cstdint>
#include <memory>
#include <optional>

namespace octet {

/// Host position at the first sample of a block.
struct Transport {
    bool playing = false;
    double beat = 0.0; // quarter notes from the start of the song
    double tempo = 120.0;
    bool looping = false; // the host loop, not the session loop
    double loopStartBeat = 0.0;
    double loopEndBeat = 0.0;
};

struct StereoBuffer {
    float* left = nullptr;
    float* right = nullptr;
};

struct OutputBuffers {
    StereoBuffer main;
    std::array<StereoBuffer, kMaxTracks> slots; // null pointers for outputs that the host does not use
};

class Engine {
public:
    /// A clock in nanoseconds for the overload protection. The audio thread calls it, so it must not lock or
    /// call the system. Null is the steady clock of the system. Tests give their own clock.
    using Clock = std::int64_t (*)() noexcept;
    explicit Engine(Clock = nullptr);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // --- control thread; audio stopped ---
    /// Allocates all buffers and clears all delay lines, meters and smoothers. Keeps programs.
    void prepare(double sampleRate, int maxBlockSize);
    /// Total constant delay to report to the host.
    int latencySamples() const noexcept;

    // --- control thread; audio can run ---
    /// What a slot plays. `instrument` can be the one that plays now: then only the notes and gain change.
    struct Program {
        std::shared_ptr<Instrument> instrument;
        Pattern pattern;
        double gain = 1.0;
        std::array<Knob, kKnobCount> knobs; // ranges, to change a knob position into a native value
        /// Only for a new version, together with calls of setKnob() for its positions. The audio thread can
        /// write an old position again just before it takes the program. In the first block, a knob that has
        /// its position `from` then uses `to`. All other values of setKnob() are newer and win.
        struct KnobChange {
            std::array<float, kKnobCount> from{};
            std::array<float, kKnobCount> to{};
        };
        std::optional<KnobChange> knobChange{};
    };
    /// The audio thread takes the program at the start of a block. A replaced instrument rings out (B5, B8).
    void setProgram(int slot, Program);
    void clearProgram(int slot); // the instrument rings out
    /// As clearProgram, for a slot that loses its track. The old sound keeps the mix gain that it has now, so
    /// the mix values of the next track in this slot do not make it louder (a muted track stays silent).
    void releaseSlot(int slot);
    /// Destroys programs that the audio thread released. Call it regularly, for example from a timer.
    void collectGarbage();

    // --- any thread, wait-free ---
    /// The next process() call starts from silence: no tails, no delay lines, and each instrument is in its
    /// start state. The host uses this between two passes (H3).
    void reset() noexcept;
    /// If on, process() stops the most expensive instrument when the instruments together need more time than
    /// the audio lasts, in two windows of half a second in sequence. It is off by default. Keep it off for
    /// offline rendering, where slow is correct.
    void setOverloadProtection(bool on) noexcept;
    /// True if the protection stopped the current instrument of the slot. A new instrument sets it to false.
    /// The stopped instrument does not start again after a reset, a new pattern or the end of the protection.
    bool stoppedByOverload(int slot) const noexcept;
    void setVolume(int slot, float volume) noexcept; // 0..1
    void setPan(int slot, float pan) noexcept;       // -1..1
    void setMute(int slot, bool) noexcept;
    void setSolo(int slot, bool) noexcept;                     // additive; mute wins (T9)
    void setKnob(int slot, int knob, float position) noexcept; // normalised 0..1
    std::array<float, kKnobCount> knobPositions(int slot) const noexcept;
    /// Highest absolute sample after the fader since the last call, then resets it (T10).
    float takePeak(int slot) noexcept;
    float takeMainPeak() noexcept;
    /// Position in beats of the last block, or a negative number if stopped.
    double playPosition() const noexcept;

    // --- audio thread ---
    /// Overwrites all non-null outputs. numSamples can be any number from 0 to maxBlockSize.
    /// The main output has the sum of all tracks after a limiter; no sample is above full scale (Q7).
    void process(const Transport&, const OutputBuffers&, int numSamples) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace octet
