// An instrument for tests. Its output is exact and does not depend on the block size. It records its notes
// and its step values. A step value acts at its exact sample, without smoothing.
#pragma once
#include "octet/core/Backend.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

namespace octet::test {

enum class FakeSound {
    impulse,  // one sample with the value of the velocity for each note
    tone,     // a decaying tone with noise; knob 1 changes its level. The noise source runs all the time.
    constant, // the level, all the time
    silent,
    nan,
    infinity
};

class FakeInstrument : public Instrument {
public:
    struct Options {
        FakeSound sound = FakeSound::impulse;
        int latency = 32;
        float level = 0.5f;
        double sampleRate = 48000.0;
        double decaySeconds = 0.2;         // of `tone`, to -60 dB
        bool record = true;                // false for real-time tests
        std::function<void(int)> onRender; // gets the number of samples; for example, it moves a FakeClock
        std::function<void()> onDestroyed; // runs on the thread that destroys the instrument
    };
    struct HeardNote {
        std::int64_t sample = 0; // of the note event, without the latency
        int pitch = 0;
        float velocity = 0.0f;
        double durationSeconds = 0.0;
        bool operator==(const HeardNote&) const = default;
    };
    /// The step values from this sample on.
    struct HeardValues {
        std::int64_t sample = 0; // without the latency
        StepValues values;
        bool operator==(const HeardValues&) const = default;
    };

    FakeInstrument() : FakeInstrument(Options{}) {}
    explicit FakeInstrument(Options options)
        : options_(std::move(options)),
          decay_(static_cast<float>(std::pow(0.001, 1.0 / (options_.decaySeconds * options_.sampleRate)))) {}
    ~FakeInstrument() override {
        if (options_.onDestroyed)
            options_.onDestroyed();
    }

    void render(const RenderBlock& block) noexcept override {
        for (const NoteEvent& note : block.notes)
            start(note);
        auto change = block.stepValueEvents.begin();
        StepValues values = block.stepValues;
        for (int i = 0; i < block.numSamples; ++i) {
            for (; change != block.stepValueEvents.end() && change->sampleOffset <= i; ++change)
                values = change->values;
            use(values, i);
            const double knob = stepValues_.has(0) ? stepValues_.value[0] : block.knobs[0];
            const float value = nextSample(static_cast<float>(knob));
            block.left[i] = value;
            block.right[i] = options_.sound == FakeSound::tone ? value * 0.75f : value;
        }
        if (options_.onRender)
            options_.onRender(block.numSamples);
        renderedSamples_ += block.numSamples;
        ++renderCalls_;
        lastKnobs_ = block.knobs;
        lastTempo_ = block.tempo;
    }

    void releaseNotes() noexcept override {
        if (options_.record)
            releases_.push_back(renderedSamples_);
        for (FakeVoice& voice : voices_)
            voice.samplesToRelease = 0;
    }

    /// The records continue. Only the sound starts again.
    void reset() noexcept override {
        voices_ = {};
        stepValues_ = {};
        nextVoice_ = 0;
        random_ = 1;
        ++resets_;
    }

    int latencySamples() const noexcept override { return options_.latency; }
    bool failed() const noexcept override { return false; }

    // Read these only while no audio thread runs.
    const std::vector<HeardNote>& heard() const { return heard_; }
    /// Only the changes. Before the first one, there are no step values.
    const std::vector<HeardValues>& heardValues() const { return heardValues_; }
    const std::vector<std::int64_t>& releases() const { return releases_; }
    std::int64_t renderedSamples() const { return renderedSamples_; }
    int renderCalls() const { return renderCalls_; }
    int resets() const { return resets_; }
    const std::array<double, kKnobCount>& lastKnobs() const { return lastKnobs_; }
    double lastTempo() const { return lastTempo_; }

private:
    struct FakeVoice {
        int delay = -1; // samples to the first output; -1: not used
        std::int64_t samplesToRelease = 0;
        float phase = 0.0f;
        float step = 0.0f;
        float level = 0.0f;
    };

    void start(const NoteEvent& note) noexcept {
        if (options_.record)
            heard_.push_back(
                {renderedSamples_ + note.sampleOffset, note.pitch, note.velocity, note.durationSeconds});
        FakeVoice& voice = voices_[nextVoice_++ % voices_.size()];
        voice.delay = note.sampleOffset + options_.latency;
        voice.samplesToRelease = voice.delay + std::llround(note.durationSeconds * options_.sampleRate);
        voice.phase = 0.0f;
        voice.step = static_cast<float>(440.0 * std::exp2((note.pitch - 69) / 12.0) / options_.sampleRate);
        voice.level = note.velocity;
    }

    void use(const StepValues& values, int offset) noexcept {
        if (options_.record && values != stepValues_)
            heardValues_.push_back({renderedSamples_ + offset, values});
        stepValues_ = values;
    }

    float nextSample(float knob) noexcept {
        random_ = random_ * 1664525u + 1013904223u;
        switch (options_.sound) {
        case FakeSound::constant:
            return options_.level;
        case FakeSound::silent:
            return 0.0f;
        case FakeSound::nan:
            return std::numeric_limits<float>::quiet_NaN();
        case FakeSound::infinity:
            return std::numeric_limits<float>::infinity();
        case FakeSound::impulse:
        case FakeSound::tone:
            break;
        }
        const float noise = static_cast<float>(random_ >> 16) / 65536.0f - 0.5f;
        float sum = 0.0f;
        for (FakeVoice& voice : voices_)
            if (voice.delay >= 0)
                sum += options_.sound == FakeSound::impulse ? impulse(voice)
                                                            : tone(voice, noise) * (0.5f + knob);
        return sum;
    }

    static float impulse(FakeVoice& voice) noexcept { return voice.delay-- == 0 ? voice.level : 0.0f; }

    float tone(FakeVoice& voice, float noise) noexcept {
        const bool released = voice.samplesToRelease-- <= 0;
        if (voice.delay > 0) {
            --voice.delay;
            return 0.0f;
        }
        voice.phase += voice.step;
        voice.phase -= std::floor(voice.phase);
        voice.level *= released ? 0.99f : decay_;
        if (voice.level < 1e-6f)
            voice.delay = -1;
        return options_.level * voice.level * (4.0f * std::abs(voice.phase - 0.5f) - 1.0f + 0.1f * noise);
    }

    Options options_;
    float decay_;
    std::array<FakeVoice, 16> voices_{};
    std::size_t nextVoice_ = 0;
    std::uint32_t random_ = 1;
    std::int64_t renderedSamples_ = 0;
    int renderCalls_ = 0;
    int resets_ = 0;
    std::array<double, kKnobCount> lastKnobs_{};
    double lastTempo_ = 0.0;
    StepValues stepValues_;
    std::vector<HeardNote> heard_;
    std::vector<HeardValues> heardValues_;
    std::vector<std::int64_t> releases_;
};

} // namespace octet::test
