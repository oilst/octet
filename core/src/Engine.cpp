#include "octet/core/Engine.h"
#include "engine_handover.h"
#include "engine_mix.h"
#include "engine_overload.h"
#include "engine_timeline.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <utility>

namespace octet {
namespace {

constexpr float kFaderRange = 1.25f; // the fader position 0.8 is 0 dB
constexpr float kMainGain = 0.8f;
constexpr float kMainCeiling = 0.98f;
constexpr double kMixRampSeconds = 0.02;
constexpr double kFadeSeconds = 0.01;
constexpr int kLatencyWithoutProgram = 32;
constexpr int kNoProgram = -1;

constexpr float kKnobRounding = 1e-6f; // a host parameter and the session can have this difference

constexpr float kSilence = 1e-4f; // -80 dB
// A delay effect can be silent between two echoes: 3/4 beat at 60 BPM is 0.75 s. A tail that is silent for a
// longer time has ended. While the transport is stopped, an instrument that sleeps keeps its effect memory.
// It must not sleep before the last echo, because the echo would then sound after the next start.
constexpr double kTailSilenceSeconds = 1.0;
constexpr double kSleepSilenceSeconds = 3.0;
constexpr double kMaxTailSeconds = 8.0;
constexpr int kMaxRingingTails = 3;
constexpr int kMaxTails = kMaxRingingTails + 3; // the others fade out

constexpr std::int64_t kNoLimit = std::numeric_limits<std::int64_t>::max();

/// On macOS and Linux this reads a counter of the processor and does not call the system.
std::int64_t steadyNanoseconds() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

bool isSlot(int slot) {
    return slot >= 0 && slot < kMaxTracks;
}

void storeLimited(std::atomic<float>& target, float value, float low, float high) noexcept {
    if (!std::isnan(value))
        target.store(std::clamp(value, low, high), std::memory_order_release);
}

/// A shift can start a note before its step. If the step is at the start of the host loop, the note starts at
/// the end of the pass before, and a release at the wrap would remove it. If the loop has full cycles of the
/// track, the track thus continues as without the loop. The other tracks have no such note.
bool continuesAfterWrap(const Pattern& pattern, double loopLength) noexcept {
    constexpr double kTolerance = 1e-3; // beats: some hosts round the ends of the loop to samples
    if (!pattern.hasEarlyNotes || !(pattern.loopBeats > 0.0))
        return false;
    const double cycles = std::round(loopLength / pattern.loopBeats);
    return cycles >= 1.0 && std::abs(loopLength - cycles * pattern.loopBeats) <= kTolerance;
}

/// The other writers are takePeak and reset, which set the value to 0.
void raisePeak(std::atomic<float>& peak, float value) noexcept {
    float seen = peak.load(std::memory_order_relaxed);
    while (value > seen && !peak.compare_exchange_strong(seen, value, std::memory_order_relaxed)) {
    }
}

float highestMagnitude(const StereoBuffer& buffer, int samples) noexcept {
    float highest = 0.0f;
    for (int i = 0; i < samples; ++i)
        highest = std::max(highest, std::max(std::abs(buffer.left[i]), std::abs(buffer.right[i])));
    return highest;
}

void clear(const StereoBuffer& buffer, int samples) noexcept {
    std::fill_n(buffer.left, samples, 0.0f);
    std::fill_n(buffer.right, samples, 0.0f);
}

void addTo(const StereoBuffer& sum, const StereoBuffer& source, int samples) noexcept {
    for (int i = 0; i < samples; ++i)
        sum.left[i] += source.left[i];
    for (int i = 0; i < samples; ++i)
        sum.right[i] += source.right[i];
}

/// Copies to the host buffer at `offset`. The host can leave out one or both channels.
void copyOut(const StereoBuffer& target, int offset, const StereoBuffer& source, int samples) noexcept {
    if (target.left != nullptr)
        std::copy_n(source.left, samples, target.left + offset);
    if (target.right != nullptr)
        std::copy_n(source.right, samples, target.right + offset);
}

void clearOut(const StereoBuffer& target, int offset, int samples) noexcept {
    if (target.left != nullptr)
        std::fill_n(target.left + offset, samples, 0.0f);
    if (target.right != nullptr)
        std::fill_n(target.right + offset, samples, 0.0f);
}

/// An allocated stereo buffer.
struct Scratch {
    void allocate(int samples) {
        left.assign(static_cast<std::size_t>(samples), 0.0f);
        right.assign(static_cast<std::size_t>(samples), 0.0f);
    }
    StereoBuffer view() noexcept { return {left.data(), right.data()}; }
    std::vector<float> left, right;
};

/// An instrument that sounds: the current one of a slot, or the tail of a replaced one.
struct Voice {
    LoadedProgram* loaded = nullptr;
    Ramp gain;
    std::array<double, kKnobCount> knobs{};
    StepValues stepValues; // the last ones. A tail and a stopped transport keep them, so nothing jumps
    std::int64_t silentSamples = 0; // since the last sample above kSilence
    std::int64_t tailSamples = 0;   // since the replacement
    bool fading = false;
    bool isNew = false;     // no block yet: it uses Engine::Program::knobChange
    bool isStopped = false; // by the overload protection: it stays in its slot, but does not render
    bool hasOwnMix = false; // its track is gone: `left` and `right` replace the ramps of the slot
    Ramp left, right;

