// The oscillators, chords and noises of Plaits as opcodes (F8). They sound all the time, so the voice gives
// them an envelope.
#include "ModuleRunner.h"
#include "Modules.h"
#include "PlaitsPitch.h"
#include "plaits/dsp/engine/additive_engine.h"
#include "plaits/dsp/engine/chord_engine.h"
#include "plaits/dsp/engine/fm_engine.h"
#include "plaits/dsp/engine/grain_engine.h"
#include "plaits/dsp/engine/noise_engine.h"
#include "plaits/dsp/engine/particle_engine.h"
#include "plaits/dsp/engine/speech_engine.h"
#include "plaits/dsp/engine/swarm_engine.h"
#include "plaits/dsp/engine/virtual_analog_engine.h"
#include "plaits/dsp/engine/waveshaping_engine.h"
#include "plaits/dsp/engine/wavetable_engine.h"
#include "plaits/dsp/engine2/chiptune_engine.h"
#include "plaits/dsp/engine2/phase_distortion_engine.h"
#include "plaits/dsp/engine2/string_machine_engine.h"
#include "plaits/dsp/engine2/virtual_analog_vcf_engine.h"
#include "plaits/dsp/engine2/wave_terrain_engine.h"

namespace octet::csound {
namespace {

/// What the arguments of an opcode mean for an original engine.
struct Setting {
    plaits::EngineParameters parameters{}; // the runner sets the note
    bool usesSecondOutput = false;
};

/// A module with one engine. `Sound` has the engine, the size of its memory and the meaning of the arguments:
/// the frequency and then the arguments of the opcode.
template <typename Sound>
class EngineModule {
public:
    static constexpr int kArguments = Sound::kArguments;
    static constexpr int kBlockSize = 12;
    static constexpr int kRate = 48000;
    static constexpr int kInputs = 0;
    static constexpr int kOutputs = Sound::kOutputs;
    using Arguments = std::array<double, kArguments>;

    static const LevelMap& levels()
        requires(!Sound::kLevels.empty())
    {
        static const LevelMap& map = levelMapOf(Sound::kLevels);
        return map;
    }

    void start(const Arguments& arguments) {
        stmlib::BufferAllocator allocator(memory_.data(), memory_.size());
        engine_.Init(&allocator);
        engine_.LoadUserData(nullptr); // the wavetables need it
        engine_.Reset();
        // The engines move slowly from zero to their arguments, and the soft waves of the chords start with a
        // pulse that is ten times too loud. This run-in removes both.
        constexpr int kCalls = 96;
        constexpr std::size_t kSize = 4;
        std::array<float, kSize> unused{};
        for (int i = 0; i < kCalls; ++i)
            render(arguments, unused.data(), nullptr, kSize);
        if constexpr (requires { sound_.ready(); })
            sound_.ready();
    }

    void render(const Arguments& arguments, float* const* audio) {
        render(arguments, audio[0], kOutputs == 2 ? audio[1] : nullptr, kBlockSize);
    }

private:
    void render(const Arguments& arguments, float* output, float* second, std::size_t size) {
        Setting setting;
        setting.parameters.trigger = plaits::TRIGGER_UNPATCHED;
        setting.parameters.note = plaitsNote(arguments[0]);
        setting.parameters.accent = 0.8F;
        sound_.set(arguments, setting, size);
        std::array<float, kBlockSize> other{};
        float* const aux = second != nullptr ? second : other.data();
        bool isEnveloped = false;
        engine_.Render(setting.parameters, output, aux, size, &isEnveloped);
        if (setting.usesSecondOutput)
            std::copy_n(aux, size, output);
    }

