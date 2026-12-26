// The tape, the mixer and two reverbs of Airwindows as opcodes (F10). The originals calculate their filters
// for each sample rate, so these effects need no conversion of the rate. The reverbs give only the wet
// signal.
#include "airwindows.h"

#include "ModuleRunner.h"

namespace octet::csound {
namespace {

double fromDecibels(double decibels) {
    return std::pow(10.0, decibels / 20.0);
}

/// The originals do not get a lower rate than this, because a filter of the mixer is not stable at 38 kHz and
/// below.
constexpr double kLowestRate = 44100.0;

template <typename Mode>
class AirwindowsEffect {
public:
    static constexpr int kArguments = Mode::kArguments;
    static constexpr int kBlockSize = 16;
    static constexpr int kRate = kInstrumentRate;
    static constexpr int kInputs = 2;
    static constexpr int kOutputs = 2;
    using Arguments = std::array<double, kArguments>;

    void setSampleRate(double sampleRate) {
        sampleRate_ = sampleRate;
        original_.setSampleRate(static_cast<float>(std::max(sampleRate, kLowestRate)));
    }

    void start(const Arguments& arguments) {
        smooth_ = arguments;
        const Arguments settings = Mode::settings(arguments, sampleRate_);
        inputGain_.start(Mode::inputGain(settings));
        outputGain_.start(Mode::outputGain(settings));
    }

    void render(const Arguments& arguments, float* const* audio) {
        Mode::smooth(smooth_, arguments, kBlockSize, sampleRate_);
        const Arguments settings = Mode::settings(smooth_, sampleRate_);
        Mode::set(original_, settings);
        if constexpr (Mode::kReplacesSound)
            level_.measureInput(audio, kBlockSize, sampleRate_);
        inputGain_.apply(audio, kBlockSize, Mode::inputGain(settings));
        forEach(audio, [](float x) { return std::clamp(x, -Mode::kInputLimit, Mode::kInputLimit); });
        std::array<float*, 2> channels = {audio[0], audio[1]};
        original_.processReplacing(channels.data(), channels.data(), kBlockSize);
        double gain = Mode::outputGain(settings);
        if constexpr (Mode::kReplacesSound)
            gain *= level_.correction(audio, kBlockSize, sampleRate_, gain);
        outputGain_.apply(audio, kBlockSize, gain);
        forEach(audio, softLimit);
    }

private:
    template <typename Function>
    static void forEach(float* const* audio, Function function) {
        for (int c = 0; c < kOutputs; ++c)
            std::transform(audio[c], audio[c] + kBlockSize, audio[c], function);
    }

    typename Mode::Original original_{nullptr};
    LevelMatch level_;
    SmoothGain inputGain_;
    SmoothGain outputGain_;
    Arguments smooth_;
    double sampleRate_;
};

/// The parts that are equal for the tape and the mixer.
template <int count>
struct Distortion {
    static constexpr int kArguments = count;
    static constexpr bool kReplacesSound = true;
    static constexpr float kInputLimit = 8.0F;
    using Arguments = std::array<double, kArguments>;

    static void smooth(Arguments& smooth, const Arguments& arguments, int blockSize, double sampleRate) {
        smoothArguments(smooth, arguments, blockSize, sampleRate);
    }

    static Arguments settings(const Arguments& arguments, double) { return arguments; }
    static double inputGain(const Arguments&) { return 1.0; }
};

/// kdrive, kwobble, kbass
struct Tape : Distortion<3> {
    using Original = airwindows::tape::ToTape8;

    /// The wobble is a delay that moves, so a fast change bends the pitch. It gets ten times more time.
    static void smooth(Arguments& smooth, const Arguments& arguments, int blockSize, double sampleRate) {
        const double wobble = smooth[1] + (arguments[1] - smooth[1]) * blockSize / (0.1 * sampleRate);
        smoothArguments(smooth, arguments, blockSize, sampleRate);
        smooth[1] = wobble;
    }

    /// All other settings of the original start at 0.5, which is neutral.
    static void set(Original& tape, const Arguments& arguments) {
        const auto [drive, wobble, bass] = arguments;
        tape.setParameter(airwindows::tape::kParamA, 0.5F + 0.5F * unit(drive));
        tape.setParameter(airwindows::tape::kParamD, unit(wobble));
        tape.setParameter(airwindows::tape::kParamE, 0.4F); // the speed of the wobble
        tape.setParameter(airwindows::tape::kParamG, unit(bass));
    }

    static double outputGain(const Arguments& arguments) {
        const double drive = limited(arguments[0], 0.0, 1.0);
        return fromDecibels(-0.3 - 15.5 * drive + 5.5 * drive * drive);
    }
};

/// kdrive
struct Mixer : Distortion<1> {
    using Original = airwindows::mixer::Mackity;

    static void set(Original& mixer, const Arguments& arguments) {
        mixer.setParameter(airwindows::mixer::kParamA, 0.1F + 0.4F * unit(arguments[0]));
    }