    bool active() const noexcept { return loaded != nullptr; }
    bool plays() const noexcept { return active() && !isStopped; }
    void releaseNotes() noexcept {
        loaded->instrument()->releaseNotes();
        silentSamples = 0;
    }
};

/// What an instrument gets in one segment. A tail gets nothing.
struct VoiceEvents {
    std::span<const NoteEvent> notes;
    std::span<const StepValueEvent> values;
};

/// Limits, in samples, for the time that a voice continues to render.
struct VoiceLimits {
    std::int64_t silence = kNoLimit;
    std::int64_t tail = kNoLimit;
};

/// The mix values of a slot at the start of a block.
struct MixTarget {
    float left = 0.0f;
    float right = 0.0f;
};

struct Slot {
    Slot() {
        for (auto& knob : knobs)
            knob.store(0.5f, std::memory_order_relaxed);
    }

    // Control thread to audio thread. The program that releases the slot comes before the mix of the next
    // track. The audio thread reads them in the opposite order, see Engine::Impl::process.
    std::atomic<LoadedProgram*> pending{nullptr};
    std::atomic<float> volume{0.8f};
    std::atomic<float> pan{0.0f};
    std::atomic<bool> mute{false};
    std::atomic<bool> solo{false};
    std::array<std::atomic<float>, kKnobCount> knobs;
    // Audio thread to control thread.
    std::atomic<float> peak{0.0f};
    std::atomic<std::uint32_t> stoppedSerial{0}; // of the instrument that the overload protection stopped

    // Control thread writes, any thread reads.
    std::atomic<std::uint32_t> serial{0}; // of the last instrument

    // Control thread only.
    std::weak_ptr<Instrument> lastInstrument; // not a pointer: a new instrument can have the same address
    std::uint32_t nextOwner = 0;

    // Audio thread only.
    std::uint32_t owner = 0;
    Voice current;
    std::array<Voice, kMaxTails> tails; // the oldest first
    int tailCount = 0;
    Ramp left, right;
    bool mixIsNew = true;  // the next block starts at the mix values, without a ramp
    Limiter limiter{1.0f}; // turns a hot part down and does not clip it (G8)

    std::span<Voice> ringing() noexcept { return {tails.data(), static_cast<std::size_t>(tailCount)}; }
    bool sounds() const noexcept { return current.plays() || tailCount > 0; }
    /// False if only tails of an earlier track sound. The mix can then change without a ramp.
    bool usesMix() noexcept {
        const auto tail = ringing();
        return current.plays() ||
               std::any_of(tail.begin(), tail.end(), [](const Voice& voice) { return !voice.hasOwnMix; });
    }
};

} // namespace

struct Engine::Impl {
    explicit Impl(Clock source) : clock(source != nullptr ? source : steadyNanoseconds) {
        latency.fill(kNoProgram);
    }
    ~Impl() {
        dropTails();
        for (Slot& slot : slots) {
            delete slot.pending.load();
            delete slot.current.loaded;
        }
    }