    typename Sound::Engine engine_;
    Sound sound_;
    alignas(16) std::array<char, Sound::kMemory> memory_;
};

struct MonoSound {
    static constexpr int kOutputs = 1;
    static constexpr std::size_t kMemory = 512;
};

/// The middle of the range of a chord. The engines divide a range of 1.02 into equal parts.
float chordPosition(double chord) {
    return static_cast<float>((choice(chord, kChordCount) + 0.5) / kChordCount / 1.02);
}

/// The inverse of x * x * (3 - 2 * x).
double unsquash(double x) {
    return 0.5 - std::sin(std::asin(1.0 - 2.0 * x) / 3.0);
}

/// kinterval, ksquare, ksaw, imodel
struct AnalogSound : MonoSound {
    using Engine = plaits::VirtualAnalogEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_analog";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.usesSecondOutput = choice(a[4], 2) == 1;
        setting.parameters.harmonics = position(a[1]);
        setting.parameters.timbre = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
    }

private:
    /// The engine moves in steps between the octaves and fifths. This is the inverse of its formula.
    static float position(double semitones) {
        constexpr std::array kIntervals = {0.0, 7.01, 12.01, 19.01, 24.01};
        const double distance = limited(std::abs(semitones), 0.0, 24.0);
        std::size_t i = 0;
        while (i + 2 < kIntervals.size() && kIntervals[i + 1] <= distance)
            ++i;
        const double fraction = (distance - kIntervals[i]) / (kIntervals[i + 1] - kIntervals[i]);
        const double steps = static_cast<double>(i) + unsquash(unsquash(fraction));
        return unit((std::copysign(steps / 3.9999, semitones) + 1.025) / 2.05);
    }
};

/// kcutoff, kres, kshape, imodel
struct VcfSound : MonoSound {
    using Engine = plaits::VirtualAnalogVCFEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_vcf";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        const int model = choice(a[4], 3);
        const double resonance = unit(a[2]);
        setting.parameters.timbre = unit(0.2 + limited(a[1], -2.0, 8.0) / 10.0);
        // Below the middle, the filter has 24 dB for each octave, and above it 12 dB.
        setting.parameters.harmonics =
            unit(model == 1 ? 0.625 + 0.375 * resonance : 0.375 - 0.375 * resonance);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = model == 2;
    }
};

