// The common part of the sound modules (F8, F10): memory, blocks, sample rates, levels and random numbers.
//
// A module is a class with these members:
//
//     static constexpr int kArguments;  // without the amplitude or the audio input
//     static constexpr int kBlockSize;  // the filters of the originals expect a fixed size
//     static constexpr int kRate;       // of the original: 96000, 48000, 32000 or kInstrumentRate
//     static constexpr int kInputs;     // channels: 0 for a source
//     static constexpr int kOutputs;
//     using Arguments = std::array<double, kArguments>;
//     void start(const Arguments&);     // the memory of the module is zero before
//     void render(const Arguments&, float* const* audio); // a buffer for each channel, for input and output
//     void release();                   // optional: the note is in its release
//     void setSampleRate(double);       // necessary for kInstrumentRate
//     static const LevelMap& levels();  // optional: a source with a level that changes with its arguments
//     static constexpr double kGainHalfTime; // optional: seconds. The original smooths its arguments slowly
//     static constexpr bool kStopsAtOne; // optional: true for an effect with an output that is never above 1
#pragma once
#include "ModuleLevels.h"
#include "RandomScope.h"
#include "RateConverter.h"
#include "csdl.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <utility>
#include <vector>

namespace octet::csound {

/// The filters between the modules of one rate and an instrument.
struct RatePair {
    RatePair(int moduleRate, int instrumentRate)
        : fromModule(moduleRate, instrumentRate), toModule(instrumentRate, moduleRate) {}

    /// The delay of both filters together, in samples of the module.
    int delay() const {
        const double ratio = static_cast<double>(toModule.outputRate()) / toModule.inputRate();
        return fromModule.reach() + static_cast<int>(std::ceil(toModule.reach() * ratio));
    }

    RateTable fromModule;
    RateTable toModule;
};

/// For a module that calculates its times for each sample rate, so that it needs no filters.
inline constexpr int kInstrumentRate = 0;

struct ModuleRates {
    explicit ModuleRates(double sampleRate)
        : highest(96000, static_cast<int>(std::lround(sampleRate))),
          high(48000, static_cast<int>(std::lround(sampleRate))),
          low(32000, static_cast<int>(std::lround(sampleRate))) {}

    const RatePair& of(int moduleRate) const {
        switch (moduleRate) {
        case 96000: return highest;
        case 48000: return high;
        case 32000: return low;
        default: return equal;
        }
    }

    RatePair highest;
    RatePair high;
    RatePair low;
    RatePair equal{48000, 48000};
};

const ModuleRates& moduleRatesOf(CSOUND* csound);

/// A start value from the numbers that the opcode seed sets.
inline std::uint32_t firstRandom(CSOUND* csound) {
    return static_cast<std::uint32_t>(csound->Rand31(csound->RandSeed31(csound)));
}

/// The value in its range. A value that is not a number becomes the lowest one.
inline double limited(double value, double low, double high) {
    if (!(value >= low))
        return low;
    return std::min(value, high);
}

/// An argument from 0 to 1 for an original. Many of them read one point after the end of a table at 1.
inline float unit(double value) {
    return static_cast<float>(limited(value, 0.0, 0.9999));
}

/// An argument that selects one of some possibilities.
inline int choice(double value, int count) {
    return static_cast<int>(std::lround(limited(value, 0.0, count - 1.0)));
}

/// A jump of an argument gives a click. This moves the values for one block. The time constant is 10 ms.
template <std::size_t count>
void smoothArguments(std::array<double, count>& smooth, const std::array<double, count>& arguments,
                     int blockSize, double sampleRate) {
    const double step = blockSize / (0.01 * sampleRate);
    for (std::size_t i = 0; i < count; ++i)
        smooth[i] += (arguments[i] - smooth[i]) * step;
}

/// A freeze of an empty memory is silent for ever. So the freeze waits until the sound fills the memory.
class FreezeGate {
public:
    /// Call it one time for each block of a stereo input. The memory has a length of `seconds`.
    bool permits(const float* const* audio, int blockSize, int sampleRate, int seconds) {
        const int full = seconds * sampleRate / blockSize;
        const auto isSound = [](float sample) { return std::abs(sample) > 0.001F; };
        if (heard_ > 0 || std::any_of(audio[0], audio[0] + blockSize, isSound) ||
            std::any_of(audio[1], audio[1] + blockSize, isSound))
            heard_ = std::min(heard_ + 1, full);
        return heard_ == full;
    }

private:
    int heard_ = 0; // blocks
};

/// A gain for stereo audio that moves to its new value in one block.
class SmoothGain {
public:
    void start(double gain) { gain_ = gain; }