    // --- control thread ---
    void prepare(double newSampleRate, int newMaxBlock);
    void hand(int slot, Engine::Program program);
    void release(int slot);
    void dropTails();

    // --- audio thread ---
    void process(const Transport&, const OutputBuffers&, int numSamples) noexcept;
    void dropSound() noexcept;
    void startAgain() noexcept;
    bool takePending(std::size_t index) noexcept;
    void replaceCurrent(std::size_t index, LoadedProgram*) noexcept;
    Voice startVoice(Slot&, LoadedProgram*) noexcept;
    void addTail(Slot&, Voice) noexcept;
    void removeTail(Slot&, int index) noexcept;
    void removeTails(Slot& slot) noexcept {
        while (slot.tailCount > 0)
            removeTail(slot, slot.tailCount - 1);
    }
    void startFade(Voice& voice) const noexcept {
        voice.fading = true;
        voice.gain.moveTo(0.0f, fadeSamples);
    }
    void releaseNotesAfter(Timeline::Move) noexcept;
    std::array<MixTarget, kMaxTracks> readMix() const noexcept;
    void moveMix(Slot&, const MixTarget&) const noexcept;
    void updateKnobs(Slot&) noexcept;
    void stopOverload(double blockSeconds) noexcept;
    void renderSegment(const Timeline::Segment&, const OutputBuffers&, int offset) noexcept;
    bool renderSlot(std::size_t index, const Timeline::Segment&) noexcept;
    void renderCurrent(Slot&, const Timeline::Segment&) noexcept;
    void renderTails(Slot&, bool withOwnMix, int numSamples) noexcept;
    bool renderVoice(Voice&, const VoiceEvents&, int numSamples, VoiceLimits) noexcept;
    void renderPart(Voice&, const VoiceEvents&, int offset, int numSamples) noexcept;
    int samplesFor(double seconds) const { return static_cast<int>(std::lround(seconds * sampleRate)); }

