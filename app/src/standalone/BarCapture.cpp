#include "standalone/BarCapture.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace octet {
namespace {

/// A bar has 4 seconds at most (60 BPM), so the disk can stop for 8 seconds.
constexpr double kRingSeconds = 12.0;

/// The engine rounds in the same way: a note at this position starts at this sample.
std::int64_t rounded(double position) noexcept {
    return static_cast<std::int64_t>(std::floor(position + 0.5));
}

} // namespace

void BarCapture::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    // The zeros make sure that the system gives the memory now and not to the audio thread.
    left_.assign(static_cast<std::size_t>(std::ceil(kRingSeconds * sampleRate)), 0.0f);
    right_ = left_;
    ready_ = consumed_ = 0; // the writer starts before arm()
    end_ = CaptureEnd::pressed;
}

void BarCapture::arm(int latency) noexcept {
    latency_ = latency;
    hasGrid_ = false;
    position_ = written_ = 0;
    endFrame_ = kUnknown;
    bars_ = 0;
    ready_ = consumed_ = 0;
    endRequested_ = false;
    setPhase(Phase::waiting);
}

void BarCapture::release() noexcept {
    if (phase() == Phase::done) // all writes of the audio thread come before it
        setPhase(Phase::idle);
}

void BarCapture::interrupt(CaptureEnd cause) noexcept {
    if (!isIn(Phase::idle) && !isIn(Phase::done))
        finish(cause);
}

void BarCapture::finish(CaptureEnd cause) noexcept {
    end_.store(cause, std::memory_order_relaxed);
    setPhase(Phase::done);
}

StereoBuffer BarCapture::peek(int& count) noexcept {
    const auto consumed = consumed_.load(std::memory_order_relaxed);
    const auto size = static_cast<std::int64_t>(left_.size());
    const auto first = consumed % size;
    count = static_cast<int>(std::min(readyFrames() - consumed, size - first));
    return {left_.data() + first, right_.data() + first};
}

void BarCapture::consume(int count) noexcept {
    consumed_.fetch_add(count, std::memory_order_release);
}

void BarCapture::startGrid(const Transport& transport) noexcept {
    hasGrid_ = true;
    firstBeat_ = transport.beat;
    tempo_ = transport.tempo;
    const double samplesPerBeat = 60.0 * sampleRate_ / tempo_;
    samplesPerBar_ = kBeatsPerBar * samplesPerBeat;
    const auto offsetOf = [&](double bar) { return (kBeatsPerBar * bar - firstBeat_) * samplesPerBeat; };
    // The first bar line that is not before the first sample. It can be before it by a rounding error.
    double bar = std::floor(firstBeat_ / kBeatsPerBar);
    while (rounded(offsetOf(bar)) < 0)
        bar += 1.0;
    offset_ = offsetOf(bar);
    start_ = rounded(offset_);
}

/// The bar line after this number of bars, as a frame of the recording.
std::int64_t BarCapture::line(int bar) const noexcept {
    return rounded(offset_ + bar * samplesPerBar_) - start_;
}

/// The position is after the end, and only the last samples of the sound are missing.
bool BarCapture::isPastEnd() const noexcept {
    return endFrame_ != kUnknown && position_ - start_ >= endFrame_;
}

/// False after a stop, a jump or a change of the tempo.
bool BarCapture::follows(const Transport& transport) const noexcept {
    const double beatsPerSample = tempo_ / (60.0 * sampleRate_);
    const double expected = firstBeat_ + static_cast<double>(position_) * beatsPerSample;
    return transport.playing && transport.tempo == tempo_ &&
           std::abs(transport.beat - expected) <= beatsPerSample;
}

void BarCapture::endAtNextLine() noexcept {
    int bar = std::max(1, bars());
    while (line(bar) < position_ - start_)
        ++bar;
    endFrame_ = line(bar);
    cause_ = CaptureEnd::pressed;
    setPhase(Phase::ending);
}

void BarCapture::endAtLastLine(CaptureEnd cause) noexcept {
    int bar = bars();
    while (line(bar + 1) <= position_ - start_)
        ++bar;
    endFrame_ = line(bar);
    cause_ = cause;
    setPhase(Phase::ending);
}

void BarCapture::takeOutput(const Transport& transport, StereoBuffer main, int numSamples) noexcept {
    const auto phaseBefore = phase(); // after `waiting`, all other members are correct
    if (phaseBefore == Phase::idle || phaseBefore == Phase::done)
        return;
    const bool endRequested = endRequested_.load(std::memory_order_acquire);
    if (isIn(Phase::waiting) && endRequested)
        return finish(CaptureEnd::cancelled);
    if (!hasGrid_) {
        if (!transport.playing)
            return;
        startGrid(transport);
    }
    if (!isPastEnd() && !follows(transport)) {
        const auto cause = transport.playing ? CaptureEnd::jumped : CaptureEnd::stopped;
        if (isIn(Phase::waiting))
            return finish(cause);
        endAtLastLine(cause);
    }
    if (isIn(Phase::recording) && endRequested)
        endAtNextLine();
    if (isIn(Phase::waiting) && position_ + numSamples > start_)
        setPhase(Phase::recording);
    // The position moves first, because the message thread can use all members after `done`.
    const auto position = std::exchange(position_, position_ + numSamples);
    copy(position, main, numSamples);
}

/// Takes the samples of the block that belong to the recording. The block starts at `position`.
void BarCapture::copy(std::int64_t position, StereoBuffer main, int numSamples) noexcept {
    const std::int64_t before = start_ + latency_ - position; // samples before the first frame
    const int skipped = static_cast<int>(std::clamp<std::int64_t>(before, 0, numSamples));
    std::int64_t count = numSamples - skipped;
    if (endFrame_ != kUnknown)
        count = std::clamp<std::int64_t>(endFrame_ - written_, 0, count);
    const auto space = static_cast<std::int64_t>(left_.size()) -
                       (written_ - consumed_.load(std::memory_order_acquire));
    if (count > space)
        return finish(CaptureEnd::tooSlow);
    write({main.left + skipped, main.right + skipped}, static_cast<int>(count));
    countBars();
    if (endFrame_ != kUnknown && written_ >= endFrame_)
        finish(cause_);
}

void BarCapture::write(StereoBuffer source, int numSamples) noexcept {
    const auto size = static_cast<std::int64_t>(left_.size());
    const auto first = written_ % size;
    const auto untilEnd = static_cast<int>(std::min<std::int64_t>(numSamples, size - first));
    const auto copyTo = [&](std::vector<float>& ring, const float* samples) {
        std::copy_n(samples, untilEnd, ring.data() + first);
        std::copy_n(samples + untilEnd, numSamples - untilEnd, ring.data());
    };
    copyTo(left_, source.left);
    copyTo(right_, source.right);
    written_ += numSamples;
}

/// The writer gets the samples of a bar only when the bar is complete.
void BarCapture::countBars() noexcept {
    for (int bar = bars() + 1; line(bar) <= written_; ++bar) {
        ready_.store(line(bar), std::memory_order_release);
        bars_.store(bar, std::memory_order_relaxed);
    }
}

} // namespace octet
