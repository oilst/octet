#include "Host.h"
#include "ModuleRunner.h"
#include "Modules.h"
#include "csdl.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <type_traits>

namespace octet::csound {
namespace {

static_assert(std::is_same_v<cs_float, double>);

Host& hostOf(CSOUND* csound) {
    return *static_cast<Host*>(csound->GetHostData(csound));
}

// --- memory and error exit ---

[[noreturn]] void exitPerformance(CSOUND* csound, int32_t) {
    Host& host = hostOf(csound);
    if (!host.exitTargetIsSet)
        std::abort(); // the last step: the destruction needs more than the reserve of the arena
    OCTET_EXIT_TO(host.exitTarget);
}

void* allocate(CSOUND* csound, std::size_t size) {
    void* memory = hostOf(csound).arena.allocate(size);
    if (memory == nullptr)
        exitPerformance(csound, 1);
    return memory;
}

void* allocateClear(CSOUND* csound, std::size_t size) {
    return std::memset(allocate(csound, size), 0, size);
}

void* allocateAligned(CSOUND* csound, std::size_t size, std::size_t) {
    return allocateClear(csound, size);
}

/// Memory from before installHostFunctions stays until the end of the instance: Csound then frees all of it.
void release(CSOUND* csound, void* memory) {
    Arena& arena = hostOf(csound).arena;
    if (memory != nullptr && arena.owns(memory))
        arena.release(memory);
}

void* reallocate(CSOUND* csound, void* old, std::size_t size) {
    if (old != nullptr && !hostOf(csound).arena.owns(old))
        return hostOf(csound).systemReallocate(csound, old, size);
    void* memory = allocate(csound, size);
    if (old != nullptr) {
        std::memcpy(memory, old, std::min(size, Arena::sizeOf(old)));
        release(csound, old);
    }
    return memory;
}

/// Some opcodes take a random seed from the clock. The same part must always give the same audio (B7).
uint32_t fixedSeed() {
    return 20011;
}

// --- opcodes ---

struct StartOpcode {
    OPDS h;
};

void freeBuffers(CSOUND* csound, INSDS* instance) {
    while (instance->auxchp != nullptr) {
        AUXCH* buffer = instance->auxchp;
        instance->auxchp = buffer->nxtchp;
        release(csound, buffer->auxp);
        *buffer = {};
    }
}

/// The first statement of the voice and of the effect. Csound uses the memory of an old note again and does
/// not clear it. Then a variable without a value, or an opcode that does not set its complete state,
/// continues from the old note. This opcode puts the memory of a new instance there before the other opcodes
/// start. Thus a note never depends on the notes before it, and a reset is equal to a new load (H3).
int32_t startInstance(CSOUND* csound, StartOpcode* op) {
    Host& host = hostOf(csound);
    INSDS* instance = op->h.insdshead;
    InstanceImage& image = host.images[static_cast<std::size_t>(instance->insno - 1)];
    const auto address = reinterpret_cast<std::uintptr_t>(instance);
    auto* memory = reinterpret_cast<std::byte*>(instance->lclbas);
    const std::size_t size = Arena::sizeOf(instance);
    if (image.words == nullptr) { // the first note: its memory is new
        image.count = (address + size - reinterpret_cast<std::uintptr_t>(memory)) / sizeof(std::uint64_t);
        image.words = static_cast<std::uint64_t*>(allocate(csound, image.count * sizeof(std::uint64_t)));
        image.origin = address;
        std::memcpy(image.words, memory, image.count * sizeof(std::uint64_t));
        return OK;
    }
    if (instance->init_pass <= 1) // the memory is new
        return OK;
    freeBuffers(csound, instance);
    for (std::size_t i = 0; i < image.count; ++i) {
        std::uint64_t word = image.words[i];
        // New memory contains zeros, constants, and pointers. Pointers into the instance must move with it.
        if (word - image.origin < size)
            word += address - image.origin;
        std::memcpy(memory + i * sizeof word, &word, sizeof word);
    }
    return OK;
}

/// Csound sets one pointer for each letter of the type text, so an opcode for a part with 4 knobs must not
/// have 16 outputs.
template <int numKnobs> struct KnobOpcode {
    OPDS h;
    cs_float* values[numKnobs];
    cs_float* beat;
};

template <int numKnobs> int32_t readKnobTargets(CSOUND* csound, KnobOpcode<numKnobs>* op) {
    const Host& host = hostOf(csound);
    for (std::size_t i = 0; i < numKnobs; ++i)
        *op->values[i] = host.knobTargets[i];
    *op->beat = host.beatSeconds;
    return OK;
}

template <int numKnobs> struct MovingKnobOpcode {
    KnobOpcode<numKnobs> knobs;
    std::array<double, numKnobs> lead; // the distance from the smoothed value to the value of this note
    bool isNew;
};

/// A new note starts with the exact values of its step, because a struck or plucked sound takes its colour
/// from the first values. The effect starts after a reset, and its knobs do not move then.
template <int numKnobs> int32_t startKnobs(CSOUND* csound, MovingKnobOpcode<numKnobs>* op) {
    const Host& host = hostOf(csound);
    for (std::size_t i = 0; i < numKnobs; ++i)
        op->lead[i] = host.knobTargets[i] - host.knobs[i];
    op->isNew = true;
    return readKnobTargets(csound, &op->knobs);
}

/// The lead goes to 0 as the smoothed value goes to its target. So the note keeps its value while the target
/// stays, and follows a later change smoothly.
template <int numKnobs> int32_t readKnobs(CSOUND* csound, MovingKnobOpcode<numKnobs>* op) {
    const Host& host = hostOf(csound);
    for (std::size_t i = 0; i < numKnobs; ++i) {
        if (!op->isNew) // the frame of the start is already in the lead
            op->lead[i] *= host.knobRests[i];
        *op->knobs.values[i] = host.knobs[i] + op->lead[i];
    }
    op->isNew = false;
    *op->knobs.beat = host.beatSeconds;
    return OK;
}

struct LimitOpcode {
    OPDS h;
    cs_float* out;
    cs_float* in;
    cs_float* low;
    cs_float* high;
};

/// The order of the comparisons turns NaN into the low limit.
double limited(double value, double low, double high) {
    return value >= low ? std::min(value, high) : low;
}

int32_t limitValue(CSOUND*, LimitOpcode* op) {
    *op->out = limited(*op->in, *op->low, *op->high);
    return OK;
}

int32_t limitSignal(CSOUND*, LimitOpcode* op) {
    const double low = *op->low;
    const double high = *op->high;
    for (int i = 0; i < kFrameSize; ++i)
        op->out[i] = limited(op->in[i], low, high);
    return OK;
}

struct DensityOpcode {
    LimitOpcode limit;
    double previous; // 0 before the first value
};

int32_t startDensity(CSOUND* csound, DensityOpcode* op) {
    op->previous = 0.0;
    return IS_ASIG_ARG(op->limit.out) ? OK : limitValue(csound, &op->limit);
}

/// The opcodes fof and fog read outside their tables after a sudden large drop of the density. So a value can
/// only change by a factor of 2 in one step.
double steadyDensity(DensityOpcode* op, double value) {
    const double wanted = limited(value, *op->limit.low, *op->limit.high);
    if (op->previous > 0.0)
        op->previous = std::clamp(wanted, 0.5 * op->previous, 2.0 * op->previous);
    else
        op->previous = wanted;
    return op->previous;
}

int32_t limitDensity(CSOUND*, DensityOpcode* op) {
    *op->limit.out = steadyDensity(op, *op->limit.in);
    return OK;
}

int32_t limitDensitySignal(CSOUND*, DensityOpcode* op) {
    for (int i = 0; i < kFrameSize; ++i)
        op->limit.out[i] = steadyDensity(op, op->limit.in[i]);
    return OK;
}

struct StereoOpcode {
    OPDS h;
    cs_float* left;
    cs_float* right;
};

struct VoiceOpcode {
    OPDS h;
    cs_float* left;
    cs_float* right;
    int64_t samplesLeft; // from the start of the current frame to the end of the note
};

/// Runs last in the init pass of a voice, after the code can have changed p3 and the release time.
int32_t limitVoiceLength(CSOUND*, VoiceOpcode* op) {
    constexpr double kMaxReleaseSeconds = 20.0;
    INSDS* voice = op->h.insdshead;
    voice->p3.value = limited(voice->p3.value, minNoteSeconds(voice->esr), kMaxNoteSeconds);
    const auto maxRelease = static_cast<int32_t>(kMaxReleaseSeconds * voice->ekr);
    voice->xtratim = std::clamp(voice->xtratim, 0, maxRelease);
    if (voice->xtratim > 0) {
        // Csound cuts the last frame before the release at the end of the note, but the sound continues.
        voice->no_end = 0;
        op->samplesLeft = std::numeric_limits<int64_t>::max();
        return OK;
    }
    // Csound can play a note without a release for one frame too long.
    op->samplesLeft = static_cast<int64_t>(voice->ksmps_offset + voice->p3.value * voice->esr);
    // The unused samples of the last frame. Csound calculates them before the code changes p3.
    voice->no_end = static_cast<uint32_t>((kFrameSize - op->samplesLeft % kFrameSize) % kFrameSize);
    return OK;
}

int32_t addVoice(CSOUND* csound, VoiceOpcode* op) {
    Host& host = hostOf(csound);
    const auto start = static_cast<std::size_t>(op->h.insdshead->ksmps_offset);
    const auto end = static_cast<std::size_t>(
        std::clamp<int64_t>(op->samplesLeft, 0, kFrameSize - op->h.insdshead->ksmps_no_end));
    for (std::size_t i = start; i < end; ++i) {
        host.busLeft[i] += op->left[i];
        host.busRight[i] += op->right[i];
    }
    op->samplesLeft -= kFrameSize;
    if (op->h.insdshead->xtratim == 0 && op->samplesLeft > 0) {
        host.cutLeft += op->left[kFrameSize - 1];
        host.cutRight += op->right[kFrameSize - 1];
    }
    return OK;
}

int32_t readBus(CSOUND* csound, StereoOpcode* op) {
    Host& host = hostOf(csound);
    std::ranges::copy(host.busLeft, op->left);
    std::ranges::copy(host.busRight, op->right);
    host.busLeft.fill(0.0);
    host.busRight.fill(0.0);
    return OK;
}

int32_t writeOutput(CSOUND* csound, StereoOpcode* op) {
    Host& host = hostOf(csound);
    std::copy_n(op->left, kFrameSize, host.outLeft.begin());
    std::copy_n(op->right, kFrameSize, host.outRight.begin());
    return OK;
}

template <typename Opcode>
bool append(CSOUND* csound, const char* name, const char* outputs, const char* inputs,
            int32_t (*init)(CSOUND*, Opcode*), int32_t (*perform)(CSOUND*, Opcode*)) {
    return csound->AppendOpcode(csound, name, sizeof(Opcode), 0, outputs, inputs,
                                reinterpret_cast<SUBR>(init), reinterpret_cast<SUBR>(perform), nullptr) == 0;
}

/// The two opcodes that give the knobs and the length of a beat to the code. One letter is one output. Csound
/// keeps the pointers to the names and the types, so all arguments are literals.
template <int numKnobs, std::size_t numLetters>
bool appendKnobs(CSOUND* csound, const char* initName, const char (&initTypes)[numLetters],
                 const char* controlName, const char (&controlTypes)[numLetters]) {
    static_assert(numLetters - 1 == numKnobs + 1); // without the end of the text; with the beat
    return append<KnobOpcode<numKnobs>>(csound, initName, initTypes, "", readKnobTargets<numKnobs>,
                                        nullptr) &&
           append<MovingKnobOpcode<numKnobs>>(csound, controlName, controlTypes, "", startKnobs<numKnobs>,
                                              readKnobs<numKnobs>);
}

} // namespace

const ModuleRates& moduleRatesOf(CSOUND* csound) {
    return *hostOf(csound).moduleRates;
}

bool registerHostOpcodes(CSOUND_* csound) {
    // Csound keeps the pointer to each name, so the names are literals.
    return append<StartOpcode>(csound, "octstart", "", "", startInstance, nullptr) &&
           appendKnobs<kOldKnobCount>(csound, "octknobsi", "iiiii", "octknobsk", "kkkkk") &&
           appendKnobs<kKnobCount>(csound, "octknobsi16", "iiiiiiiiiiiiiiiii", //
                                   "octknobsk16", "kkkkkkkkkkkkkkkkk") &&
           append<LimitOpcode>(csound, "octlimit.a", "a", "aii", nullptr, limitSignal) &&
           append<LimitOpcode>(csound, "octlimit.i", "i", "iii", limitValue, nullptr) &&
           append<LimitOpcode>(csound, "octlimit.k", "k", "kii", limitValue, limitValue) &&
           append<DensityOpcode>(csound, "octdensity.a", "a", "aii", startDensity, limitDensitySignal) &&
           append<LimitOpcode>(csound, "octdensity.i", "i", "iii", limitValue, nullptr) &&
           append<DensityOpcode>(csound, "octdensity.k", "k", "kii", startDensity, limitDensity) &&
           append<VoiceOpcode>(csound, "octvoice", "", "aa", limitVoiceLength, addVoice) &&
           append<StereoOpcode>(csound, "octbus", "aa", "", nullptr, readBus) &&
           append<StereoOpcode>(csound, "octoutput", "", "aa", nullptr, writeOutput) &&
           registerModuleOpcodes(csound);
}

void installHostFunctions(CSOUND_* csound) {
    hostOf(csound).systemReallocate = csound->ReAlloc;
    csound->Malloc = allocate;
    csound->Calloc = allocateClear;
    csound->CallocAligned = allocateAligned;
    csound->ReAlloc = reallocate;
    csound->Free = release;
    csound->LongJmp = reinterpret_cast<decltype(csound->LongJmp)>(&exitPerformance);
    csound->GetRandomSeedFromTime = fixedSeed;
}

} // namespace octet::csound
