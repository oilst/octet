// The drums, the plucked sounds and the FM sounds of Plaits as opcodes, and its low-pass gate (F8). They
// start with the note and have their own envelope.
#include "ModuleRunner.h"
#include "PlaitsPitch.h"
#include "SixFmPatches.h"
#include "plaits/dsp/drums/analog_bass_drum.h"
#include "plaits/dsp/drums/analog_snare_drum.h"
#include "plaits/dsp/drums/hi_hat.h"
#include "plaits/dsp/drums/synthetic_bass_drum.h"
#include "plaits/dsp/drums/synthetic_snare_drum.h"
#include "plaits/dsp/engine/engine.h"
#include "plaits/dsp/envelope.h"
#include "plaits/dsp/fm/algorithms.h"
#include "plaits/dsp/fm/lfo.h"
#include "plaits/dsp/fm/voice.h"
#include "plaits/dsp/fx/low_pass_gate.h"
#include "plaits/dsp/fx/overdrive.h"
#include "plaits/dsp/physical_modelling/modal_voice.h"
#include "plaits/dsp/physical_modelling/string_voice.h"
#include "plaits/resources.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/random.h"
#include <complex>
#include <limits>
#include <numbers>
#include <numeric>

namespace octet::csound {
namespace {

constexpr float kAccent = 0.8F; // the original without a cable at its level input

/// The common part of the modules that get one trigger at the start of the note.
template <int count>
struct TriggeredModule {
    static constexpr int kArguments = count;
    static constexpr int kBlockSize = 12;
    static constexpr int kRate = 48000;
    static constexpr int kInputs = 0;
    static constexpr int kOutputs = 1;
    using Arguments = std::array<double, count>;

    bool takeTrigger() { return !std::exchange(isTriggered_, true); }
    static float pitchOf(const Arguments& arguments) {
        return plaits::NoteToFrequency(plaitsNote(arguments[0]));
    }

private:
    bool isTriggered_ = false;
};

/// kdrive, ktone, kdecay, imodel
class KickModule : public TriggeredModule<5> {
public:
    static const LevelMap& levels() {
        static const LevelMap& map = levelMapOf("syn_kick");
        return map;
    }

    void start(const Arguments&) {
        analog_.Init();
        synthetic_.Init();
        overdrive_.Init();
    }

    void render(const Arguments& a, float* const* audio) {
        const float f0 = pitchOf(a);
        const float drive = unit(a[1]);
        const float tone = unit(a[2]);
        const float decay = unit(a[3]);
        if (choice(a[4], 2) == 0) {
            analog_.Render(false, takeTrigger(), kAccent, f0, tone, decay, std::min(drive * 4.0F, 1.0F),
                           std::clamp(drive * 4.0F - 1.0F, 0.0F, 1.0F), audio[0], kBlockSize);
            const float strong = std::max(drive * 2.0F - 1.0F, 0.0F) * std::max(1.0F - 16.0F * f0, 0.0F);
            overdrive_.Process(0.5F + 0.5F * strong, audio[0], kBlockSize);
        } else {
            synthetic_.Render(false, takeTrigger(), kAccent, f0, tone, decay, 0.4F - 0.25F * decay * decay,
                              std::min(drive * 2.0F, 1.0F), std::max(drive * 2.0F - 1.0F, 0.0F), audio[0],
                              kBlockSize);
        }
    }

private:
    plaits::AnalogBassDrum analog_;
    plaits::SyntheticBassDrum synthetic_;
    plaits::Overdrive overdrive_;
};

/// ksnap, ktone, kdecay, imodel
class SnareModule : public TriggeredModule<5> {
public:
    static const LevelMap& levels() {
        static const LevelMap& map = levelMapOf("syn_snare");
        return map;
    }

    void start(const Arguments&) {
        analog_.Init();
        synthetic_.Init();
    }

