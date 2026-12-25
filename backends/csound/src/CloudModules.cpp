// The effects of Clouds and the reverb of Rings as opcodes (F8). They give only the wet signal.
#include "ModuleRunner.h"
#include "clouds/dsp/granular_processor.h"
#include "rings/dsp/fx/reverb.h"

namespace octet::csound {
namespace {

template <typename Mode>
class CloudModule {
public:
    static constexpr int kArguments = Mode::kArguments;
    static constexpr int kBlockSize = 32;
    static constexpr int kRate = 32000;
    static constexpr int kInputs = 2;
    static constexpr int kOutputs = 2;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments& arguments) {
        processor_.Init(large_.data(), large_.size(), small_.data(), small_.size());
        processor_.set_quality(0); // stereo with 16 bits
        processor_.set_playback_mode(Mode::kMode);
        setParameters(arguments);
    }

    void render(const Arguments& arguments, float* const* audio) {
        processor_.Prepare();
        setParameters(arguments); // after Prepare, which turns the freeze off at the first call
        // A freeze of an empty memory is silent for ever, so the freeze waits until there was a sound for one
        // second.
        constexpr int kSecond = kRate / kBlockSize;
        const auto isSound = [](float sample) { return std::abs(sample) > 0.001F; };
        if (heard_ > 0 || std::any_of(audio[0], audio[0] + kBlockSize, isSound) ||
            std::any_of(audio[1], audio[1] + kBlockSize, isSound))
            heard_ = std::min(heard_ + 1, kSecond);
        if (heard_ < kSecond)
            processor_.mutable_parameters()->freeze = false;
        std::array<clouds::ShortFrame, kBlockSize> input{};
        std::array<clouds::ShortFrame, kBlockSize> output{};
        for (std::size_t i = 0; i < input.size(); ++i)
            input[i] = {toShort(audio[0][i]), toShort(audio[1][i])};
        processor_.Process(input.data(), output.data(), kBlockSize);
        // The original has a factor of 0.6 between its input and its output.
        const float gain = Mode::level(processor_.parameters()) * 2.0F / 1.2F / 32768.0F;
        for (std::size_t i = 0; i < output.size(); ++i) {
            audio[0][i] = static_cast<float>(output[i].l) * gain;
            audio[1][i] = static_cast<float>(output[i].r) * gain;
        }
    }

private:
    static short toShort(float sample) {
        return static_cast<short>(std::lround(std::clamp(sample, -1.0F, 1.0F) * 32767.0F));
    }

    void setParameters(const Arguments& arguments) {
        clouds::Parameters& parameters = *processor_.mutable_parameters();
        parameters.dry_wet = 0.9999F;
        parameters.reverb = 0.0F;
        Mode::set(arguments, parameters);
    }

    clouds::GranularProcessor processor_;
    int heard_ = 0;
    alignas(16) std::array<char, 118784> large_;
    alignas(16) std::array<char, 65536 - 128> small_;
};

float semitones(double value) {
    return static_cast<float>(limited(value, -24.0, 24.0));
}

/// A tone control from -1 to 1 that does nothing in the middle.
float tilt(double value) {
    return unit(0.5 + 0.5 * limited(value, -1.0, 1.0));
}

/// kposition, ksize, kpitch, kdensity, ktexture, kspread, kfeedback, kfreeze
struct Grains {
    /// Many grains at the same time are much louder than the input.
    static float level(const clouds::Parameters& parameters) {
        const float overlap = std::max(0.1F, parameters.granular.overlap);
        const float feedback = 1.0F - 0.5F * parameters.feedback;
        return std::min(1.0F, 0.35F * std::pow(overlap, -1.35F)) * feedback;
    }