    void apply(float* const* audio, int blockSize, double gain) {
        const double step = (gain - gain_) / blockSize;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
                audio[c][i] *= static_cast<float>(gain_ + step * (i + 1));
        gain_ = gain;
    }

private:
    double gain_ = 1.0;
};

/// Keeps a sample in the range of -1 to 1 without a hard edge. Below 0.7 it changes nothing.
inline float softLimit(float sample) {
    constexpr float kStart = 0.7F;
    const float over = std::abs(sample) - kStart;
    if (over <= 0.0F)
        return sample;
    return std::copysign(kStart + (1.0F - kStart) * std::tanh(over / (1.0F - kStart)), sample);
}

/// Gives a stereo effect with distortion the level of its input. The distortion lifts a quiet input much more
/// than a loud one, so no constant gain is correct for both. The time constant is 0.3 s: the effect keeps its
/// punch.
class LevelMatch {
public:
    /// Before the effect changes the block.
    void measureInput(const float* const* audio, int blockSize, double sampleRate) {
        follow(input_, audio, blockSize, sampleRate, 1.0);
    }

    /// The factor for `gain`, the constant gain for a usual input. After a jump of an argument, `gain`
    /// changes at once.
    double correction(const float* const* audio, int blockSize, double sampleRate, double gain) {
        follow(output_, audio, blockSize, sampleRate, gain);
        constexpr double kSilence = 1.0e-6;
        return std::clamp(std::sqrt((input_ + kSilence) / (output_ + kSilence)), 0.1, 4.0);
    }

private:
    static void follow(double& power, const float* const* audio, int blockSize, double sampleRate,
                       double gain) {
        double sum = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
                sum += static_cast<double>(audio[c][i]) * audio[c][i];
        power += (sum * gain * gain / (2.0 * blockSize) - power) * blockSize / (0.3 * sampleRate);
    }

    double input_ = 0.0; // the mean of the squares
    double output_ = 0.0;
};

template <typename Module>
typename Module::Arguments readArguments(cs_float* const* values) {
    typename Module::Arguments arguments{};
    for (std::size_t i = 0; i < arguments.size(); ++i)
        arguments[i] = std::isfinite(*values[i]) ? *values[i] : 0.0;
    return arguments;
}

/// The state of an opcode is one block of memory from Csound. The start of a note releases the old block, so
/// a note never sees the state of an older note. The parentheses set all members to zero, because some
/// originals read a member before they set it.
template <typename State>
State* makeState(CSOUND* csound, AUXCH& memory) {
    static_assert(alignof(State) <= 16);
    csound->AuxAlloc(csound, sizeof(State), &memory);
    return new (memory.auxp) State();
}

/// One block of audio of a module.
template <typename Module>
struct ModuleBlock {
    static constexpr std::size_t kChannels = std::max(Module::kInputs, Module::kOutputs);

    void render(Module& module, const typename Module::Arguments& arguments) {
        std::array<float*, kChannels> pointers{};
        for (std::size_t c = 0; c < kChannels; ++c)
            pointers[c] = channels[c].data();
        module.render(arguments, pointers.data());
    }