    static double outputGain(const Arguments& arguments) {
        return fromDecibels(-15.6 * (1.0 - std::exp(-4.3 * limited(arguments[0], 0.0, 1.0))));
    }
};

/// The parts that are equal for the two reverbs. The gain that depends on the arguments is before the reverb,
/// so a change of an argument does not make the old sound in the reverb louder. The first argument is the
/// time, from `shortest` to `longest` seconds.
template <int count, double shortest, double longest>
struct Reverb {
    static constexpr int kArguments = count;
    static constexpr bool kReplacesSound = false;
    using Arguments = std::array<double, kArguments>;

    static void smooth(Arguments& smooth, const Arguments& arguments, int blockSize, double sampleRate) {
        smoothArguments(smooth, arguments, blockSize, sampleRate);
    }

    /// The originals count their delays in samples of about 48 kHz: at 96 kHz, they calculate each second
    /// sample. This changes the time to the time at 48 kHz that needs the same number of samples.
    static Arguments settings(Arguments arguments, double sampleRate) {
        const double step = std::clamp(std::floor(sampleRate / kLowestRate), 1.0, 4.0);
        arguments[0] = limited(arguments[0], shortest, longest) * sampleRate / step / 48000.0;
        return arguments;
    }
};

/// ktime, ktone, kdetune
struct Drift : Reverb<3, 4.0, 30.0> {
    using Original = airwindows::drift::Galactic;
    static constexpr float kInputLimit = 8.0F;

    static void set(Original& drift, const Arguments& arguments) {
        // This value makes the feedback (measured: 2.36). At a low sample rate, it can be more than 1.
        const double replaced = 2.0 * (1.0 - std::exp(-2.36 / arguments[0]));
        drift.setParameter(airwindows::drift::kParamA, static_cast<float>(replaced));
        drift.setParameter(airwindows::drift::kParamB, static_cast<float>(brightness(arguments)));
        drift.setParameter(airwindows::drift::kParamC, unit(arguments[2]));
    }

    /// The original is quieter if it is long or dark (measured).
    static double inputGain(const Arguments& arguments) {
        const double octaves = std::log2(arguments[0] / 4.0);
        return fromDecibels(1.0 + 3.55 * octaves + 0.15 / std::pow(brightness(arguments), 2.0));
    }

    static double outputGain(const Arguments&) { return 1.0; }

private:
    /// The original is silent at 0.
    static double brightness(const Arguments& arguments) {
        return 0.15 + 0.85 * limited(arguments[1], 0.0, 1.0);
    }
};

/// ktime, ktone
struct Hall : Reverb<2, 0.3, 20.0> {
    using Original = airwindows::hall::Verbity2;
    // The feedback of the original has a distortion. A loud input makes the time shorter, and a tone with a
    // peak of 0.5 or more can become louder for ever. So the input of the original is always quiet.
    static constexpr double kInputGain = 0.125;
    static constexpr float kInputLimit = 0.25F;

    static void set(Original& hall, const Arguments& arguments) {
        hall.setParameter(airwindows::hall::kParamA, 0.6F); // the size makes a noise if it moves
        hall.setParameter(airwindows::hall::kParamB, static_cast<float>(sustain(arguments[0])));
        hall.setParameter(airwindows::hall::kParamC, 1.0F - unit(arguments[1]));
    }

    /// The original is louder if it is long or bright (measured). In a very short or a long hall, a held
    /// chord becomes louder than drums do, and the soft limit then distorts it. So these halls are quieter.
    static double inputGain(const Arguments& arguments) {
        const double amount = sustain(arguments[0]);
        const double level = 11.5 * std::max(amount, 0.2) + 6.0 * std::max(amount - 0.3, 0.0);
        return kInputGain * fromDecibels(-level - 3.7 * limited(arguments[1], 0.0, 1.0));
    }

    static double outputGain(const Arguments&) { return fromDecibels(-2.2) / kInputGain; }

private:
    /// The value of the original for a time. The values 0, 0.1, ... 0.7 give the seconds of this table
    /// (measured).
    static double sustain(double seconds) {
        static constexpr std::array kSeconds = {0.3, 0.6, 1.0, 1.7, 2.8, 4.9, 9.2, 20.0};
        std::size_t next = 1;
        while (next + 1 < kSeconds.size() && seconds > kSeconds[next])
            ++next;
        const double part = (seconds - kSeconds[next - 1]) / (kSeconds[next] - kSeconds[next - 1]);
        return 0.1 * (static_cast<double>(next - 1) + std::clamp(part, 0.0, 1.0));
    }
};

} // namespace

std::span<const ModuleEntry> airwindowsModules() {
    static constexpr std::array kEntries = {
        moduleEntry<AirwindowsEffect<Tape>>("fx_tape", "aakkk"),
        moduleEntry<AirwindowsEffect<Mixer>>("fx_drive", "aak"),
        moduleEntry<AirwindowsEffect<Drift>>("fx_drift", "aakkk"),
        moduleEntry<AirwindowsEffect<Hall>>("fx_hall", "aakk"),
    };
    return kEntries;
}

} // namespace octet::csound
