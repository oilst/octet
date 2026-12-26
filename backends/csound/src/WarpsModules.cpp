// The wave folder, the ring modulator, the vocoder and the frequency shifter of Warps as opcodes (F10). The
// original has one output, so each side has its own modulator. Folder, ring modulator and vocoder replace the
// sound. The frequency shifter gives only the wet signal.
#include "warps/dsp/modulator.h"

#include "ModuleRunner.h"
#include <numbers>

namespace octet::csound {
namespace {

constexpr int kWarpsRate = 96000;
constexpr int kWarpsBlock = 60;

double fromDecibels(double decibels) {
    return std::pow(10.0, decibels / 20.0);
}

short toShort(float sample) {
    return static_cast<short>(std::lround(std::clamp(sample * 32768.0F, -32767.0F, 32767.0F)));
}

/// The knob for the drive. The original is silent at 0. From 0.5 on, this changes almost nothing.
float driveKnob(double value) {
    const double drive = limited(value, 0.0, 1.0);
    return static_cast<float>(drive + 0.2 * std::pow(1.0 - drive, 4.0));
}

/// The change from 96 kHz to the rate of the instrument lifts the peak of a hard wave by up to 22 percent. So
/// the limit is 0.8. Only a loud noise then gets to the last limit after this change.
float limitPeak(float sample) {
    constexpr float kLimit = 0.8F;
    return kLimit * softLimit(sample / kLimit);
}

/// The peak of a stereo sound. It rises at once and falls with a time constant of 0.3 s.
class PeakLevel {
public:
    double follow(const float* const* audio) {
        level_ *= 1.0 - kWarpsBlock / (0.3 * kWarpsRate);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kWarpsBlock; ++i)
                level_ = std::max(level_, std::abs(static_cast<double>(audio[c][i])));
        return level_;
    }

private:
    double level_ = 0.0;
};

/// Removes a constant value from a stereo sound: a high-pass filter at 10 Hz.
class ConstantFilter {
public:
    /// Starts with the last samples of a block without a sound.
    void start(const float* const* audio) {
        constant_ = {audio[0][kWarpsBlock - 1], audio[1][kWarpsBlock - 1]};
    }

    void apply(float* const* audio) {
        constexpr double kStep = 2.0 * std::numbers::pi * 10.0 / kWarpsRate;
        for (std::size_t c = 0; c < constant_.size(); ++c)
            for (int i = 0; i < kWarpsBlock; ++i) {
                constant_[c] += (audio[c][i] - constant_[c]) * kStep;
                audio[c][i] -= static_cast<float>(constant_[c]);
            }
    }

private:
    std::array<double, 2> constant_{};
};

/// `Mode` has the settings of the original and the gain for the output. `kCarrier` is the first of the two
/// inputs for the carrier. It is -1 if the original makes its carrier. `kEasterEgg` selects the frequency
/// shifter.
template <typename Mode>
class WarpsEffect {
public:
    static constexpr int kArguments = Mode::kArguments;
    static constexpr int kBlockSize = kWarpsBlock;
    static constexpr int kRate = kWarpsRate;
    static constexpr int kInputs = Mode::kInputs;
    static constexpr int kOutputs = 2;
    static constexpr bool kStopsAtOne = true;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments& arguments) {
        smooth_ = arguments;
        for (warps::Modulator& side : sides_) {
            side.Init(static_cast<float>(kWarpsRate));
            side.set_easter_egg(Mode::kEasterEgg);
            side.mutable_parameters()->carrier_shape = Mode::kCarrierShape;
        }
        // One block of silence. The folder has a constant value at its output also without a sound.
        ModuleBlock<WarpsEffect> silence{};
        std::array<float*, kInputs> audio{};
        for (std::size_t c = 0; c < audio.size(); ++c)
            audio[c] = silence.channels[c].data();
        process(audio.data());
        constant_.start(audio.data());
        gain_.start(mode_.outputGain(audio.data(), smooth_));
    }