    void render(const Arguments& a, float* const* audio) {
        const auto play = [&](auto& drum) {
            drum.Render(false, takeTrigger(), kAccent, pitchOf(a), unit(a[2]), unit(a[3]), unit(a[1]),
                        audio[0], kBlockSize);
        };
        if (choice(a[4], 2) == 0)
            play(analog_);
        else
            play(synthetic_);
    }

private:
    plaits::AnalogSnareDrum analog_;
    plaits::SyntheticSnareDrum synthetic_;
};

/// knoise, ktone, kdecay, imodel
class HatModule : public TriggeredModule<5> {
public:
    static const LevelMap& levels() {
        static const LevelMap& map = levelMapOf("syn_hat");
        return map;
    }

    void start(const Arguments&) {
        square_.Init();
        ring_.Init();
    }

    void render(const Arguments& a, float* const* audio) {
        std::array<float, kBlockSize> first{};
        std::array<float, kBlockSize> second{};
        const auto play = [&](auto& hat) {
            hat.Render(false, takeTrigger(), kAccent, pitchOf(a), unit(a[2]), unit(a[3]), unit(a[1]),
                       first.data(), second.data(), audio[0], kBlockSize);
        };
        if (choice(a[4], 2) == 0)
            play(square_);
        else
            play(ring_);
    }

private:
    plaits::HiHat<plaits::SquareNoise, plaits::SwingVCA, true, false> square_;
    plaits::HiHat<plaits::RingModNoise, plaits::LinearVCA, false, true> ring_;
};

/// kstiff, kbright, kdecay
class PluckModule : public TriggeredModule<4> {
public:
    static const LevelMap& levels() {
        static const LevelMap& map = levelMapOf("syn_pluck");
        return map;
    }

    void start(const Arguments&) {
        stmlib::BufferAllocator allocator(memory_.data(), memory_.size());
        voice_.Init(&allocator);
        voice_.Reset();
    }

    void render(const Arguments& a, float* const* audio) {
        std::array<float, kBlockSize> excitation{};
        std::array<float, kBlockSize> unused{};
        std::fill_n(audio[0], kBlockSize, 0.0F);
        const float bright = unit(a[2]);
        const bool isTrigger = takeTrigger();
        if (isTrigger)
            gain_ = chooseBurst(pitchOf(a), unit(a[1]));
        voice_.Render(false, isTrigger, kAccent, pitchOf(a), unit(a[1]), bright * bright, unit(a[3]),
                      excitation.data(), audio[0], unused.data(), kBlockSize);
        for (int i = 0; i < kBlockSize; ++i)
            audio[0][i] *= gain_;
    }

private:
    static constexpr std::array<double, 4> kWeights = {1.0, 0.7, 0.5, 0.3}; // of the first partials

    /// The string keeps a burst of noise with the length of one period. The original has a random energy in
    /// each partial, so equal notes differ by up to 16 dB. This selects the most even of some bursts, and
    /// gives the factor that makes its level normal.
    static float chooseBurst(float frequency, float stiff) {
        constexpr int kBursts = 8;
        const std::uint32_t first = stmlib::Random::state();
        std::uint32_t best = first;
        double bestError = std::numeric_limits<double>::max();
        double bestLevel = 1.0;
        for (std::uint32_t i = 0; i < kBursts; ++i) {
            const std::uint32_t seed = first + i * 0x9E3779B9U;
            const std::array<double, 4> energies = burstEnergies(seed, frequency, stiff);
            double error = 0.0;
            double level = 0.0;
            for (std::size_t k = 0; k < energies.size(); ++k) {
                const double difference = std::log(std::max(energies[k], 1.0e-6));
                error += kWeights[k] * difference * difference;
                level += kWeights[k] * energies[k] / std::reduce(kWeights.begin(), kWeights.end());
            }
            if (error < bestError) {
                bestError = error;
                best = seed;
                bestLevel = level;
            }
        }
        stmlib::Random::Seed(best);
        return static_cast<float>(std::clamp(1.0 / std::sqrt(bestLevel), 0.5, 2.0));
    }