    const Clock clock;
    // Control thread.
    std::array<int, kMaxTracks> latency{};
    // Set in prepare().
    double sampleRate = 48000.0;
    int maxBlock = 0;
    int mixRampSamples = 0;
    int fadeSamples = 0;
    VoiceLimits tailLimits;
    VoiceLimits sleepLimits;
    Scratch voiceBuffer, slotBuffer, mainBuffer;
    // Shared.
    std::array<Slot, kMaxTracks> slots;
    GarbageQueue garbage;
    std::atomic<float> mainPeak{0.0f};
    std::atomic<double> playPosition{-1.0};
    std::atomic<bool> mustReset{false};
    std::atomic<bool> protects{false};
    // Audio thread.
    Timeline timeline;
    Limiter limiter{kMainCeiling};
    OverloadMeter overload;
    bool measures = false; // the protection is on in this block
};

// --- control thread ---

void Engine::Impl::prepare(double newSampleRate, int newMaxBlock) {
    sampleRate = newSampleRate > 0.0 && std::isfinite(newSampleRate) ? newSampleRate : 48000.0;
    maxBlock = std::max(newMaxBlock, 1);
    mixRampSamples = samplesFor(kMixRampSeconds);
    fadeSamples = samplesFor(kFadeSeconds);
    tailLimits = {samplesFor(kTailSilenceSeconds), samplesFor(kMaxTailSeconds)};
    sleepLimits = {samplesFor(kSleepSilenceSeconds), kNoLimit};
    for (Scratch* buffer : {&voiceBuffer, &slotBuffer, &mainBuffer})
        buffer->allocate(maxBlock);

    dropTails();
    garbage.destroyAll();
    for (Slot& slot : slots) {
        slot.peak = 0.0f;
        slot.limiter.prepare(sampleRate);
        slot.mixIsNew = true;
        if (slot.current.active()) {
            slot.current.releaseNotes();
            slot.current.gain.jumpTo(slot.current.loaded->gain);
        }
    }
    mainPeak = 0.0f;
    playPosition = -1.0;
    timeline.reset(sampleRate);
    limiter.prepare(sampleRate);
    overload.restart();
}

void Engine::Impl::dropTails() {
    for (Slot& slot : slots)
        while (slot.tailCount > 0)
            delete slot.tails[static_cast<std::size_t>(--slot.tailCount)].loaded;
}

void Engine::Impl::hand(int slot, Engine::Program program) {
    const auto index = static_cast<std::size_t>(slot);
    Slot& target = slots[index];
    latency[index] = program.instrument ? program.instrument->latencySamples() : kNoProgram;
    if (program.instrument == nullptr || target.lastInstrument.lock() != program.instrument) {
        target.lastInstrument = program.instrument;
        target.serial.fetch_add(1, std::memory_order_relaxed);
    }
    auto loaded = std::make_unique<LoadedProgram>(std::move(program));
    loaded->owner = target.nextOwner;
    loaded->serial = target.serial.load(std::memory_order_relaxed);
    // If the audio thread did not take the last program, this thread is its owner again.
    delete target.pending.exchange(loaded.release(), std::memory_order_acq_rel);
}

/// Each later program of the slot has the new owner number. Thus the audio thread sees the release also if it
/// does not take the empty program, because the program of the next track came before the next block.
void Engine::Impl::release(int slot) {
    ++slots[static_cast<std::size_t>(slot)].nextOwner;
    hand(slot, {});
}

// --- audio thread: programs ---

/// Returns false if a program waits because there is no free tail. A place becomes free after a fade at the
/// latest.
bool Engine::Impl::takePending(std::size_t index) noexcept {
    Slot& slot = slots[index];
    if (slot.pending.load(std::memory_order_relaxed) == nullptr)
        return true;
    if (slot.tailCount == kMaxTails)
        return false;
    LoadedProgram* const next = slot.pending.exchange(nullptr, std::memory_order_acquire);
    if (next == nullptr)
        return true;
    Voice& current = slot.current;
    if (std::exchange(slot.owner, next->owner) != next->owner) {
        // The slot lost its track. All its sounds keep the present mix, because the values of the slot are
        // now for the next track.
        const auto keepMix = [&](Voice& voice) {
            if (voice.hasOwnMix)
                return;
            voice.hasOwnMix = true;
            voice.left = slot.left;
            voice.right = slot.right;
        };
        for (Voice& tail : slot.ringing())
            keepMix(tail);
        keepMix(current);
        slot.mixIsNew = true;
    }
    if (current.active() && current.loaded->instrument() == next->instrument()) {
        garbage.add(std::exchange(current.loaded, next));
        current.gain.moveTo(next->gain, mixRampSamples);
        current.hasOwnMix = false;
        return true;
    }
    replaceCurrent(index, next);
    return true;
}

void Engine::Impl::replaceCurrent(std::size_t index, LoadedProgram* next) noexcept {
    Slot& slot = slots[index];
    const Voice old = std::exchange(slot.current, Voice{});
    overload.slot(index).tails.take(overload.slot(index).current);
    if (next->instrument() != nullptr)
        slot.current = startVoice(slot, next);
    else
        garbage.add(next);
    if (old.plays())
        addTail(slot, old);
    else if (old.active())
        garbage.add(old.loaded);
}

/// If the instrument still rings out, it becomes the current one again and continues without a break.
Voice Engine::Impl::startVoice(Slot& slot, LoadedProgram* next) noexcept {
    Voice voice;
    voice.isNew = true;
    voice.gain.jumpTo(next->gain);
    for (int i = 0; i < slot.tailCount; ++i) {
        Voice& tail = slot.tails[static_cast<std::size_t>(i)];
        if (tail.loaded->instrument() != next->instrument())
            continue;
        voice.gain = tail.gain;
        voice.gain.moveTo(next->gain, mixRampSamples);
        voice.stepValues = tail.stepValues;
        voice.isNew = false;
        removeTail(slot, i);
        break;
    }
    voice.loaded = next;
    return voice;
}

void Engine::Impl::addTail(Slot& slot, Voice voice) noexcept {
    voice.releaseNotes();
    voice.tailSamples = 0;
    voice.isNew = false;
    slot.tails[static_cast<std::size_t>(slot.tailCount++)] = voice;

    const auto end = slot.tails.begin() + slot.tailCount;
    const auto rings = [](const Voice& tail) { return !tail.fading; };
    if (std::count_if(slot.tails.begin(), end, rings) > kMaxRingingTails)
        startFade(*std::find_if(slot.tails.begin(), end, rings));
}

void Engine::Impl::removeTail(Slot& slot, int index) noexcept {
    const auto first = slot.tails.begin() + index;
    garbage.add(first->loaded);
    std::move(first + 1, slot.tails.begin() + slot.tailCount, first);
    slot.tails[static_cast<std::size_t>(--slot.tailCount)] = Voice{};
}

/// The first part of a reset. It also makes a place for each program that waits.
void Engine::Impl::dropSound() noexcept {
    for (Slot& slot : slots) {
        removeTails(slot);
        slot.limiter.reset();
        slot.mixIsNew = true;
        slot.peak.store(0.0f, std::memory_order_relaxed);
    }
    limiter.reset();
    mainPeak.store(0.0f, std::memory_order_relaxed);
    timeline.reset(sampleRate);
    overload.restart();
}

/// The second part of a reset, after the new programs: each instrument plays from its start (H3).
void Engine::Impl::startAgain() noexcept {
    for (Slot& slot : slots) {
        removeTails(slot);
        if (!slot.current.active())
            continue;
        slot.current.loaded->instrument()->reset();
        slot.current.gain.jumpTo(slot.current.loaded->gain);
        slot.current.stepValues = {};
        slot.current.silentSamples = 0;
    }
}

void Engine::Impl::releaseNotesAfter(Timeline::Move move) noexcept {
    if (move == Timeline::Move::none)
        return;
    for (Slot& slot : slots) {
        if (!slot.current.plays())
            continue;
        const Pattern& pattern = slot.current.loaded->program.pattern;
        if (move == Timeline::Move::jump || !continuesAfterWrap(pattern, timeline.loopLength()))
            slot.current.releaseNotes();
    }
}

// --- audio thread: controls ---

std::array<MixTarget, kMaxTracks> Engine::Impl::readMix() const noexcept {
    std::array<bool, kMaxTracks> solo{};
    for (std::size_t i = 0; i < slots.size(); ++i)
        solo[i] = slots[i].solo.load(std::memory_order_acquire);
    const bool anySolo = std::find(solo.begin(), solo.end(), true) != solo.end();
    std::array<MixTarget, kMaxTracks> mix;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const Slot& slot = slots[i];
        const bool audible = !slot.mute.load(std::memory_order_acquire) && (!anySolo || solo[i]);
        const float level = audible ? slot.volume.load(std::memory_order_acquire) * kFaderRange : 0.0f;
        const PanGains pan = panGains(slot.pan.load(std::memory_order_acquire));
        mix[i] = {level * pan.left, level * pan.right};
    }
    return mix;
}

