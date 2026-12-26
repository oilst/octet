// The struck, blown and bowed objects of Elements and the resonators of Rings as opcodes (F8).
#include "ModuleRunner.h"
#include "PlaitsPitch.h"
#include "elements/dsp/voice.h"
#include "rings/dsp/fm_voice.h"
#include "rings/dsp/limiter.h"
#include "rings/dsp/resonator.h"
#include "rings/dsp/string.h"
#include "stmlib/dsp/units.h"

namespace octet::csound {
namespace {

// --- Elements ---

/// The common part of the three ways to excite the object.
template <typename Exciter>
class ObjectModule {
public:
    static constexpr int kArguments = Exciter::kArguments + 5;
    static constexpr int kBlockSize = 16;
    static constexpr int kRate = 32000;
    static constexpr int kInputs = 0;
    static constexpr int kOutputs = 2;
    static constexpr double kGainHalfTime = 0.08;
    using Arguments = std::array<double, kArguments>;

    static const LevelMap& levels() {
        static const LevelMap& map = levelMapOf(Exciter::kName);
        return map;
    }

    void start(const Arguments&) {
        voice_.Init();
        isOn_ = true;
    }

    /// The bow and the breath continue in the release, and the envelope of the note ends them. Without
    /// them, the object is silent after a short time, so each note would have the same hard end.
    void release() { isOn_ = !Exciter::kEndsWithNote; }

    void render(const Arguments& a, float* const* audio) {
        elements::Patch patch{};
        patch.exciter_envelope_shape = 1.0F; // as long as the note
        patch.exciter_bow_timbre = 0.5F;
        patch.exciter_blow_meta = 0.5F;
        patch.exciter_blow_timbre = 0.5F;
        patch.exciter_strike_meta = 0.5F;
        patch.exciter_strike_timbre = 0.5F;
        patch.resonator_modulation_frequency = 0.5F / kRate;
        patch.resonator_modulation_offset = 0.1F;
        Exciter::set(&a[1], patch);
        const double* const object = &a[1 + Exciter::kArguments];
        patch.resonator_geometry = unit(object[0]);
        patch.resonator_brightness = unit(object[1]);
        patch.resonator_damping = unit(object[2]);
        patch.resonator_position = unit(object[3]);

        const float frequency = static_cast<float>(limited(a[0], 1.0, 15000.0) / kRate);
        constexpr float kStrength = 0.5F;
        const std::array<float, kBlockSize> silence{};
        std::array<float, kBlockSize> excitation{};
        std::array<float, kBlockSize> center{};
        std::array<float, kBlockSize> sides{};
        voice_.Process(patch, frequency, kStrength, isOn_, silence.data(), silence.data(), excitation.data(),
                       center.data(), sides.data(), kBlockSize);
        constexpr float kSpread = 0.5F;
        float highest = 0.0F;
        for (std::size_t i = 0; i < kBlockSize; ++i) {
            const float side = sides[i] * kSpread;
            audio[0][i] = stmlib::SoftLimit(center[i] + side);
            audio[1][i] = stmlib::SoftLimit(center[i] - side);
            highest = std::max(highest, std::abs(center[i]) + std::abs(side));
        }
        if (!(highest < 100.0F)) { // the original also starts again when its resonator is unstable
            voice_.Panic();
            std::fill_n(audio[0], kBlockSize, 0.0F);
            std::fill_n(audio[1], kBlockSize, 0.0F);
        }
    }

private:
    elements::Voice voice_;
    bool isOn_;
};

/// kmallet, khard
struct Strike {
    static constexpr int kArguments = 2;
    static constexpr std::string_view kName = "syn_struck";
    static constexpr bool kEndsWithNote = true;
    static void set(const double* a, elements::Patch& patch) {
        patch.exciter_strike_level = 0.8F;
        patch.exciter_strike_meta = unit(a[0]);
        patch.exciter_strike_timbre = unit(a[1]);
    }
};

/// kreed, kgrain, kair
struct Blow {
    static constexpr int kArguments = 3;
    static constexpr std::string_view kName = "syn_blown";
    static constexpr bool kEndsWithNote = false;
    static void set(const double* a, elements::Patch& patch) {
        // Up to two thirds, this value only changes the level, and `kamp` does this too.
        patch.exciter_blow_level = (2.0F + unit(a[0])) / 3.0F;
        patch.exciter_blow_meta = unit(a[1]);
        patch.exciter_blow_timbre = unit(a[2]);
    }
};

/// kbow
struct Bow {
    static constexpr int kArguments = 1;
    static constexpr std::string_view kName = "syn_bowed";
    static constexpr bool kEndsWithNote = false;
    static void set(const double* a, elements::Patch& patch) {
        // Alone, the bow needs two seconds to become loud. A soft stroke and a little air start the
        // vibration.
        patch.exciter_bow_level = 0.5F;
        patch.exciter_strike_level = 0.8F;
        patch.exciter_strike_timbre = 0.15F;
        patch.exciter_blow_level = 0.1F;
        patch.exciter_bow_timbre = unit(a[0]);
    }
};

// --- Rings ---

struct ResonatorBase {
    static constexpr int kBlockSize = 24;
    static constexpr int kRate = 48000;
    static constexpr int kInputs = 1;
    static constexpr int kOutputs = 2;