    std::array<std::array<float, Module::kBlockSize>, kChannels> channels;
};

// --- sources ---

template <typename Module>
struct SourceState {
    Module module;
    std::array<RateConverter, Module::kOutputs> converters;
    ModuleBlock<Module> block;
    std::uint32_t random;
    bool isStarted;
    double amplitude;
    std::size_t position;
    typename Module::Arguments lastArguments; // of `wantedGain`
    double wantedGain;
    double gain;
    double gainRise; // the part of the distance to `wantedGain` that `gain` rises in one period
};

/// aout name kamp, ...
template <typename Module>
struct SourceOpcode {
    OPDS h;
    cs_float* out[Module::kOutputs];
    cs_float* amplitude;
    cs_float* arguments[Module::kArguments];
    AUXCH memory;
};

template <typename Module>
int32_t initSource(CSOUND* csound, SourceOpcode<Module>* op) {
    auto* state = makeState<SourceState<Module>>(csound, op->memory);
    state->random = firstRandom(csound);
    for (RateConverter& converter : state->converters)
        converter.start(moduleRatesOf(csound).of(Module::kRate).fromModule);
    state->position = Module::kBlockSize;
    if constexpr (requires { Module::kGainHalfTime; })
        state->gainRise = 1.0 - std::pow(0.5, 1.0 / (Module::kGainHalfTime * op->h.insdshead->ekr));
    else
        state->gainRise = 1.0;
    return OK;
}

/// The factor that gives the module a peak of about 1. If the original smooths its arguments, the loud sound
/// of the old arguments continues for a short time. For this reason, the factor falls at once, but it rises
/// slowly.
template <typename Module>
double gainOf(SourceState<Module>& state, const typename Module::Arguments& arguments) {
    if constexpr (requires { Module::levels(); }) {
        if (!state.isStarted || arguments != state.lastArguments) {
            state.lastArguments = arguments;
            state.wantedGain = levelGain(Module::levels(), arguments);
        }
        if (!state.isStarted || state.wantedGain < state.gain)
            state.gain = state.wantedGain;
        else
            state.gain += state.gainRise * (state.wantedGain - state.gain);
        return state.gain;
    } else {
        return 1.0;
    }
}

template <typename Module>
int32_t performSource(CSOUND*, SourceOpcode<Module>* op) {
    auto& state = *static_cast<SourceState<Module>*>(op->memory.auxp);
    const auto arguments = readArguments<Module>(op->arguments);
    const RandomScope random(state.random);
    const double kamp = std::isfinite(*op->amplitude) ? *op->amplitude : 0.0;
    const double gain = gainOf(state, arguments);
    const double amplitude = kamp * gain;
    // Only a very fast jump of the pitch makes a higher peak.
    const auto limit = static_cast<float>(3.0 / gain);
    if (!state.isStarted) { // the control values are not known in the init pass
        state.isStarted = true;
        state.module.start(arguments);
        state.amplitude = amplitude;
    }
    if constexpr (requires { state.module.release(); })
        if (op->h.insdshead->relesing != 0)
            state.module.release();
    const int size = static_cast<int>(op->h.insdshead->ksmps);
    const int begin = static_cast<int>(op->h.insdshead->ksmps_offset);
    const int end = size - static_cast<int>(op->h.insdshead->ksmps_no_end);
    for (cs_float* channel : op->out)
        std::fill_n(channel, size, 0.0);
    const double step = (amplitude - state.amplitude) / size; // no click after a fast change
    for (int i = begin; i < end; ++i) {
        for (; state.converters[0].needsInput(); ++state.position) {
            if (state.position == Module::kBlockSize) {
                state.block.render(state.module, arguments);
                state.position = 0;
            }
            for (std::size_t c = 0; c < state.converters.size(); ++c)
                state.converters[c].push(state.block.channels[c][state.position]);
        }
        for (std::size_t c = 0; c < state.converters.size(); ++c)
            op->out[c][i] = std::clamp(state.converters[c].take(), -limit, limit) *
                            (state.amplitude + step * (i + 1));
    }
    state.amplitude = amplitude;
    return OK;
}

// --- effects and resonators ---

/// The modules have 16 bits for their sound memory and clip above 1, so the limit changes no normal sound.
inline float safeInput(double sample) {
    return std::isfinite(sample) ? static_cast<float>(std::clamp(sample, -8.0, 8.0)) : 0.0F;
}

/// At the lowest sample rate of an instrument, a module with 96 kHz and blocks of 60 samples needs 262.
inline constexpr std::size_t kReadySize = 512;

template <typename Module>
struct EffectState {
    Module module;
    ModuleBlock<Module> block;
    std::array<RateConverter, Module::kInputs> inputs;
    std::array<RateConverter, Module::kOutputs> outputs;
    std::array<std::array<float, kReadySize>, Module::kOutputs> ready; // waits for the output
    std::uint32_t random;
    bool isStarted;
    std::size_t filled; // samples in `block`
    std::size_t read;   // positions in `ready`
    std::size_t written;
};

/// aL, aR name aL, aR, ...
template <typename Module>
struct EffectOpcode {
    OPDS h;
    cs_float* out[Module::kOutputs];
    cs_float* in[Module::kInputs];
    cs_float* arguments[Module::kArguments];
    AUXCH memory;
};

template <typename Module>
int32_t initEffect(CSOUND* csound, EffectOpcode<Module>* op) {
    std::uint32_t random = firstRandom(csound);
    const RandomScope scope(random); // some originals take random numbers in their constructor
    auto* state = makeState<EffectState<Module>>(csound, op->memory);
    state->random = random;
    if constexpr (Module::kRate == kInstrumentRate)
        state->module.setSampleRate(op->h.insdshead->esr);
    const RatePair& rates = moduleRatesOf(csound).of(Module::kRate);
    for (RateConverter& input : state->inputs)
        input.start(rates.toModule);
    for (RateConverter& output : state->outputs)
        output.start(rates.fromModule);
    // This silence is a constant delay. It is long enough for the first block and for both filters, so the
    // output never waits for the module.
    state->written = Module::kBlockSize + static_cast<std::size_t>(rates.delay()) + 2;
    return OK;
}

/// Moves one sample for each input that the module can have now, and gives full blocks to the module.
template <typename Module>
void feed(EffectState<Module>& state, const typename Module::Arguments& arguments) {
    while (!state.inputs[0].needsInput()) {
        for (std::size_t c = 0; c < state.inputs.size(); ++c)
            state.block.channels[c][state.filled] = state.inputs[c].take();
        if (++state.filled < Module::kBlockSize)
            continue;
        state.filled = 0;
        state.block.render(state.module, arguments);
        for (std::size_t c = 0; c < state.outputs.size(); ++c)
            for (std::size_t i = 0; i < Module::kBlockSize; ++i)
                state.ready[c][(state.written + i) % kReadySize] = state.block.channels[c][i];
        state.written += Module::kBlockSize;
    }
}

/// One sample of an effect for the instrument. A filter for the sample rate can lift the peak of a loud
/// sound, so the limit is after the filter.
template <typename Module>
float takeOutput(RateConverter& output) {
    const float sample = output.take();
    if constexpr (requires { Module::kStopsAtOne; })
        return std::clamp(sample, -1.0F, 1.0F);
    else
        return sample;
}

/// The output is late by one block and by the length of the two filters, always by the same time.
template <typename Module>
int32_t performEffect(CSOUND*, EffectOpcode<Module>* op) {
    auto& state = *static_cast<EffectState<Module>*>(op->memory.auxp);
    const auto arguments = readArguments<Module>(op->arguments);
    const RandomScope random(state.random);
    if (!state.isStarted) {
        state.isStarted = true;
        state.module.start(arguments);
    }
    const int size = static_cast<int>(op->h.insdshead->ksmps);
    const int begin = static_cast<int>(op->h.insdshead->ksmps_offset); // for a resonator in a voice
    for (int i = 0; i < size; ++i) {
        if (i < begin) {
            for (cs_float* channel : op->out)
                channel[i] = 0.0;
            continue;
        }
        for (std::size_t c = 0; c < state.inputs.size(); ++c)
            state.inputs[c].push(safeInput(op->in[c][i]));
        feed(state, arguments);
        for (; state.outputs[0].needsInput(); ++state.read)
            for (std::size_t c = 0; c < state.outputs.size(); ++c)
                state.outputs[c].push(state.ready[c][state.read % kReadySize]);
        for (std::size_t c = 0; c < state.outputs.size(); ++c)
            op->out[c][i] = takeOutput<Module>(state.outputs[c]);
    }
    return OK;
}

// --- lists ---

/// One module with its opcode. `inputs` has the types of all arguments, as in Csound: k, i, and o for an
/// optional number that is 0.
struct ModuleEntry {
    const char* name;
    const char* inputs;
    bool (*append)(CSOUND*, const ModuleEntry&);
    /// Only for octet_modules_map: the first channel of a source without its level map.
    std::vector<float> (*measure)(std::span<const double> arguments, int samples, int noteSamples,
                                  std::uint32_t seed);
};

template <typename Module>
bool appendModule(CSOUND* csound, const ModuleEntry& entry) {
    constexpr const char* kOutputTypes = Module::kOutputs == 1 ? "a" : "aa";
    if constexpr (requires { Module::levels(); })
        Module::levels(); // its first use takes a lock, so it is not on the audio thread (H7)
    if constexpr (Module::kInputs == 0)
        return csound->AppendOpcode(csound, entry.name, sizeof(SourceOpcode<Module>), 0, kOutputTypes,
                                    entry.inputs, reinterpret_cast<SUBR>(initSource<Module>),
                                    reinterpret_cast<SUBR>(performSource<Module>), nullptr) == 0;
    else
        return csound->AppendOpcode(csound, entry.name, sizeof(EffectOpcode<Module>), 0, kOutputTypes,
                                    entry.inputs, reinterpret_cast<SUBR>(initEffect<Module>),
                                    reinterpret_cast<SUBR>(performEffect<Module>), nullptr) == 0;
}

template <typename Module>
std::vector<float> measureModule(std::span<const double> values, int samples, int noteSamples,
                                 std::uint32_t seed) {
    typename Module::Arguments arguments{};
    std::copy_n(values.begin(), arguments.size(), arguments.begin());
    struct State {
        Module module;
        ModuleBlock<Module> block;
    };
    const std::unique_ptr<State> state(new State());
    std::uint32_t randomState = seed;
    const RandomScope random(randomState);
    state->module.start(arguments);
    std::vector<float> audio;
    while (static_cast<int>(audio.size()) < samples) {
        if constexpr (requires { state->module.release(); })
            if (static_cast<int>(audio.size()) >= noteSamples)
                state->module.release();
        state->block.render(state->module, arguments);
        audio.insert(audio.end(), state->block.channels[0].begin(), state->block.channels[0].end());
    }
    return audio;
}

template <typename Module>
constexpr ModuleEntry moduleEntry(const char* name, const char* inputs) {
    if constexpr (Module::kInputs == 0)
        return {name, inputs, appendModule<Module>, measureModule<Module>};
    else
        return {name, inputs, appendModule<Module>, nullptr};
}

std::span<const ModuleEntry> synthModules();      // oscillators, chords and noise
std::span<const ModuleEntry> drumModules();       // sources with an own envelope, and the low-pass gate
std::span<const ModuleEntry> objectModules();     // struck, blown and bowed objects, and resonators
std::span<const ModuleEntry> cloudModules();      // effects
std::span<const ModuleEntry> beadModules();       // grains and an echo (F10)
std::span<const ModuleEntry> airwindowsModules(); // tape, drive and reverbs (F10)
std::span<const ModuleEntry> warpsModules();      // folder, ring modulator, vocoder and shifter (F10)
std::span<const ModuleEntry> plateModules();      // a long reverb (F10)

} // namespace octet::csound
