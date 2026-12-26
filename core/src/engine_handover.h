// The programs that go from the control thread to the audio thread and back.
#pragma once
#include "octet/core/Engine.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace octet {

/// The range of a knob without its text, ready for the audio thread.
struct KnobRange {
    double min = 0.0;
    double max = 1.0;
    bool logarithmic = false;

    KnobRange() = default;
    explicit KnobRange(const Knob& knob) : min(knob.min), max(knob.max), logarithmic(knob.isLogarithmic()) {}

    /// The same values as Knob::fromNormalised.
    double at(double position) const noexcept {
        if (!(max > min))
            return min;
        const double value = logarithmic ? min * std::pow(max / min, position) : min + position * (max - min);
        return std::clamp(value, min, max);
    }
};

/// A program with all that playback needs. The control thread makes and destroys it. In between, exactly one
/// owner has it: the pending pointer of the slot, the audio thread or the garbage queue.
struct LoadedProgram {
    explicit LoadedProgram(Engine::Program source) : program(std::move(source)) {
        std::transform(program.knobs.begin(), program.knobs.end(), ranges.begin(),
                       [](const Knob& knob) { return KnobRange(knob); });
        gain = program.gain > 0.0 && std::isfinite(program.gain) ? static_cast<float>(program.gain) : 0.0f;
        notes.reserve(capacityFor(program.pattern.events.size()));
        values.reserve(capacityFor(program.pattern.changes.size()));
    }
    Instrument* instrument() const noexcept { return program.instrument.get(); }

    Engine::Program program;
    std::array<KnobRange, kKnobCount> ranges; // 0 to 1 for a place without a knob. No code reads its value
    float gain = 1.0f;
    std::uint32_t owner = 0;            // counts the tracks that had the slot; see Engine::releaseSlot
    std::uint32_t serial = 0;           // of the instrument in the slot, for Engine::stoppedByOverload
    std::vector<NoteEvent> notes;       // the notes of one segment
    std::vector<StepValueEvent> values; // the changes of the step values in the same segment
    LoadedProgram* next = nullptr;      // for the list of GarbageQueue

private:
    /// Enough for a block of eight beats. A usual block has less than one beat.
    std::size_t capacityFor(std::size_t entries) const {
        constexpr double kBeats = 8.0;
        const double loop = program.pattern.loopBeats;
        const double repeats = loop > 0.0 ? std::ceil(kBeats / loop) + 1.0 : 1.0;
        return entries * static_cast<std::size_t>(std::min(repeats, 256.0));
    }
};

/// Returns programs from the audio thread to the control thread, which destroys them. If the queue is full,
/// the audio thread keeps the programs in a list and tries again in the next block.
class GarbageQueue {
public:
    GarbageQueue() = default;
    GarbageQueue(const GarbageQueue&) = delete;
    GarbageQueue& operator=(const GarbageQueue&) = delete;
    ~GarbageQueue() { destroyAll(); }

    // Audio thread.
    void add(LoadedProgram* program) noexcept {
        if (kept_ == nullptr && push(program))
            return;
        program->next = kept_;
        kept_ = program;
    }
    void retry() noexcept {
        while (kept_ != nullptr) {
            LoadedProgram* const next =
                kept_->next; // after push() the control thread can destroy the program
            if (!push(kept_))
                return;
            kept_ = next;
        }
    }

    // Control thread.
    void destroyReturned() {
        const auto written = written_.load(std::memory_order_acquire);
        auto read = read_.load(std::memory_order_relaxed);
        for (; read != written; ++read) {
            delete items_[read % kCapacity];
            read_.store(read + 1, std::memory_order_release);
        }
    }
    /// Only while the audio thread does not run.
    void destroyAll() {
        destroyReturned();
        while (kept_ != nullptr)
            delete std::exchange(kept_, kept_->next);
    }

private:
    bool push(LoadedProgram* program) noexcept {
        const auto written = written_.load(std::memory_order_relaxed);
        if (written - read_.load(std::memory_order_acquire) == kCapacity)
            return false;
        items_[written % kCapacity] = program;
        written_.store(written + 1, std::memory_order_release);
        return true;
    }

    static constexpr std::size_t kCapacity = 64;
    std::array<LoadedProgram*, kCapacity> items_{};
    std::atomic<std::size_t> written_{0};
    std::atomic<std::size_t> read_{0};
    LoadedProgram* kept_ = nullptr;
};

} // namespace octet