    /// The energy of the first partials in the burst that a seed makes. The mean of many bursts is 1.
    static std::array<double, 4> burstEnergies(std::uint32_t seed, float frequency, float stiff) {
        stmlib::Random::Seed(seed);
        const int size = static_cast<int>(1.0F / frequency);
        const std::complex<double> step = std::polar(1.0, 2.0 * std::numbers::pi / std::max(size, 1));
        std::complex<double> turn = 1.0;
        std::array<std::complex<double>, 4> sums{};
        for (int i = 0; i < size; ++i) {
            // A stiff string also takes random numbers, after each block of the burst.
            if (i > 0 && i % kBlockSize == 0 && stiff > 0.26F)
                for (int skipped = 0; skipped < kBlockSize; ++skipped)
                    stmlib::Random::GetWord();
            const double sample = 2.0 * stmlib::Random::GetFloat() - 1.0;
            std::complex<double> partial = turn;
            for (std::complex<double>& sum : sums) {
                sum += sample * partial;
                partial *= turn;
            }
            turn *= step;
        }
        std::array<double, 4> energies{};
        std::ranges::transform(sums, energies.begin(), [size](const std::complex<double>& sum) {
            return std::norm(sum) * 3.0 / std::max(size, 1);
        });
        return energies;
    }

    float gain_ = 1.0F;
    plaits::StringVoice voice_;
    alignas(16) std::array<char, 8192> memory_;
};

/// kstructure, kbright, kdecay
class BarModule : public TriggeredModule<4> {
public:
    static const LevelMap& levels() {
        static const LevelMap& map = levelMapOf("syn_bar");
        return map;
    }

    void start(const Arguments& a) {
        voice_.Init();
        structure_ = unit(a[1]);
    }

    void render(const Arguments& a, float* const* audio) {
        std::array<float, kBlockSize> excitation{};
        std::array<float, kBlockSize> unused{};
        std::fill_n(audio[0], kBlockSize, 0.0F);
        structure_ += 0.01F * (unit(a[1]) - structure_);
        voice_.Render(false, takeTrigger(), kAccent, inTune(pitchOf(a), structure_), structure_, unit(a[2]),
                      unit(a[3]), excitation.data(), audio[0], unused.data(), kBlockSize);
    }

private:
    /// The original keeps the third partial at three times the frequency, so the first partial moves by up
    /// to 6 semitones with the structure. This puts it back. The formula is in resonator.cc of Plaits.
    static float inTune(float frequency, float structure) {
        float stiffness = stmlib::Interpolate(plaits::lut_stiffness, structure, 64.0F);
        float stretch = 1.0F + stiffness;
        stiffness *= stiffness < 0.0F ? 0.93F : 0.98F;
        stretch += stiffness;
        return std::min(frequency * stretch, 0.45F);
    }

    plaits::ModalVoice voice_;
    float structure_;
};

using Algorithms = plaits::fm::Algorithms<6>;

/// Call it before the audio thread needs it.
const Algorithms& algorithms() {
    struct Ready : Algorithms {
        Ready() { Init(); }
    };
    static const Ready made;
    return made;
}

/// ipatch, kbright, kdecay
class SixFmModule : public TriggeredModule<4> {
public:
    static const LevelMap& levels() {
        static const LevelMap& map = levelMapOf("syn_sixfm");
        return map;
    }

    void start(const Arguments& a) {
        const plaits::fm::Patch& patch =
            sixFmPatches()[static_cast<std::size_t>(choice(a[1], kSixFmPatchCount))];
        voice_.Init(&algorithms(), kRate);
        voice_.SetPatch(&patch);
        lfo_.Init(kRate);
        lfo_.Set(patch.modulations);
        lfo_.Reset();
        std::array<float, kBlockSize> unused{};
        std::array<float*, 1> output = {unused.data()};
        isOn_ = false;
        render(a, output.data()); // the first call only calculates the constants of the patch
        isOn_ = true;
    }