    static constexpr int kArguments = 8;
    static constexpr clouds::PlaybackMode kMode = clouds::PLAYBACK_MODE_GRANULAR;
    static void set(const std::array<double, kArguments>& a, clouds::Parameters& parameters) {
        parameters.position = unit(a[0]);
        parameters.size = unit(a[1]);
        parameters.pitch = semitones(a[2]);
        parameters.density = tilt(a[3]);
        parameters.texture = unit(a[4]);
        parameters.stereo_spread = unit(a[5]);
        parameters.feedback = unit(a[6]);
        parameters.freeze = a[7] > 0.5;
    }
};

/// kposition, ksize, kpitch, kdiffusion, ktone, kfeedback, kfreeze
template <clouds::PlaybackMode mode>
struct Buffer {
    static constexpr int kArguments = 7;
    static constexpr clouds::PlaybackMode kMode = mode;
    static float level(const clouds::Parameters&) { return 1.41F; }
    static void set(const std::array<double, kArguments>& a, clouds::Parameters& parameters) {
        parameters.size = unit(a[1]);
        double position = a[0];
        if constexpr (mode == clouds::PLAYBACK_MODE_LOOPING_DELAY) {
            // The position is the time of the echo in seconds. The pitch shifter and the blocks add some
            // milliseconds to it (measured).
            const double size = limited(a[1], 0.0, 1.0);
            position = (a[0] - 0.004 - 0.03 * size * size * size) / 1.02;
        }
        parameters.position = unit(position);
        parameters.pitch = semitones(a[2]);
        parameters.density = unit(a[3]);
        // At its ends, the filter of the original is almost silent.
        parameters.texture = tilt(0.6 * limited(a[4], -1.0, 1.0));
        parameters.stereo_spread = 0.0F;
        parameters.feedback = unit(a[5]);
        parameters.freeze = a[6] > 0.5;
    }
};

/// kposition, kwarp, kpitch, kblur, kquantize, kfreeze
struct Spectral {
    static float level(const clouds::Parameters&) { return 0.9F; }

    static constexpr int kArguments = 6;
    static constexpr clouds::PlaybackMode kMode = clouds::PLAYBACK_MODE_SPECTRAL;
    static void set(const std::array<double, kArguments>& a, clouds::Parameters& parameters) {
        parameters.position = unit(a[0]);
        parameters.size = tilt(a[1]);
        parameters.pitch = semitones(a[2]);
        // The spectrum is clear at 0.5. Below that value it changes more slowly, and the phases are random.
        parameters.density = static_cast<float>(0.5 - 0.42 * limited(a[3], 0.0, 1.0));
        parameters.texture = tilt(a[4]);
        parameters.stereo_spread = 0.0F;
        parameters.feedback = 0.0F;
        parameters.freeze = a[5] > 0.5;
    }
};

/// ktime, kdiffusion, ktone
class SpaceModule {
public:
    static constexpr int kArguments = 3;
    static constexpr int kBlockSize = 24;
    static constexpr int kRate = 48000;
    static constexpr int kInputs = 2;
    static constexpr int kOutputs = 2;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments& arguments) {
        reverb_.Init(memory_.data());
        reverb_.set_amount(1.0F); // only the wet signal
        reverb_.set_input_gain(kInputGain);
        smooth_ = arguments;
    }

    void render(const Arguments& arguments, float* const* audio) {
        // A jump of these values gives a click. The time constant is 10 ms.
        constexpr double kSmoothing = kBlockSize / (0.01 * kRate);
        for (std::size_t i = 0; i < smooth_.size(); ++i)
            smooth_[i] += (arguments[i] - smooth_[i]) * kSmoothing;
        const auto [time, diffusion, tone] = smooth_;
        reverb_.set_time(static_cast<float>(0.35 + 0.63 * time));
        reverb_.set_diffusion(static_cast<float>(0.75 * diffusion));
        reverb_.set_lp(static_cast<float>(0.1 + 0.88 * tone));
        reverb_.Process(audio[0], audio[1], kBlockSize);
        for (int i = 0; i < kBlockSize; ++i) {
            audio[0][i] *= kOutputGain;
            audio[1][i] *= kOutputGain;
        }
    }

private:
    static constexpr float kInputGain = 0.1F; // the memory has 16 bits and clips at 1
    static constexpr float kOutputGain = 2.0F;

    rings::Reverb reverb_;
    std::array<std::uint16_t, 32768> memory_;
    Arguments smooth_;
};

} // namespace

std::span<const ModuleEntry> cloudModules() {
    static constexpr std::array kEntries = {
        moduleEntry<CloudModule<Grains>>("fx_grains", "aakkkkkkkk"),
        moduleEntry<CloudModule<Buffer<clouds::PLAYBACK_MODE_STRETCH>>>("fx_stretch", "aakkkkkkk"),
        moduleEntry<CloudModule<Buffer<clouds::PLAYBACK_MODE_LOOPING_DELAY>>>("fx_looper", "aakkkkkkk"),
        moduleEntry<CloudModule<Spectral>>("fx_spectral", "aakkkkkk"),
        moduleEntry<SpaceModule>("fx_space", "aakkk"),
    };
    return kEntries;
}

} // namespace octet::csound
