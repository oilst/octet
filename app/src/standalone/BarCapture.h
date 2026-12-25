// Finds the bar lines in the output of the processor and keeps the samples for the writer (requirement A4).
//
// The audio thread writes to a ring buffer, and the thread of the writer reads from it. The class has no
// thread and no file. It counts samples from the first block of the playback, so rounding errors do not add
// up. The sound comes later than the position, by the latency: the first frame of the recording is the output
// `latency` samples after the bar line.
#pragma once
#include "plugin/OutputTap.h"
#include <atomic>
#include <cstdint>
#include <vector>

namespace octet {

/// Why a recording ended.
enum class CaptureEnd {
    pressed,        // the user ended it
    cancelled,      // the user pressed the button before the first bar line
    stopped,        // the user stopped the transport
    closed,         // the app ends
    audioChanged,   // the audio device or its settings change
    noAudio,        // no more audio blocks
    sessionChanged, // a different session opens
    jumped,         // the position or the tempo jumps
    tooSlow,        // the ring buffer is full
    writeFailed,    // set by the recorder
    tooLong         // set by the recorder
};

class BarCapture final : public OutputTap {
public:
    enum class Phase {
        idle,      // no recording
        waiting,   // for the first bar line
        recording, // the end is not known
        ending,    // the end is known
        done       // all samples are in the ring buffer
    };

    // --- message thread ---
    /// Only in `idle`. Allocates the ring buffer.
    void prepare(double sampleRate);
    /// Only in `idle`, after prepare(). The capture then waits for a bar line.
    void arm(int latency) noexcept;
    /// The recording ends at the next bar line. Before the first bar line, this cancels it.
    void requestEnd() noexcept { endRequested_.store(true, std::memory_order_release); }
    /// `done` becomes `idle`. The writer must be at its end.
    void release() noexcept;

    // --- no block runs ---
    /// Ends at once, at the last full bar that is complete in the ring buffer. It does nothing in `idle` and
    /// `done`.
    void interrupt(CaptureEnd) noexcept;

    // --- any thread ---
    Phase phase() const noexcept { return phase_.load(std::memory_order_acquire); }
    /// The number of full bars until now.
    int bars() const noexcept { return bars_.load(std::memory_order_relaxed); }
    /// Only in `done`.
    CaptureEnd end() const noexcept { return end_.load(std::memory_order_relaxed); }

    // --- writer ---
    /// The number of frames up to the last full bar, from the start of the recording. An unfinished bar is
    /// never in it.
    std::int64_t readyFrames() const noexcept { return ready_.load(std::memory_order_acquire); }
    /// The next ready frames, and their number. A second call gives the frames after the end of the ring
    /// buffer.
    StereoBuffer peek(int& count) noexcept;
    void consume(int count) noexcept;

    // --- audio thread ---
    void takeOutput(const Transport& start, StereoBuffer main, int numSamples) noexcept override;
    void audioInterrupted() noexcept override { interrupt(CaptureEnd::audioChanged); }

private:
    static constexpr std::int64_t kUnknown = -1;

    void setPhase(Phase phase) noexcept { phase_.store(phase, std::memory_order_release); }
    bool isIn(Phase phase) const noexcept { return phase_.load(std::memory_order_relaxed) == phase; }
    /// The audio thread calls it as its last step, because it must not use the members below after `done`.
    void finish(CaptureEnd) noexcept;
    void startGrid(const Transport&) noexcept;
    std::int64_t line(int bar) const noexcept;
    bool isPastEnd() const noexcept;
    bool follows(const Transport&) const noexcept;
    void endAtNextLine() noexcept;
    void endAtLastLine(CaptureEnd) noexcept;
    void copy(std::int64_t position, StereoBuffer main, int numSamples) noexcept;
    void write(StereoBuffer source, int numSamples) noexcept;
    void countBars() noexcept;

    std::atomic<Phase> phase_{Phase::idle};
    std::atomic<bool> endRequested_{false};
    std::atomic<int> bars_{0};
    std::atomic<CaptureEnd> end_{CaptureEnd::pressed};

    std::vector<float> left_, right_;
    double sampleRate_ = 0.0;
    std::atomic<std::int64_t> ready_{0};    // the audio thread increases it
    std::atomic<std::int64_t> consumed_{0}; // the writer increases it

    // From arm() to `done`, only the audio thread uses these members. A position is a number of samples after
    // the first sample of the first block that plays.
    int latency_ = 0;
    bool hasGrid_ = false;
    double firstBeat_ = 0.0;
    double tempo_ = 0.0;
    double samplesPerBar_ = 0.0;
    double offset_ = 0.0;               // position of the first bar line, not rounded
    std::int64_t start_ = 0;            // the same, rounded
    std::int64_t position_ = 0;         // of the next block
    std::int64_t written_ = 0;          // frames in the ring buffer since the start
    std::int64_t endFrame_ = kUnknown;  // the number of frames of the complete recording
    CaptureEnd cause_ = CaptureEnd::pressed; // of endFrame_
};

} // namespace octet