void Engine::Impl::moveMix(Slot& slot, const MixTarget& target) const noexcept {
    const bool jumps = std::exchange(slot.mixIsNew, false) || !slot.usesMix();
    const int samples = jumps ? 0 : mixRampSamples;
    slot.left.moveTo(target.left, samples);
    slot.right.moveTo(target.right, samples);
}

void Engine::Impl::updateKnobs(Slot& slot) noexcept {
    Voice& voice = slot.current;
    const bool atStart = std::exchange(voice.isNew, false);
    const auto& change = voice.loaded->program.knobChange;
    for (std::size_t k = 0; k < slot.knobs.size(); ++k) {
        float position = slot.knobs[k].load(std::memory_order_relaxed);
        if (atStart && change && std::abs(position - change->from[k]) <= kKnobRounding)
            position = change->to[k];
        voice.knobs[k] = voice.loaded->ranges[k].at(position);
    }
}

// --- audio thread: sound ---

void Engine::Impl::process(const Transport& transport, const OutputBuffers& outputs,
                           int numSamples) noexcept {
    if (numSamples <= 0)
        return;
    const DenormalGuard guard;
    if (maxBlock == 0) {
        clearOut(outputs.main, 0, numSamples);
        for (const StereoBuffer& output : outputs.slots)
            clearOut(output, 0, numSamples);
        return;
    }
    if (const bool on = protects.load(std::memory_order_relaxed); measures != on) {
        measures = on;
        overload.restart();
    }
    garbage.retry();
    const bool isReset = mustReset.exchange(false, std::memory_order_acquire);
    if (isReset)
        dropSound();

    // The mix comes first. If it has a value for the next track of a slot, the program that released the slot
    // is then also here, and the old sound keeps its own mix.
    const auto mix = readMix();
    for (std::size_t i = 0; i < slots.size(); ++i)
        if (takePending(i))
            moveMix(slots[i], mix[i]);
    if (isReset)
        startAgain();
    for (Slot& slot : slots)
        if (slot.current.plays())
            updateKnobs(slot);
    releaseNotesAfter(timeline.sync(transport));
    playPosition.store(timeline.playing() ? std::max(timeline.position(), 0.0) : -1.0,
                       std::memory_order_relaxed);

    for (int done = 0; done < numSamples;) {
        const Timeline::Segment segment = timeline.next(std::min(numSamples - done, maxBlock));
        if (segment.startsAfterWrap)
            releaseNotesAfter(Timeline::Move::loopWrap);
        renderSegment(segment, outputs, done);
        done += segment.numSamples;
    }
    if (measures)
        stopOverload(numSamples / sampleRate);
}