/// kratio, kindex, kskew, imodel
struct PhaseSound : MonoSound {
    using Engine = plaits::PhaseDistortionEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_phase";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.harmonics = ratioPosition(a[1]);
        setting.parameters.timbre = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

/// kfold, kshape, kskew, imodel
struct FoldSound : MonoSound {
    using Engine = plaits::WaveshapingEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_fold";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.timbre = unit(a[1]);
        setting.parameters.harmonics = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

/// kratio, kindex, kfeedback, imodel
struct FmSound : MonoSound {
    using Engine = plaits::FMEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_fm";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.harmonics = ratioPosition(a[1]);
        setting.parameters.timbre = unit(a[2]);
        setting.parameters.morph = unit(0.5 + 0.5 * limited(a[3], -1.0, 1.0));
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

/// kformant, kinterval, kshape, imodel
struct FormantSound : MonoSound {
    using Engine = plaits::GrainEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_formant";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        const float note = plaitsNote(a[1]);
        const bool isSecond = choice(a[4], 2) == 1;
        setting.parameters.timbre =
            unit(isSecond ? (note - setting.parameters.note) / 96.0F : (note - 24.0F) / 84.0F);
        setting.parameters.harmonics = unit(0.5 + limited(a[2], -24.0, 24.0) / 48.0);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = isSecond;
    }
};

/// kcenter, kbumps, knarrow, imodel
struct AdditiveSound : MonoSound {
    using Engine = plaits::AdditiveEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_additive";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.timbre = unit(a[1]);
        setting.parameters.harmonics = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

/// kbank, kx, ky, imodel. The other banks of the original are not used: their waves come from other
/// instruments.
struct WaveSound : MonoSound {
    using Engine = plaits::WavetableEngine;
    static constexpr int kArguments = 5;
    static constexpr std::size_t kMemory = 2048;
    static constexpr std::string_view kLevels = "syn_wave";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.harmonics = static_cast<float>(limited(a[1], 0.0, 1.0) / 6.9999);
        setting.parameters.timbre = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

/// kterrain, kradius, koffset, imodel
struct TerrainSound : MonoSound {
    using Engine = plaits::WaveTerrainEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_terrain";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.harmonics = unit(limited(a[1], 0.0, 7.0) / 7.0 / 1.05);
        setting.parameters.timbre = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

/// ichord, kinversion, kwave
struct ChordSound : MonoSound {
    using Engine = plaits::ChordEngine;
    static constexpr int kArguments = 4;
    static constexpr std::string_view kLevels = ""; // its peak is about 1

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.harmonics = chordPosition(a[1]);
        // The original fades high notes out, so a high inversion of a high chord would be silent. The
        // inversion moves the chord by five octaves, and its position 0 is two octaves below the note.
        constexpr double kHighest = 4000.0;
        const double octaves = std::log2(kHighest / limited(a[0], 20.0, 20000.0)) + 2.0;
        const double highest = std::clamp((4.0 * octaves - 3.0) / 20.0, 0.0, 1.0);
        setting.parameters.timbre = static_cast<float>(std::min<double>(unit(a[2]), highest));
        setting.parameters.morph = unit(a[3]);
    }
};

/// ichord, ktone, kwave
struct StringsSound {
    using Engine = plaits::StringMachineEngine;
    static constexpr int kArguments = 4;
    static constexpr int kOutputs = 2;
    static constexpr std::size_t kMemory = 8192;
    static constexpr std::string_view kLevels = "syn_strings";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.harmonics = chordPosition(a[1]);
        setting.parameters.timbre = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
    }
};

/// ichord, karp, kshape
struct ChipSound : MonoSound {
    using Engine = plaits::ChiptuneEngine;
    static constexpr int kArguments = 4;
    static constexpr std::string_view kLevels = "syn_chip";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t size) {
        setting.parameters.harmonics = chordPosition(a[1]);
        setting.parameters.morph = unit(a[3]);
        setting.parameters.timbre = 0.4F; // the root position
        const double speed = limited(a[2], 0.0, 100.0);
        const bool isStep = speed >= 0.1;
        // Without an arpeggio, the five voices of the chord "octave" cancel each other at the start of the
        // note. One held note of the arpeggio is the same note without this fault.
        const bool isOctave = choice(a[1], kChordCount) == 0;
        if (!isStep && !isOctave)
            return;
        // The arpeggio goes one note up at each trigger. Its first pattern is one octave up. The chord
        // "octave" has only one note there, so it needs the second pattern, which is two octaves up.
        setting.parameters.timbre = isOctave && isStep ? 0.125F : 0.0F;
        setting.parameters.trigger = plaits::TRIGGER_HIGH;
        phase_ += speed * static_cast<double>(size) / 48000.0;
        // The original moves to the next note before the first sound. One trigger for each note of the
        // chord at the start thus gives the root.
        constexpr std::array kNotes = {2, 2, 3, 3, 4, 4, 4, 4, 4, 4, 3};
        const int notes = isStep ? kNotes[static_cast<std::size_t>(choice(a[1], kChordCount))] : 1;
        const bool isStart = triggers_ < notes;
        const bool isBack = wasStep_ && !isStep; // to the root
        wasStep_ = isStep;
        if ((isStep && phase_ >= 1.0) || isStart || isBack) {
            phase_ = isStart ? 0.0 : phase_ - std::floor(phase_);
            triggers_ += isStart ? 1 : 0;
            setting.parameters.trigger |= plaits::TRIGGER_RISING_EDGE;
        }
    }

