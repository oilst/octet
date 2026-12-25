// The clock of the standalone app (requirement A1). It also runs in a host that gives no position.
#pragma once
#include "octet/core/Engine.h"
#include <atomic>
#include <cstdint>

namespace octet {

/// The position is always calculated from an anchor and a count of samples, so rounding errors do not add up.
class InternalTransport {
public:
    // Any thread, wait-free.
    void play() noexcept; // from the start of the loop
    void stop() noexcept;
    void setPosition(double beat) noexcept;
    void setTempo(double beatsPerMinute) noexcept;
    bool isPlaying() const noexcept { return playing_.load(std::memory_order_acquire); }
    double tempo() const noexcept { return tempo_.load(std::memory_order_relaxed); }
    /// Position in beats after the last block.
    double position() const noexcept { return position_.load(std::memory_order_relaxed); }

    // Audio thread only.
    /// Gives the transport for the first sample of a block, then moves on by numSamples.
    Transport advance(double sampleRate, int numSamples) noexcept;

private:
    double beatNow() const noexcept;
    void moveAnchor(double beat) noexcept;

    std::atomic<bool> playing_{false};
    std::atomic<double> tempo_{120.0};
    std::atomic<double> position_{0.0};
    std::atomic<double> seekBeat_{0.0};
    std::atomic<std::uint32_t> seekCount_{0};

    std::uint32_t seenSeeks_ = 0;
    double anchorBeat_ = 0.0;
    std::int64_t samplesSinceAnchor_ = 0;
    double anchorTempo_ = 120.0;
    double anchorSampleRate_ = 48000.0;
};

} // namespace octet