    static float pitchOf(double frequency) {
        return static_cast<float>(limited(frequency, 12.0, 20000.0) / kRate);
    }

protected:
    void init() {
        input_.Init();
        limiter_.Init();
    }

    /// A dark object also gets a dark excitation.
    void filterInput(float* audio, float bright) {
        const float open = bright * (2.0F - bright);
        const float cutoff = 0.4F * stmlib::SemitonesToRatio((open - 1.0F) * 108.0F);
        input_.set_f_q<stmlib::FREQUENCY_DIRTY>(std::min(cutoff, 0.499F), 0.8F);
        input_.Process<stmlib::FILTER_MODE_LOW_PASS>(audio, audio, kBlockSize);
    }

    /// The two outputs of the original have the odd and the even partials, or two pickups. The full distance
    /// would put the fundamental on one side.
    void finish(const float* first, const float* second, float* const* audio, float gain) {
        for (std::size_t i = 0; i < kBlockSize; ++i) {
            const float middle = 0.5F * (first[i] + second[i]);
            const float side = 0.15F * (first[i] - second[i]);
            audio[0][i] = middle + side;
            audio[1][i] = middle - side;
        }
        limiter_.Process(audio[0], audio[1], kBlockSize, gain);
    }

private:
    stmlib::Svf input_;
    rings::Limiter limiter_;
};

/// kfreq, kstructure, kbright, kdecay, kposition
class ModalModule : public ResonatorBase {
public:
    static constexpr int kArguments = 5;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments&) {
        init();
        resonator_.Init();
    }

    void render(const Arguments& a, float* const* audio) {
        const float bright = unit(a[2]);
        filterInput(audio[0], bright);
        resonator_.set_frequency(pitchOf(a[0]));
        resonator_.set_structure(unit(a[1]));
        resonator_.set_brightness(bright * bright);
        resonator_.set_damping(unit(a[3]));
        resonator_.set_position(unit(a[4]));
        std::array<float, kBlockSize> odd{};
        std::array<float, kBlockSize> even{};
        resonator_.Process(audio[0], odd.data(), even.data(), kBlockSize);
        finish(odd.data(), even.data(), audio, 2.8F);
    }

private:
    rings::Resonator resonator_;
};

/// kfreq, kstiff, kbright, kdecay, kposition
class StringModule : public ResonatorBase {
public:
    static constexpr int kArguments = 5;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments&) {
        init();
        string_.Init(true);
        dcBlocker_.Init(1.0F - 10.0F / kRate);
    }

    void render(const Arguments& a, float* const* audio) {
        const float bright = unit(a[2]);
        filterInput(audio[0], bright);
        dcBlocker_.Process(audio[0], kBlockSize);
        const float stiff = unit(a[1]);
        string_.set_dispersion(stiff < 0.24F   ? (stiff - 0.24F) * 4.166F
                               : stiff > 0.26F ? (stiff - 0.26F) * 1.35135F
                                               : 0.0F);
        string_.set_frequency(pitchOf(a[0]) * stiffPitch(stiff));
        string_.set_brightness(bright);
        string_.set_damping(unit(a[3]));
        string_.set_position(unit(a[4]));
        std::array<float, kBlockSize> first{};
        std::array<float, kBlockSize> second{};
        string_.Process(audio[0], first.data(), second.data(), kBlockSize);
        finish(first.data(), second.data(), audio, 1.4F);
    }

private:
    /// The filter for a stiff string moves the pitch up by the same interval for all notes. This puts it
    /// back.
    static float stiffPitch(float stiff) {
        constexpr std::array<std::pair<float, float>, 12> kPoints = {{{0.25F, 0.0F},
                                                                      {0.3F, 28.0F},
                                                                      {0.35F, 83.0F},
                                                                      {0.4F, 139.0F},
                                                                      {0.45F, 191.0F},
                                                                      {0.5F, 225.0F},
                                                                      {0.55F, 246.0F},
                                                                      {0.6F, 244.0F},
                                                                      {0.7F, 192.0F},
                                                                      {0.8F, 137.0F},
                                                                      {0.9F, 90.0F},
                                                                      {1.0F, 75.0F}}};
        std::size_t i = 1;
        while (i + 1 < kPoints.size() && kPoints[i].first < stiff)
            ++i;
        const auto [low, lowCents] = kPoints[i - 1];
        const auto [high, highCents] = kPoints[i];
        const float cents =
            std::lerp(lowCents, highCents, std::clamp((stiff - low) / (high - low), 0.0F, 1.0F));
        return std::exp2(-cents / 1200.0F);
    }