/// Stops the most expensive slot without a fade: the audio of the host already has breaks. If the old sounds
/// of the slot need more time than its current instrument, only the old sounds stop.
void Engine::Impl::stopOverload(double blockSeconds) noexcept {
    const auto found = overload.endBlock(blockSeconds);
    if (found.slot < 0)
        return;
    Slot& slot = slots[static_cast<std::size_t>(found.slot)];
    removeTails(slot);
    if (!found.isCurrent || !slot.current.plays())
        return;
    slot.current.isStopped = true;
    slot.stoppedSerial.store(slot.current.loaded->serial, std::memory_order_relaxed);
}

void Engine::Impl::renderSegment(const Timeline::Segment& segment, const OutputBuffers& outputs,
                                 int offset) noexcept {
    const int samples = segment.numSamples;
    const StereoBuffer sum = mainBuffer.view();
    clear(sum, samples);
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (!renderSlot(i, segment)) {
            clearOut(outputs.slots[i], offset, samples);
            continue;
        }
        copyOut(outputs.slots[i], offset, slotBuffer.view(), samples);
        addTo(sum, slotBuffer.view(), samples);
    }
    for (float* channel : {sum.left, sum.right})
        for (int i = 0; i < samples; ++i)
            channel[i] *= kMainGain;
    limiter.process(sum.left, sum.right, samples);
    raisePeak(mainPeak, highestMagnitude(sum, samples));
    copyOut(outputs.main, offset, sum, samples);
}

/// Writes the slot after its fader to slotBuffer. Returns false, and writes nothing, if the slot is empty.
bool Engine::Impl::renderSlot(std::size_t index, const Timeline::Segment& segment) noexcept {
    Slot& slot = slots[index];
    if (!slot.sounds())
        return false;
    const int samples = segment.numSamples;
    const StereoBuffer buffer = slotBuffer.view();
    clear(buffer, samples);
    const std::int64_t start = measures ? clock() : 0;
    if (slot.current.plays())
        renderCurrent(slot, segment);
    const std::int64_t middle = measures ? clock() : 0;
    renderTails(slot, false, samples);

    slot.left.apply(buffer.left, samples);
    slot.right.apply(buffer.right, samples);
    slot.left.skip(samples);
    slot.right.skip(samples);
    renderTails(slot, true, samples);
    if (measures) {
        constexpr double kSeconds = 1e-9;
        overload.slot(index).current.add(static_cast<double>(middle - start) * kSeconds);
        overload.slot(index).tails.add(static_cast<double>(clock() - middle) * kSeconds);
    }
    slot.limiter.process(buffer.left, buffer.right, samples);
    raisePeak(slot.peak, highestMagnitude(buffer, samples));
    return true;
}