    void render(const Arguments& arguments, float* const* audio) {
        smoothArguments(smooth_, arguments, kBlockSize, kRate);
        mode_.prepareInput(audio);
        process(audio);
        constant_.apply(audio);
        gain_.apply(audio, kBlockSize, mode_.outputGain(audio, smooth_));
        for (int c = 0; c < kOutputs; ++c)
            std::transform(audio[c], audio[c] + kBlockSize, audio[c], limitPeak);
    }

private:
    void process(float* const* audio) {
        for (int c = 0; c < kOutputs; ++c) {
            warps::Modulator& side = sides_[static_cast<std::size_t>(c)];
            mode_.set(*side.mutable_parameters(), smooth_, c);
            std::array<warps::ShortFrame, kBlockSize> input;
            std::array<warps::ShortFrame, kBlockSize> output;
            for (std::size_t i = 0; i < input.size(); ++i) {
                const short carrier = Mode::kCarrier < 0 ? short{0} : toShort(audio[Mode::kCarrier + c][i]);
                input[i] = {carrier, toShort(audio[c][i])};
            }
            side.Process(input.data(), output.data(), input.size());
            for (std::size_t i = 0; i < output.size(); ++i)
                audio[c][i] = static_cast<float>(output[i].l) / 32768.0F;
        }
    }

    std::array<warps::Modulator, 2> sides_;
    Mode mode_;
    ConstantFilter constant_;
    SmoothGain gain_;
    Arguments smooth_;
};

/// The parts that are equal for the folder and the ring modulator. The drive lifts a quiet input by up to
/// 27 dB, so the output follows the level of the input.
class Distortion {
public:
    static constexpr int kInputs = 2;
    static constexpr bool kEasterEgg = false;

    void prepareInput(float* const* audio) { level_.measureInput(audio, kWarpsBlock, kWarpsRate); }

protected:
    /// `level` is the level of the original in dB, for an input with a usual level (measured).
    double gainFor(const float* const* audio, double level) {
        const double gain = fromDecibels(-level);
        return gain * level_.correction(audio, kWarpsBlock, kWarpsRate, gain);
    }

private:
    LevelMatch level_;
};

/// kfold, kdrive
class Folder : public Distortion {
public:
    static constexpr int kArguments = 2;
    static constexpr int kCarrierShape = 0;
    static constexpr int kCarrier = 0; // the same sound goes to both inputs
    using Arguments = std::array<double, kArguments>;

    static void set(warps::Parameters& parameters, const Arguments& arguments, int) {
        parameters.modulation_algorithm = 0.125F;
        parameters.modulation_parameter = unit(arguments[0]);
        parameters.channel_drive[0] = parameters.channel_drive[1] = driveKnob(arguments[1]);
    }

    double outputGain(const float* const* audio, const Arguments& arguments) {
        const double fold = limited(arguments[0], 0.0, 1.0);
        const double drive = limited(arguments[1], 0.0, 1.0);
        return gainFor(audio, 6.5 + 5.5 * std::pow(drive, 3.0) * std::clamp(6.0 * fold - 1.2, 0.0, 1.0));
    }
};

/// kfreq, kcolor, kdrive
class Ring : public Distortion {
public:
    static constexpr int kArguments = 3;
    static constexpr int kCarrierShape = 2; // the triangle of the original
    static constexpr int kCarrier = -1;
    using Arguments = std::array<double, kArguments>;

    static void set(warps::Parameters& parameters, const Arguments& arguments, int) {
        const double frequency = limited(arguments[0], 20.0, 12000.0);
        parameters.modulation_algorithm = 0.27F;
        parameters.modulation_parameter = unit(arguments[1]);
        parameters.note = static_cast<float>(69.0 + 12.0 * std::log2(frequency / 440.0));
        parameters.channel_drive[0] = parameters.channel_drive[1] = driveKnob(arguments[2]);
    }

    double outputGain(const float* const* audio, const Arguments& arguments) {
        const double color = limited(arguments[1], 0.0, 1.0);
        const double drive = limited(arguments[2], 0.0, 1.0);
        return gainFor(audio, -18.6 + drive * (15.8 + 10.3 * drive - 10.6 * color) +
                                  color * (27.2 - 10.8 * color));
    }
};

/// kformant, krelease, kdrive. The original is silent for a quiet input and has a hard limiter for a loud
/// one. So both sounds get the same peak before it, and the output then gets the level of the carrier.
class Vocoder {
public:
    static constexpr int kArguments = 3;
    static constexpr int kInputs = 4;
    static constexpr int kCarrierShape = 0;
    static constexpr int kCarrier = 2;
    static constexpr bool kEasterEgg = false;
    using Arguments = std::array<double, kArguments>;

