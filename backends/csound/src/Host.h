// The connection between one Csound instance and GrooveLM: memory, jumps, and the opcodes that pass audio and
// knobs.
//
// This file does not include Csound headers: csound.h and csdl.h cannot be used in the same source file.
#pragma once
#include "Arena.h"
#include "octet/core/Model.h"
#include <algorithm>
#include <array>
#include <csetjmp>
#include <cstddef>
#include <cstdint>
#include <memory>

struct CSOUND_;

// The BSD variants do not save the signal mask, so they need no system call on the audio thread.
#ifdef _WIN32
#define OCTET_SET_EXIT_TARGET(target) setjmp(target)
#define OCTET_EXIT_TO(target) longjmp(target, 1)
#else
#define OCTET_SET_EXIT_TARGET(target) _setjmp(target)
#define OCTET_EXIT_TO(target) _longjmp(target, 1)
#endif

namespace octet::csound {

inline constexpr int kFrameSize = 32; // ksmps
inline constexpr double kMaxNoteSeconds = 60.0;
/// The shortest note. It is longer than one frame: if a note starts and ends in the same frame, some opcodes
/// of Csound copy a negative number of samples and the process stops.
constexpr double minNoteSeconds(double sampleRate) {
    return std::max(0.001, (kFrameSize + 1) / sampleRate);
}

class MessageLog;
struct ModuleRates;

/// The memory of a new Csound instance of one instrument: its variables and the state of its opcodes.
struct InstanceImage {
    std::uint64_t* words = nullptr; // in the arena
    std::size_t count = 0;
    std::uintptr_t origin = 0; // the address of the instance that gave the image
};

struct Host {
    explicit Host(std::size_t memoryLimit) : arena(memoryLimit, kMemoryReserve) {}

    /// Only for the destruction of the Csound instance.
    static constexpr std::size_t kMemoryReserve = std::size_t{1} << 20;

    using Channel = std::array<double, kFrameSize>;

    Arena arena;
    MessageLog* log = nullptr;
    std::array<double, kKnobCount> knobTargets{};
    std::array<double, kKnobCount> knobs{};     // smoothed
    std::array<double, kKnobCount> knobRests{}; // the part of the distance to the target that this frame left
    double beatSeconds = 0.5;
    Channel busLeft{}; // sum of the notes
    Channel busRight{};
    /// The sum of the last samples of the notes that sound without a release. Csound stops these notes at once
    /// when all notes go to their release.
    double cutLeft = 0.0;
    double cutRight = 0.0;
    Channel outLeft{};
    Channel outRight{};
    std::array<InstanceImage, 2> images{}; // of the instruments 1 and 2
    std::shared_ptr<const ModuleRates> moduleRates; // set it before the first note

    /// The target of a Csound error exit. Csound's own target is only valid during its first performance
    /// call.
    std::jmp_buf exitTarget{};
    bool exitTargetIsSet = false;
    void* (*systemReallocate)(CSOUND_*, void*, std::size_t) = nullptr;
};

/// Call before the compilation. The host data of the instance must be a Host.
bool registerHostOpcodes(CSOUND_* csound);
/// Call after csoundStart. From then on the instance takes its memory from the arena.
void installHostFunctions(CSOUND_* csound);

} // namespace octet::csound
