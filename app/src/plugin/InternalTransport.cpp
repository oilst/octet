#include "plugin/InternalTransport.h"

namespace octet {

void InternalTransport::play() noexcept {
    setPosition(0.0);
    playing_.store(true, std::memory_order_release);
}

void InternalTransport::stop() noexcept {
    playing_.store(false, std::memory_order_release);
}

void InternalTransport::setPosition(double beat) noexcept {
    seekBeat_.store(beat, std::memory_order_relaxed);
    seekCount_.fetch_add(1, std::memory_order_release);
}

void InternalTransport::setTempo(double beatsPerMinute) noexcept {
    if (beatsPerMinute > 0.0)
        tempo_.store(beatsPerMinute, std::memory_order_relaxed);
}

double InternalTransport::beatNow() const noexcept {
    return anchorBeat_ + static_cast<double>(samplesSinceAnchor_) * anchorTempo_ / (60.0 * anchorSampleRate_);
}

void InternalTransport::moveAnchor(double beat) noexcept {
    anchorBeat_ = beat;
    samplesSinceAnchor_ = 0;
}

Transport InternalTransport::advance(double sampleRate, int numSamples) noexcept {
    const bool playing = isPlaying();
    const double tempo = tempo_.load(std::memory_order_relaxed);

    if (const auto seeks = seekCount_.load(std::memory_order_acquire); seeks != seenSeeks_) {
        seenSeeks_ = seeks;
        moveAnchor(seekBeat_.load(std::memory_order_relaxed));
    }
    if (tempo != anchorTempo_ || sampleRate != anchorSampleRate_) {
        moveAnchor(beatNow());
        anchorTempo_ = tempo;
        anchorSampleRate_ = sampleRate;
    }

    Transport transport;
    transport.playing = playing;
    transport.beat = beatNow();
    transport.tempo = tempo;
    if (playing)
        samplesSinceAnchor_ += numSamples;
    position_.store(beatNow(), std::memory_order_relaxed);
    return transport;
}

} // namespace octet
