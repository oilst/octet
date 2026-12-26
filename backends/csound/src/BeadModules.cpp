// The grain synth, the grains and the echo of Beads as opcodes (F10). The effects give only the wet signal.
// The headers of the original come first, because Csound has macros with the names of its template
// parameters.
#include "beads/dsp/processor.h"
#include "beads/dsp/synth.h"

#include "ModuleRunner.h"

namespace octet::csound {
namespace {

constexpr int kBeadsRate = 48000;
constexpr int kBeadsBlock = 12;
using Reverb = std::array<std::uint16_t, 32768>;

/// The spread selects how far each grain can be from the value: 1 is the complete range.
beads::RandomizedParameter parameter(double value, double spread = 0.0) {
    return {static_cast<float>(value), static_cast<float>(spread), 0.0F, false};
}

/// A spread of 1 could give the value 1, and the original then reads after the end of its waves.
double spreadOf(double value) {
    return limited(value, 0.0, 0.999);
}

/// The knob for grains at random times, from the grains in one second.
float densityOf(double rate) {
    return static_cast<float>(1.0 + std::log2(limited(rate, 0.4, 50.0) / 65.4) / 16.0);
}

/// The knob for the length of a grain. From 0.98 on, the original changes to its delay mode.
double grainSize(double seconds) {
    return 1.0 / 3.0 + (1.0 - std::log2(4.0 / limited(seconds, 0.01, 3.0)) / 9.225) / 1.5;
}

/// kfreq, krate, ksize, kwave, kspread, ibank. The original has almost the same peak for all arguments, so
/// this source needs no level map.
class GrainSynth {
public:
    static constexpr int kArguments = 6;
    static constexpr int kBlockSize = kBeadsBlock;
    static constexpr int kRate = kBeadsRate;
    static constexpr int kInputs = 0;
    static constexpr int kOutputs = 2;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments&) { synth_.Init(reverb_.data()); }

    void render(const Arguments& arguments, float* const* audio) {
        const auto [frequency, rate, size, wave, spread, bank] = arguments;
        const double pitch = 12.0 * std::log2(limited(frequency, 20.0, 12000.0) / beads::kWavetableRootNote);
        const beads::Parameters parameters{parameter(unit(wave), spreadOf(spread)),
                                           parameter(grainSize(size)), parameter(0.65), parameter(pitch),
                                           false};
        const beads::Processor::MixParameters mix{bankKnob(choice(bank, 10)), 1.0F, 0.0F, false};
        const std::array<bool, kBlockSize> freeze{};
        std::array<beads::FloatFrame, kBlockSize> output;
        synth_.Render(beads::SEED_BUTTON_STATE_LOCKED, nullptr, freeze.data(),
                      beads::Synth::RESOLUTION_16_BIT, {densityOf(rate), 0.0F}, parameters, mix,
                      output.data(), output.size());
        for (std::size_t i = 0; i < output.size(); ++i) {
            audio[0][i] = output[i].l;
            audio[1][i] = output[i].r;
        }
    }

private:
    /// The rights of the waves in the banks 6 and 7 are not clear, so the opcode has no number for them.
    static float bankKnob(int bank) {
        const int original = bank < 6 ? bank : bank + 2;
        return (static_cast<float>(original) + 0.5F) / static_cast<float>(beads::kNumBanks);
    }

    beads::Synth synth_;
    Reverb reverb_;
};

/// The wet signal of the original is this much louder than its input.
constexpr float kWetGain = 1.5F;

/// The knobs of the original for one block.
struct EffectSettings {
    beads::ModulatedParameter density{};
    beads::Parameters parameters{};
    float feedback = 0.0F;
    float reverb = 0.0F;
    bool freeze = false;
    float gain = 1.0F; // for the output
};

template <typename Mode>
class BeadsEffect {
public:
    static constexpr int kArguments = Mode::kArguments;
    static constexpr int kBlockSize = kBeadsBlock;
    static constexpr int kRate = kBeadsRate;
    static constexpr int kInputs = 2;
    static constexpr int kOutputs = 2;
    static constexpr bool kStopsAtOne = true; // the limiter of the original is too slow for the first samples
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments& arguments) {
        std::array<std::uint8_t*, 3> banks{};
        for (std::size_t i = 0; i < banks.size(); ++i)
            banks[i] = memory_[i].data();
        processor_.Init(banks.data(), reverb_.data());
        Mode::start(processor_, arguments);
        smooth_ = arguments;
    }

    void render(const Arguments& arguments, float* const* audio) {
        Mode::smooth(smooth_, arguments);
        const EffectSettings settings = Mode::settings(arguments, smooth_);
        std::array<bool, kBlockSize> freeze{};
        freeze.fill(freeze_.permits(audio, kBlockSize, kRate, 4) && settings.freeze);
        std::array<beads::FloatFrame, kBlockSize> input;
        std::array<beads::FloatFrame, kBlockSize> output;
        for (std::size_t i = 0; i < input.size(); ++i)
            input[i] = {audio[0][i] * Mode::kInputGain, audio[1][i] * Mode::kInputGain};
        const beads::Processor::MixParameters mix{settings.feedback, 1.0F, settings.reverb, false};
        processor_.Process(beads::SEED_BUTTON_STATE_LOCKED, nullptr, freeze.data(), settings.density,
                           settings.parameters, mix, input.data(), output.data(), output.size());
        for (std::size_t i = 0; i < output.size(); ++i) {
            audio[0][i] = output[i].l * settings.gain;
            audio[1][i] = output[i].r * settings.gain;
        }
    }

private:
    beads::Processor processor_;
    Arguments smooth_;
    FreezeGate freeze_;
    alignas(16) std::array<std::array<std::uint8_t, 262144>, 3> memory_;
    Reverb reverb_;
};