void Engine::Impl::renderCurrent(Slot& slot, const Timeline::Segment& segment) noexcept {
    LoadedProgram& loaded = *slot.current.loaded;
    loaded.notes.clear();
    loaded.values.clear();
    if (segment.playing) {
        // The song position is the only input, so there is nothing to repair after a jump (H2).
        slot.current.stepValues = stepValuesAt(loaded.program.pattern, segment.notes.fromBeat);
        collectWindow(loaded.program.pattern, timeline.grid(), segment.notes, 0, loaded.notes, loaded.values);
    }
    // Without a silence limit the voice renders in one piece, so the offsets of the events stay correct.
    renderVoice(slot.current, {loaded.notes, loaded.values}, segment.numSamples,
                segment.playing ? VoiceLimits{} : sleepLimits);
}

void Engine::Impl::renderTails(Slot& slot, bool withOwnMix, int numSamples) noexcept {
    for (int i = 0; i < slot.tailCount;) {
        Voice& tail = slot.tails[static_cast<std::size_t>(i)];
        if (tail.hasOwnMix != withOwnMix || renderVoice(tail, {}, numSamples, tailLimits))
            ++i;
        else
            removeTail(slot, i);
    }
}

/// Adds the voice to slotBuffer until a limit. Returns false if the voice is at its end. The voice stops at
/// the exact sample of the limit, so its state does not depend on the block size.
bool Engine::Impl::renderVoice(Voice& voice, const VoiceEvents& events, int numSamples,
                               VoiceLimits limits) noexcept {
    for (int done = 0;;) {
        if (!voice.fading && voice.tailSamples >= limits.tail)
            startFade(voice);
        const std::int64_t untilFade =
            voice.fading ? voice.gain.remaining() : limits.tail - voice.tailSamples;
        const std::int64_t left = std::min(limits.silence - voice.silentSamples, untilFade);
        if (left <= 0)
            return false;
        if (done == numSamples)
            return true;
        const int samples = static_cast<int>(std::min<std::int64_t>(left, numSamples - done));
        renderPart(voice, events, done, samples);
        done += samples;
    }
}

void Engine::Impl::renderPart(Voice& voice, const VoiceEvents& events, int offset, int numSamples) noexcept {
    const StereoBuffer buffer = voiceBuffer.view();
    RenderBlock block;
    block.notes = events.notes;
    block.knobs = voice.knobs;
    block.stepValues = voice.stepValues;
    block.stepValueEvents = events.values;
    block.tempo = timeline.tempo();
    block.left = buffer.left;
    block.right = buffer.right;
    block.numSamples = numSamples;
    voice.loaded->instrument()->render(block);
    if (!events.values.empty())
        voice.stepValues = events.values.back().values;

    for (float* channel : {buffer.left, buffer.right}) {
        removeInvalidSamples(channel, numSamples);
        voice.gain.apply(channel, numSamples);
    }
    voice.gain.skip(numSamples);
    voice.tailSamples += numSamples;

    int loud = numSamples; // number of samples up to the last one above kSilence
    while (loud > 0 && std::abs(buffer.left[loud - 1]) <= kSilence &&
           std::abs(buffer.right[loud - 1]) <= kSilence)
        --loud;
    voice.silentSamples = loud > 0 ? numSamples - loud : voice.silentSamples + numSamples;

    if (voice.hasOwnMix) {
        voice.left.apply(buffer.left, numSamples);
        voice.right.apply(buffer.right, numSamples);
        voice.left.skip(numSamples);
        voice.right.skip(numSamples);
    }
    const StereoBuffer sum = slotBuffer.view();
    addTo({sum.left + offset, sum.right + offset}, buffer, numSamples);
}