    /// The first note has its full length.
    void ready() { phase_ = 0.0; }

private:
    double phase_ = 0.0;
    int triggers_ = 0;
    bool wasStep_ = false;
};

/// kvowel, kvoice, krobot
struct VowelSound : MonoSound {
    using Engine = plaits::SpeechEngine;
    static constexpr int kArguments = 4;
    static constexpr std::size_t kMemory = 32768;
    static constexpr std::string_view kLevels = "syn_vowel";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        // a, e, i, o and u are at 0, 0.25, 0.5, 0.75 and 1. The computer voice has them at different places.
        constexpr std::array kComputer = {0.0, 0.25, 0.375, 0.625, 0.75};
        const double vowel = 4.0 * unit(a[1]);
        const std::size_t before = std::min(static_cast<std::size_t>(vowel), kComputer.size() - 2);
        const double computer = std::lerp(kComputer[before], kComputer[before + 1],
                                          vowel - static_cast<double>(before));
        setting.parameters.morph =
            unit(std::lerp(vowel / 4.0, computer, std::min(2.0 * unit(a[3]), 1.0)));
        setting.parameters.timbre = unit(a[2]);
        // Above one sixth, the engine uses tables with an unknown origin, so the opcode does not go there.
        setting.parameters.harmonics = unit(a[3]) / 6.0F;
    }
};

/// kdensity, kspread, klength, imodel
struct SwarmSound : MonoSound {
    using Engine = plaits::SwarmEngine;
    static constexpr int kArguments = 5;
    static constexpr std::size_t kMemory = 4096;
    static constexpr std::string_view kLevels = "syn_swarm";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.timbre = unit(a[1]);
        setting.parameters.harmonics = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

/// kclock, kmode, kres, imodel
struct NoiseSound : MonoSound {
    using Engine = plaits::NoiseEngine;
    static constexpr int kArguments = 5;
    static constexpr std::string_view kLevels = "syn_noise";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.timbre = unit(a[1]);
        setting.parameters.harmonics = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

/// kdensity, kspread, ktexture, imodel
struct DustSound : MonoSound {
    using Engine = plaits::ParticleEngine;
    static constexpr int kArguments = 5;
    static constexpr std::size_t kMemory = 16384 + 64;
    static constexpr std::string_view kLevels = "syn_dust";

    void set(const std::array<double, kArguments>& a, Setting& setting, std::size_t) {
        setting.parameters.timbre = unit(a[1]);
        setting.parameters.harmonics = unit(a[2]);
        setting.parameters.morph = unit(a[3]);
        setting.usesSecondOutput = choice(a[4], 2) == 1;
    }
};

} // namespace

std::span<const ModuleEntry> synthModules() {
    static constexpr std::array kEntries = {
        moduleEntry<EngineModule<AnalogSound>>("syn_analog", "kkkkko"),
        moduleEntry<EngineModule<VcfSound>>("syn_vcf", "kkkkko"),
        moduleEntry<EngineModule<PhaseSound>>("syn_phase", "kkkkko"),
        moduleEntry<EngineModule<FoldSound>>("syn_fold", "kkkkko"),
        moduleEntry<EngineModule<FmSound>>("syn_fm", "kkkkko"),
        moduleEntry<EngineModule<FormantSound>>("syn_formant", "kkkkko"),
        moduleEntry<EngineModule<AdditiveSound>>("syn_additive", "kkkkko"),
        moduleEntry<EngineModule<WaveSound>>("syn_wave", "kkkkko"),
        moduleEntry<EngineModule<TerrainSound>>("syn_terrain", "kkkkko"),
        moduleEntry<EngineModule<ChordSound>>("syn_chord", "kkikk"),
        moduleEntry<EngineModule<StringsSound>>("syn_strings", "kkikk"),
        moduleEntry<EngineModule<ChipSound>>("syn_chip", "kkikk"),
        moduleEntry<EngineModule<VowelSound>>("syn_vowel", "kkkkk"),
        moduleEntry<EngineModule<SwarmSound>>("syn_swarm", "kkkkko"),
        moduleEntry<EngineModule<NoiseSound>>("syn_noise", "kkkkko"),
        moduleEntry<EngineModule<DustSound>>("syn_dust", "kkkkko"),
    };
    return kEntries;
}

} // namespace octet::csound