    void prepareInput(float* const* audio) {
        normalize(audio, modulatorLevel_, modulatorGain_);
        carrierPeak_ = normalize(audio + kCarrier, carrierLevel_, carrierGain_);
    }

    /// From a release of 0.93 on, the original holds its levels for ever.
    static void set(warps::Parameters& parameters, const Arguments& arguments, int) {
        parameters.modulation_algorithm = static_cast<float>(0.75 + 0.25 * limited(arguments[1], 0.0, 0.92));
        parameters.modulation_parameter = unit(arguments[0]);
        parameters.channel_drive[0] = parameters.channel_drive[1] =
            static_cast<float>(0.7 + 0.3 * density(arguments));
    }

    double outputGain(const float* const*, const Arguments& arguments) const {
        constexpr double kMostGain = 1.0; // for a loud carrier
        return std::min(carrierPeak_ * fromDecibels(7.0 - density(arguments)), kMostGain);
    }

private:
    /// The knob of the original changes the level by 100 dB. Only its last part has a use here. The value 0.8
    /// stays 0.8.
    static double density(const Arguments& arguments) {
        return std::pow(limited(arguments[2], 0.0, 1.0), 5.0);
    }

    /// Gives the sound a peak of 0.8, with a gain of 10 at most. Returns the peak before.
    static double normalize(float* const* audio, PeakLevel& level, SmoothGain& gain) {
        constexpr double kPeak = 0.8;
        const double peak = level.follow(audio);
        gain.apply(audio, kWarpsBlock, kPeak / std::max(peak, 0.1 * kPeak));
        return peak;
    }

    PeakLevel modulatorLevel_;
    PeakLevel carrierLevel_;
    SmoothGain modulatorGain_;
    SmoothGain carrierGain_;
    double carrierPeak_ = 0.0;
};

/// kleft, kright, kfeedback
class Shifter {
public:
    static constexpr int kArguments = 3;
    static constexpr int kInputs = 2;
    static constexpr int kCarrierShape = 1; // a sine
    static constexpr int kCarrier = -1;
    static constexpr bool kEasterEgg = true;
    using Arguments = std::array<double, kArguments>;

    void prepareInput(float* const* audio) { inputPeak_ = level_.follow(audio); }

    /// With much feedback, the original sounds for ever after the end of the input. So the feedback falls to
    /// 0.3 when the input is silent.
    void set(warps::Parameters& parameters, const Arguments& arguments, int side) const {
        const double most = 0.3 + 20.0 * inputPeak_;
        parameters.channel_drive[0] = static_cast<float>(std::min(feedbackOf(arguments), most));
        parameters.channel_drive[1] = 1.0F; // only the wet signal
        parameters.modulation_parameter = unit(1.0);
        parameters.frequency_shift_pot = shiftKnob(arguments[static_cast<std::size_t>(side)]);
    }

    /// The original is louder with more feedback (measured).
    static double outputGain(const float* const*, const Arguments& arguments) {
        const double feedback = feedbackOf(arguments);
        return fromDecibels(3.0 - 5.2 * feedback * feedback * (3.0 - 2.0 * feedback));
    }

private:
    static double feedbackOf(const Arguments& arguments) { return limited(arguments[2], 0.0, 1.0); }

    /// The original has a cubic curve up to 4 Hz, and then an exponential one.
    static float shiftKnob(double shift) {
        const double size = std::min(std::abs(shift), 2000.0);
        const double distance = size <= 4.0 ? std::cbrt(size / 62.5) : 0.4 + std::log2(size / 4.0) / 15.0;
        return static_cast<float>(0.5 + std::copysign(0.5 * distance, shift));
    }

    PeakLevel level_;
    double inputPeak_ = 0.0;
};

} // namespace

std::span<const ModuleEntry> warpsModules() {
    static constexpr std::array kEntries = {
        moduleEntry<WarpsEffect<Folder>>("fx_fold", "aakk"),
        moduleEntry<WarpsEffect<Ring>>("fx_ring", "aakkk"),
        moduleEntry<WarpsEffect<Vocoder>>("fx_vocoder", "aaaakkk"),
        moduleEntry<WarpsEffect<Shifter>>("fx_shift", "aakkk"),
    };
    return kEntries;
}

} // namespace octet::csound