    void release() { isOn_ = false; }

    void render(const Arguments& a, float* const* audio) {
        lfo_.Step(kBlockSize);
        plaits::fm::Voice<6>::Parameters parameters{};
        parameters.gate = isOn_;
        parameters.note =
            static_cast<float>(69.0 + 12.0 * std::log2(limited(a[0], 1.0, 20000.0) / 440.0));
        parameters.velocity = kAccent;
        parameters.brightness = unit(a[2]);
        parameters.envelope_control = unit(a[3]);
        parameters.pitch_mod = lfo_.pitch_mod();
        parameters.amp_mod = lfo_.amp_mod();
        std::array<float, 3 * kBlockSize> buffer{};
        voice_.Render(parameters, buffer.data(), kBlockSize);
        for (std::size_t i = 0; i < kBlockSize; ++i)
            audio[0][i] = stmlib::SoftClip(buffer[i] * 0.25F);
    }

private:
    plaits::fm::Voice<6> voice_;
    plaits::fm::Lfo lfo_;
    bool isOn_;
};

/// aout lpgate asig, kdecay, kcolor
class GateModule {
public:
    static constexpr int kArguments = 2;
    static constexpr int kBlockSize = 12;
    static constexpr int kRate = kInstrumentRate; // no conversion, because it only filters its input
    static constexpr int kInputs = 1;
    static constexpr int kOutputs = 1;
    using Arguments = std::array<double, kArguments>;

    void setSampleRate(double sampleRate) { blockScale_ = 48000.0 / sampleRate; }

    void start(const Arguments&) {
        envelope_.Init();
        gate_.Init();
        envelope_.Trigger();
    }

    void render(const Arguments& a, float* const* audio) {
        const double color = unit(a[1]);
        // The envelope has a fast part at the start and a slow tail. This is the inverse of the time that the
        // original needs for a fall of 20 dB.
        const double decay = limited((std::log2(limited(a[0], 0.02, 20.0) / 0.105) + color) / 6.0, -0.5, 1.4);
        const double fast = 0.05 * std::exp2(-8.0 * decay);
        const double tail = 0.005 * std::exp2(-6.0 * decay + color);
        constexpr double kAttack = 12.0 / (0.0015 * 48000.0);
        const double fastStep = std::min(fast * blockScale_, 0.9);
        const double tailStep = std::min(tail * blockScale_, fastStep);
        envelope_.ProcessPing(static_cast<float>(kAttack * blockScale_), static_cast<float>(fastStep),
                              static_cast<float>(tailStep - fastStep), static_cast<float>(color));
        const float frequency =
            std::min(envelope_.frequency() * static_cast<float>(blockScale_), 0.49F);
        gate_.Process(envelope_.gain(), frequency, envelope_.hf_bleed(), audio[0], kBlockSize);
    }

private:
    double blockScale_;
    plaits::LPGEnvelope envelope_;
    plaits::LowPassGate gate_;
};

} // namespace

std::span<const ModuleEntry> drumModules() {
    sixFmPatches(); // not on the audio thread
    algorithms();
    static constexpr std::array kEntries = {
        moduleEntry<KickModule>("syn_kick", "kkkkko"),
        moduleEntry<SnareModule>("syn_snare", "kkkkko"),
        moduleEntry<HatModule>("syn_hat", "kkkkko"),
        moduleEntry<PluckModule>("syn_pluck", "kkkkk"),
        moduleEntry<BarModule>("syn_bar", "kkkkk"),
        moduleEntry<SixFmModule>("syn_sixfm", "kkikk"),
        moduleEntry<GateModule>("lpgate", "akk"),
    };
    return kEntries;
}

} // namespace octet::csound