/// krate, ksize, kposition, kspread, kpitch, kfeedback, kreverb, kfreeze
struct Texture {
    static constexpr int kArguments = 8;
    static constexpr float kInputGain = 1.25F / kWetGain; // the grains have pauses
    using Arguments = std::array<double, kArguments>;

    static void start(beads::Processor&, const Arguments&) {} // Init selects the clean memory with 16 bits

    static void smooth(Arguments& smooth, const Arguments& arguments) {
        smoothArguments(smooth, arguments, kBeadsBlock, kBeadsRate);
    }

    /// A grain takes the first five arguments at its start and keeps them, so they need no smoothing.
    static EffectSettings settings(const Arguments& a, const Arguments& smooth) {
        constexpr double kMemorySeconds = 3.989;
        EffectSettings settings;
        settings.density = {densityOf(a[0]), 0.0F};
        settings.parameters = {parameter(unit(a[2] / kMemorySeconds), spreadOf(a[3])),
                               parameter(grainSize(a[1])), parameter(0.6),
                               parameter(limited(a[4], -24.0, 24.0)), false};
        settings.feedback = feedbackKnob(unit(smooth[5]));
        settings.reverb = unit(smooth[6]);
        settings.freeze = a[7] > 0.5;
        return settings;
    }

private:
    /// From 0.7 on, most grains become louder and louder and never stop. So the highest value is 0.65. A low
    /// value stays almost the same.
    static float feedbackKnob(double value) { return static_cast<float>(value / (1.0 + 0.55 * value)); }
};

/// ktime, kfeedback, kreverb, itape
struct Echo {
    static constexpr int kArguments = 4;
    static constexpr float kInputGain = 1.0F / kWetGain;
    using Arguments = std::array<double, kArguments>;

    static void start(beads::Processor& processor, const Arguments& arguments) {
        if (isTape(arguments))
            processor.Configure(beads::Processor::MEDIA_DIRTY_TAPE, false);
        processor.StartDelayMode();
    }

    /// The time moves by one second in each second at most. The pitch then bends by one octave, as on tape. A
    /// faster change gives a click.
    static void smooth(Arguments& smooth, const Arguments& arguments) {
        constexpr double kMostStep = static_cast<double>(kBeadsBlock) / kBeadsRate;
        const double before = smooth[0];
        smoothArguments(smooth, arguments, kBeadsBlock, kBeadsRate);
        smooth[0] = std::clamp(smooth[0], before - kMostStep, before + kMostStep);
    }

    static EffectSettings settings(const Arguments& arguments, const Arguments& smooth) {
        const bool tape = isTape(arguments);
        const double memory = tape ? 16.0 : 4.0;    // seconds
        const double filters = tape ? 0.0045 : 0.0; // their delay in seconds
        const double seconds = limited(smooth[0], 0.02, 3.8) - filters;
        const double density = 0.5 - std::log2(memory / seconds) / 18.0;
        EffectSettings settings;
        // The knob alone gives 31 ms or more on the tape. The second input makes the time shorter.
        settings.density = {static_cast<float>(std::max(density, 0.0)),
                            static_cast<float>(std::max(-density, 0.0) * 18.0 / 5.0)};
        settings.parameters = {parameter(0.0), parameter(1.0), parameter(0.0), parameter(0.0), false};
        settings.feedback = feedbackKnob(smooth[1]);
        settings.reverb = unit(smooth[2]);
        settings.gain = tape ? 1.0F / (1.0F + 0.75F * settings.feedback) : 1.0F;
        return settings;
    }

private:
    static bool isTape(const Arguments& arguments) { return arguments[3] > 0.5; }

    /// Each echo has the level of the echo before it, multiplied by 1.5 * knob * knob. Without this function,
    /// the echoes become louder and louder from 0.82 on. The value 0.6 stays 0.6. The highest value is 0.93,
    /// because at 1 some tones never end.
    static float feedbackKnob(double value) {
        return static_cast<float>(std::sqrt(std::pow(limited(value, 0.0, 0.93), 1.2) / 1.5));
    }
};

} // namespace

std::span<const ModuleEntry> beadModules() {
    static constexpr std::array kEntries = {
        moduleEntry<GrainSynth>("syn_grains", "kkkkkki"),
        moduleEntry<BeadsEffect<Texture>>("fx_texture", "aakkkkkkkk"),
        moduleEntry<BeadsEffect<Echo>>("fx_echo", "aakkki"),
    };
    return kEntries;
}

} // namespace octet::csound
