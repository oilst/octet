// The plate reverb of CloudSeed as an opcode (F10). It gives only the wet signal.
#include "cloudseed/DSP/ReverbController.h"
#include "cloudseed/Programs.h"

#include "ModuleRunner.h"

namespace octet::csound {
namespace {

namespace Setting = Cloudseed::Parameter;

/// The settings of the preset "Dark Plate". The original fills them during the run. The first use takes a
/// lock, so it is not on the audio thread (H7).
std::span<const float> darkPlate() {
    static const bool isFilled = [] {
        Cloudseed::initPrograms();
        return true;
    }();
    static_cast<void>(isFilled);
    return Cloudseed::ProgramDarkPlate;
}

/// ktime, ktone
class PlateModule {
public:
    static constexpr int kArguments = 2;
    static constexpr int kBlockSize = Cloudseed::BUFFER_SIZE; // the feedback is late by one block
    static constexpr int kRate = 48000;                       // the delay lines have the size for this rate
    static constexpr int kInputs = 2;
    static constexpr int kOutputs = 2;
    static constexpr bool kStopsAtOne = true;
    using Arguments = std::array<double, kArguments>;

    void start(const Arguments& arguments) {
        const std::span<const float> preset = darkPlate();
        for (int i = 0; i < Setting::COUNT; ++i)
            reverb_.SetParameter(i, preset[static_cast<std::size_t>(i)]);
        reverb_.SetParameter(Setting::DryOut, 0.0);
        smooth_ = arguments;
        inputGain_.start(gainFor(smooth_));
    }

    void render(const Arguments& arguments, float* const* audio) {
        const double seconds = smooth_[0] + (arguments[0] - smooth_[0]) * kBlockSize / (0.05 * kRate);
        smoothArguments(smooth_, arguments, kBlockSize, kRate);
        smooth_[0] = seconds; // slower, because a fast change of the feedback gives a click
        reverb_.SetParameter(Setting::LateLineDecay, decayFor(smooth_));
        // The preset has no low-pass filter, and the highest cutoff frequency is not equal to no filter.
        reverb_.SetParameter(Setting::EqLowpassEnabled, smooth_[1] < 0.999 ? 1.0 : 0.0);
        reverb_.SetParameter(Setting::EqCutoff, 0.25 + 0.75 * limited(smooth_[1], 0.0, 1.0));
        inputGain_.apply(audio, kBlockSize, gainFor(smooth_));
        reverb_.Process(audio[0], audio[1], audio[0], audio[1], kBlockSize);
        for (int c = 0; c < kOutputs; ++c)
            std::transform(audio[c], audio[c] + kBlockSize, audio[c], softLimit);
    }

private:
    static double secondsOf(const Arguments& arguments) { return limited(arguments[0], 1.0, 30.0); }

    /// From 0 to 1. A low cutoff frequency has much more effect than a middle one.
    static double darkness(const Arguments& arguments) {
        return std::pow(1.0 - limited(arguments[1], 0.0, 1.0), 4.0);
    }

    /// The setting for a time (measured with noise, chords and drums). 10 s is the preset. The low-pass
    /// filter makes the time of the high partials shorter, so a dark plate gets a little more time.
    static double decayFor(const Arguments& arguments) {
        constexpr std::array<std::pair<double, double>, 10> kSettings = {
            {{1.0, 0.0877}, {1.4, 0.2377}, {2.3, 0.3357}, {3.4, 0.4087}, {5.4, 0.5083},
             {7.0, 0.5668}, {10.0, 0.6346}, {15.4, 0.7085}, {21.5, 0.7671}, {31.0, 0.8410}}};
        const double wanted = secondsOf(arguments);
        const double seconds = wanted / (1.0 - 0.0067 * darkness(arguments) * wanted);
        std::size_t next = 1;
        while (next + 1 < kSettings.size() && seconds > kSettings[next].first)
            ++next;
        const auto [before, low] = kSettings[next - 1];
        const auto [after, high] = kSettings[next];
        return low + (high - low) * (seconds - before) / (after - before);
    }

    /// The original is louder if it is long, and quieter if it is dark (measured). The gain is before the
    /// reverb, so a change of an argument does not make the old sound in the reverb louder.
    static double gainFor(const Arguments& arguments) {
        const double seconds = secondsOf(arguments);
        const double dark = 1.0 + darkness(arguments) * (0.12 + 0.012 * seconds);
        return 1.3 * dark / std::sqrt(0.022 * (seconds + 1.1));
    }

    /// The slow movements in the original start at random positions. Here they always start at the same ones,
    /// so each track has the sound that the tests measure.
    static int startedRate() {
        *octet_random_state() = 1;
        return kRate;
    }

    Cloudseed::ReverbController reverb_{startedRate()};
    SmoothGain inputGain_;
    Arguments smooth_;
};

} // namespace

std::span<const ModuleEntry> plateModules() {
    darkPlate();
    static constexpr std::array kEntries = {moduleEntry<PlateModule>("fx_plate", "aakk")};
    return kEntries;
}

} // namespace octet::csound