// --- public interface ---

Engine::Engine(Clock clock) : impl_(std::make_unique<Impl>(clock)) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize) {
    impl_->prepare(sampleRate, maxBlockSize);
}

int Engine::latencySamples() const noexcept {
    const int highest = *std::max_element(impl_->latency.begin(), impl_->latency.end());
    return highest != kNoProgram ? highest : kLatencyWithoutProgram;
}

void Engine::setProgram(int slot, Program program) {
    if (isSlot(slot))
        impl_->hand(slot, std::move(program));
}

void Engine::clearProgram(int slot) {
    setProgram(slot, Program{});
}

void Engine::releaseSlot(int slot) {
    if (isSlot(slot))
        impl_->release(slot);
}

void Engine::collectGarbage() {
    impl_->garbage.destroyReturned();
}

void Engine::reset() noexcept {
    impl_->mustReset.store(true, std::memory_order_release);
}

void Engine::setOverloadProtection(bool on) noexcept {
    impl_->protects.store(on, std::memory_order_relaxed);
}

/// Compares the instruments, because the audio thread can stop the old one while the new one waits.
bool Engine::stoppedByOverload(int slot) const noexcept {
    if (!isSlot(slot))
        return false;
    const Slot& state = impl_->slots[static_cast<std::size_t>(slot)];
    const auto serial = state.serial.load(std::memory_order_relaxed);
    return serial != 0 && state.stoppedSerial.load(std::memory_order_relaxed) == serial;
}

void Engine::setVolume(int slot, float volume) noexcept {
    if (isSlot(slot))
        storeLimited(impl_->slots[static_cast<std::size_t>(slot)].volume, volume, 0.0f, 1.0f);
}

void Engine::setPan(int slot, float pan) noexcept {
    if (isSlot(slot))
        storeLimited(impl_->slots[static_cast<std::size_t>(slot)].pan, pan, -1.0f, 1.0f);
}

void Engine::setMute(int slot, bool mute) noexcept {
    if (isSlot(slot))
        impl_->slots[static_cast<std::size_t>(slot)].mute.store(mute, std::memory_order_release);
}

void Engine::setSolo(int slot, bool solo) noexcept {
    if (isSlot(slot))
        impl_->slots[static_cast<std::size_t>(slot)].solo.store(solo, std::memory_order_release);
}

void Engine::setKnob(int slot, int knob, float position) noexcept {
    if (isSlot(slot) && knob >= 0 && knob < kKnobCount)
        storeLimited(impl_->slots[static_cast<std::size_t>(slot)].knobs[static_cast<std::size_t>(knob)],
                     position, 0.0f, 1.0f);
}

std::array<float, kKnobCount> Engine::knobPositions(int slot) const noexcept {
    std::array<float, kKnobCount> positions{};
    if (isSlot(slot))
        std::transform(impl_->slots[static_cast<std::size_t>(slot)].knobs.begin(),
                       impl_->slots[static_cast<std::size_t>(slot)].knobs.end(), positions.begin(),
                       [](const auto& knob) { return knob.load(std::memory_order_relaxed); });
    return positions;
}

float Engine::takePeak(int slot) noexcept {
    return isSlot(slot)
               ? impl_->slots[static_cast<std::size_t>(slot)].peak.exchange(0.0f, std::memory_order_relaxed)
               : 0.0f;
}

float Engine::takeMainPeak() noexcept {
    return impl_->mainPeak.exchange(0.0f, std::memory_order_relaxed);
}
double Engine::playPosition() const noexcept {
    return impl_->playPosition.load(std::memory_order_relaxed);
}

void Engine::process(const Transport& transport, const OutputBuffers& outputs, int numSamples) noexcept {
    impl_->process(transport, outputs, numSamples);
}

} // namespace octet