    rings::String string_;
    stmlib::DCBlocker dcBlocker_;
};

/// kfreq, ichord, kbright, kdecay, kposition
class StringsModule : public ResonatorBase {
public:
    static constexpr int kArguments = 5;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments&) {
        init();
        for (rings::String& string : strings_)
            string.Init(true);
        dcBlocker_.Init(1.0F - 10.0F / kRate);
    }

    void render(const Arguments& a, float* const* audio) {
        const float bright = unit(a[2]);
        filterInput(audio[0], bright);
        dcBlocker_.Process(audio[0], kBlockSize);
        const auto& chord = kNotes[static_cast<std::size_t>(choice(a[1], static_cast<int>(kNotes.size())))];
        const float decay = unit(a[3]);
        std::array<float, kBlockSize> first{};
        std::array<float, kBlockSize> second{};
        for (std::size_t i = 0; i < strings_.size(); ++i) {
            const double semitones = chord[i % chord.size()] + (i < chord.size() ? 0.0 : 12.03);
            rings::String& string = strings_[i];
            string.set_dispersion(0.0F);
            string.set_frequency(pitchOf(a[0] * std::exp2(semitones / 12.0)));
            string.set_brightness(bright);
            const float part = static_cast<float>(i) / static_cast<float>(strings_.size());
            string.set_damping(decay + part * std::max(0.95F - decay, 0.0F)); // the high strings ring longer
            string.set_position(unit(a[4]));
            // Neighbours go to different sides.
            float* const left = i % 2 == 0 ? first.data() : second.data();
            float* const right = i % 2 == 0 ? second.data() : first.data();
            string.Process(audio[0], left, right, kBlockSize);
        }
        finish(first.data(), second.data(), audio, 0.3F);
    }

private:
    // The numbers are those of syn_chord. The root is always in the chord.
    static constexpr std::array<std::array<double, 4>, 11> kNotes = {{{0, 12, 0.05, 12.05},
                                                                      {0, 7, 12, 0.05},
                                                                      {0, 5, 7, 12},
                                                                      {0, 3, 7, 12},
                                                                      {0, 3, 7, 10},
                                                                      {0, 3, 10, 14},
                                                                      {0, 3, 10, 17},
                                                                      {0, 2, 9, 16},
                                                                      {0, 4, 11, 14},
                                                                      {0, 4, 7, 11},
                                                                      {0, 4, 7, 12}}};

    std::array<rings::String, 8> strings_;
    stmlib::DCBlocker dcBlocker_;
};

/// kfreq, kratio, kbright, kdecay, kfeedback
class FollowingFmModule : public ResonatorBase {
public:
    static constexpr int kArguments = 5;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments&) {
        init();
        voice_.Init();
    }

    void render(const Arguments& a, float* const* audio) {
        voice_.set_frequency(pitchOf(a[0]));
        voice_.set_ratio(ratioPosition(a[1]));
        voice_.set_brightness(unit(a[2]));
        voice_.set_damping(unit(a[3]));
        voice_.set_feedback_amount(unit(0.5 + 0.5 * limited(a[4], -1.0, 1.0)));
        for (int i = 0; i < kBlockSize; ++i) // above 1, a filter of the original becomes unstable
            audio[0][i] = std::clamp(audio[0][i], -1.0F, 1.0F);
        std::array<float, kBlockSize> full{};
        std::array<float, kBlockSize> modulator{};
        voice_.Process(audio[0], full.data(), modulator.data(), kBlockSize);
        finish(full.data(), full.data(), audio, 0.7F);
    }

private:
    rings::FMVoice voice_;
};

} // namespace

std::span<const ModuleEntry> objectModules() {
    static constexpr std::array kEntries = {
        moduleEntry<ObjectModule<Strike>>("syn_struck", "kkkkkkkk"),
        moduleEntry<ObjectModule<Blow>>("syn_blown", "kkkkkkkkk"),
        moduleEntry<ObjectModule<Bow>>("syn_bowed", "kkkkkkk"),
        moduleEntry<ModalModule>("res_modal", "akkkkk"),
        moduleEntry<StringModule>("res_string", "akkkkk"),
        moduleEntry<StringsModule>("res_strings", "akikkk"),
        moduleEntry<FollowingFmModule>("res_fm", "akkkkk"),
    };
    return kEntries;
}

} // namespace octet::csound
