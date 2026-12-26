#include "CsoundInstrument.h"
#include "LargeStack.h"
#include "Modules.h"
#include "csound.h"
#include "octet/core/Sequencer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace octet::csound {
namespace {

constexpr std::size_t kMemoryMargin = std::size_t{1} << 20;
constexpr double kVoiceInstrument = 1.0;
constexpr double kFxInstrument = 2.0;
constexpr double kReleaseInstrument = 3.0;
constexpr double kStopInstrument = 4.0;
constexpr double kSeedInstrument = 5.0;
constexpr double kFrameSeconds = 0.0001; // a length for instruments that act only at their start
constexpr double kEndless = -1.0;
constexpr double kPortHalfTime = 0.02; // seconds, as in the prototype
// A step value must act at the start of its step, but a jump gives a click in an effect.
constexpr double kStepHalfTime = 0.002;
constexpr double kStepSeconds = 0.02; // then the normal half time applies again
constexpr double kReleaseFadeSeconds = 0.005;
constexpr double kLoudestValidSample = 1.0e6;

/// Very small numbers make filters slow. The state is per thread, so it is set for each call: audio must be
/// equal on all threads (B7).
class FlushSmallNumbers {
public:
    FlushSmallNumbers() : saved_(read()) { write(saved_ | kFlags); }
    ~FlushSmallNumbers() { write(saved_); }
    FlushSmallNumbers(const FlushSmallNumbers&) = delete;
    FlushSmallNumbers& operator=(const FlushSmallNumbers&) = delete;

private:
#if defined(__aarch64__)
    using Register = std::uint64_t;
    static constexpr Register kFlags = Register{1} << 24;
    static Register read() {
        Register value = 0;
        __asm__ volatile("mrs %0, fpcr" : "=r"(value));
        return value;
    }
    static void write(Register value) { __asm__ volatile("msr fpcr, %0" : : "r"(value)); }
#elif defined(__x86_64__) || defined(_M_X64)
    using Register = unsigned int;
    static constexpr Register kFlags = 0x8040;
    static Register read() { return _mm_getcsr(); }
    static void write(Register value) { _mm_setcsr(value); }
#else
    using Register = int;
    static constexpr Register kFlags = 0;
    static Register read() { return 0; }
    static void write(Register) {}
#endif
    Register saved_;
};

double limited(double value, const Knob& knob) {
    return std::clamp(value, std::min(knob.min, knob.max), std::max(knob.min, knob.max));
}

double beatSecondsFor(double tempo) {
    const double safeTempo = std::isfinite(tempo) && tempo > 0.0 ? tempo : 120.0;
    return 60.0 / std::clamp(safeTempo, 10.0, 999.0);
}

/// The part of the distance to the target that a knob moves in one frame.
double smoothingFor(double halfTime, double sampleRate) {
    return 1.0 - std::pow(0.5, kFrameSize / (sampleRate * halfTime));
}

/// The largest number of notes that sound at the same time, with an allowance for releases. The track
/// repeats, so a note can also sound in the next passes. The muted steps count, because the user can switch
/// them on.
int estimatePolyphony(Part part, double beatSeconds) {
    constexpr double kReleaseSeconds = 2.0;
    part.mutedSteps.clear();
    const Pattern pattern = buildPattern(part, part.scale, kLegacyBars);
    const double loop = pattern.loopBeats;
    double active = 0.0; // at the start of a pass, with the notes of the passes before
    std::vector<double> ends;
    ends.reserve(pattern.events.size());
    for (const Pattern::Event& event : pattern.events) {
        const double end = event.beat + event.durationBeats + kReleaseSeconds / beatSeconds;
        const double passes = std::floor(end / loop);
        active += passes;
        ends.push_back(end - passes * loop);
    }
    std::ranges::sort(ends);
    double most = 0.0;
    auto end = ends.begin();
    for (const Pattern::Event& event : pattern.events) {
        for (; end != ends.end() && *end <= event.beat; ++end)
            active -= 1.0;
        active += 1.0;
        most = std::max(most, active);
    }
    return static_cast<int>(std::min(most, 1.0e6));
}

} // namespace

// --- MessageLog ---

void MessageLog::add(const char* format, va_list arguments) {
    // Csound returns zero from a performance with errors. The message is the only sign. For an error of an
    // opcode, the format is "%s" and the first argument has the text.
    const char* text = format;
    if (std::strcmp(format, "%s") == 0) {
        va_list copy;
        va_copy(copy, arguments);
        text = va_arg(copy, const char*);
        va_end(copy);
    }
    if (text != nullptr &&
        (std::strstr(text, "INIT ERROR") != nullptr || std::strstr(text, "PERF ERROR") != nullptr))
        hasRuntimeError_ = true;
    if (!keepsText_ || text_.size() > 16384)
        return;
    std::array<char, 1024> buffer{};
    std::vsnprintf(buffer.data(), buffer.size(), format, arguments);
    text_ += buffer.data();
}

void MessageLog::clear() {
    hasRuntimeError_ = false;
    text_.clear();
}

// --- life cycle ---

CsoundInstrument::CsoundInstrument(const Part& part, double sampleRate, std::size_t memoryLimit)
    : part_(part), sampleRate_(sampleRate), host_(memoryLimit),
      smoothing_(smoothingFor(kPortHalfTime, sampleRate)),
      fastSmoothing_(smoothingFor(kStepHalfTime, sampleRate)),
      fastFrames_(static_cast<int>(std::ceil(kStepSeconds * sampleRate / kFrameSize))),
      releaseFadeFrames_(static_cast<int>(std::ceil(kReleaseFadeSeconds * sampleRate / kFrameSize))) {}

CsoundInstrument::~CsoundInstrument() {
    // After an error exit Csound holds its own lock, and a destroy call would wait for it without end. The
    // instance leaks instead. Its playback memory is in the arena and is free after this destructor.
    if (csound_ == nullptr || isAbandoned_)
        return;
    host_.arena.openReserve();
    csoundDestroy(csound_);
}

std::size_t CsoundInstrument::memoryLimit(double sampleRate) {
    constexpr double kLimit = 64.0 * 1024.0 * 1024.0;
    // The comparison is also false for NaN.
    const double factor = sampleRate > 48000.0 ? std::min(sampleRate / 48000.0, 8.0) : 1.0;
    return static_cast<std::size_t>(kLimit * factor);
}

CsoundInstrument::Created CsoundInstrument::create(const Part& part, double tempo, double sampleRate,
                                                   std::size_t memoryLimit) {
    if (!std::isfinite(sampleRate) || sampleRate < 22050.0 || sampleRate > 384000.0)
        return {nullptr, "The sample rate is not supported."};
    std::unique_ptr<CsoundInstrument> instrument(new CsoundInstrument(part, sampleRate, memoryLimit));
    std::string error = instrument->start(tempo);
    if (!error.empty())
        return {nullptr, std::move(error)};
    return {std::move(instrument), {}};
}

std::string CsoundInstrument::start(double tempo) {
    static const int initialised = csoundInitialize(CSOUNDINIT_NO_SIGNAL_HANDLER | CSOUNDINIT_NO_ATEXIT);
    if (initialised < 0)
        return "Csound cannot start.";
    if (!host_.arena.valid())
        return "There is not enough memory for a new instrument.";
    orchestra_ = makeOrchestra(part_);
    if (!orchestra_.error.empty())
        return orchestra_.error;
    host_.moduleRates = makeModuleRates(sampleRate_);

    if (std::string error = compileOnLargeStack(); !error.empty())
        return error;
    const FlushSmallNumbers flush;
    RenderBlock controls;
    controls.tempo = tempo;
    for (std::size_t i = 0; i < kKnobCount; ++i)
        controls.knobs[i] = part_.knobs[i].value;
    readControls(controls);
    return warmUp();
}

/// The compiler of Csound calls itself for each part of an expression. The stack of a normal thread is too
/// small for long expressions, and an overflow stops the process.
std::string CsoundInstrument::compileOnLargeStack() {
    std::string error;
    runOnLargeStack([this, &error] {
        const FlushSmallNumbers flush;
        error = compile();
    });
    return error;
}

std::string CsoundInstrument::compile() {
    // An empty first entry in the plugin path stops Csound's search for plugins. Without it Csound loads all
    // libraries from the user's plugin folder into the process.
    csound_ = csoundCreate(&host_, ":");
    if (csound_ == nullptr)
        return "Csound cannot start.";
    // The callback has no user pointer. The host data gives the way back to the log.
    host_.log = &log_;
    csoundSetMessageCallback(csound_, [](CSOUND* csound, int, const char* format, va_list arguments) {
        static_cast<Host*>(csoundGetHostData(csound))->log->add(format, arguments);
    });
    char rate[48];
    std::snprintf(rate, sizeof rate, "--sample-rate=%d", static_cast<int>(std::lround(sampleRate_)));
    for (const char* option : {"-n", "-d", "-m0", "-+rtaudio=null", "--ksmps=32", "--nchnls=2", "--0dbfs=1",
                               "--sample-accurate", "--daemon", static_cast<const char*>(rate)})
        if (csoundSetOption(csound_, option) != 0)
            return std::string("Csound does not accept the option ") + option + ".";
    if (!registerHostOpcodes(csound_))
        return "Csound does not accept the opcodes of the host.";

    const bool compiled = csoundCompileOrc(csound_, orchestra_.text.c_str(), 0) == 0;
    if (!compiled || csoundStart(csound_) != 0 || log_.hasRuntimeError()) {
        const std::string details = describeErrors(log_.text(), orchestra_);
        return "The code does not compile: " + (details.empty() ? "Csound gives no reason." : details);
    }
    installHostFunctions(csound_);
    return {};
}

/// Makes the voices that the playback needs, so that notes do not need new memory. Then restarts everything,
/// so that each load of a part gives the same audio. A part without notes also gets voices, because the user
/// can add notes while the instrument plays.
std::string CsoundInstrument::warmUp() {
    const std::vector<Note> notes = part_.notes.empty() ? std::vector<Note>(1) : part_.notes;
    const auto addVoice = [&](int index) {
        const Note& note = notes[static_cast<std::size_t>(index) % notes.size()];
        addEvent({kVoiceInstrument, 0, static_cast<double>(note.pitch), note.velocity,
                  note.duration * host_.beatSeconds});
    };
    addEvent({kFxInstrument, 0, 0.0, 0.0, kEndless});
    runFrame();
    const std::size_t withoutVoices = host_.arena.used();
    addVoice(0);
    runFrame();
    const int voices = countWarmUpVoices(host_.arena.used() - withoutVoices);
    resetSound();
    for (int i = 0; i < voices; ++i)
        addVoice(i);
    constexpr int kWarmUpFrames = 4;
    for (int i = 0; i < kWarmUpFrames && !failed(); ++i)
        runFrame();
    resetSound();
    if (failed())
        return failureText();
    host_.arena.touchAhead(kMemoryMargin);
    log_.setKeepsText(false);
    log_.clear();
    return {};
}

/// The number of voices is only an estimate, and it is large for a dense retrig. It must not decide if a part
/// with large voices loads. For this reason, the voices of the estimate use a part of the memory at most. A
/// note that needs one more voice then takes it from the rest during the playback.
int CsoundInstrument::countWarmUpVoices(std::size_t bytesPerVoice) const {
    constexpr int kFewestVoices = 16;
    const int wanted = 2 * estimatePolyphony(part_, host_.beatSeconds) + 8;
    const std::size_t limit = host_.arena.capacity() / 4 * 3;
    const std::size_t left = limit - std::min(limit, host_.arena.used());
    const std::size_t possible = 1 + left / std::max<std::size_t>(bytesPerVoice, 1);
    const int highest = static_cast<int>(std::min<std::size_t>(possible, kMaxVoices));
    return std::clamp(wanted, kFewestVoices, std::max(kFewestVoices, highest));
}

void CsoundInstrument::resetSound() {
    // First, because the new effect reads the bus and an old invalid value would stop the instrument.
    host_.busLeft.fill(0.0);
    host_.busRight.fill(0.0);
    fadeFramesLeft_ = 0;
    fadeLeft_ = fadeRight_ = 0.0;
    addEvent({kStopInstrument, 0, 0.0, 0.0, kFrameSeconds});
    runFrame();
    addEvent({kSeedInstrument, 0, 0.0, 0.0, kFrameSeconds});
    runFrame();
    addEvent({kFxInstrument, 0, 0.0, 0.0, kEndless});
    snapKnobs_ = true;
    fastFramesLeft_.fill(0);
    readyLeft_.fill(0.0F);
    readyRight_.fill(0.0F);
}

std::string CsoundInstrument::failureText() const {
    if (hasInvalidOutput_)
        return "the instrument produced invalid or runaway sample values (unstable filter or feedback)";
    const std::string text = describeErrors(log_.text(), orchestra_);
    return text.empty() ? "the instrument stopped: it needs too much memory or it has a fatal error" : text;
}

// --- playback ---

void CsoundInstrument::render(const RenderBlock& block) noexcept {
    if (failed()) {
        std::fill_n(block.left, block.numSamples, 0.0F);
        std::fill_n(block.right, block.numSamples, 0.0F);
        return;
    }
    const FlushSmallNumbers flush;
    if (block.numSamples > 0)
        stepValues_ = block.stepValues;
    for (int position = 0; position < block.numSamples;) {
        if (framePosition_ == 0)
            readControls(block);
        const int count = std::min(block.numSamples - position, kFrameSize - framePosition_);
        collectStepValues(block, position, count);
        collectNotes(block, position, count);
        std::copy_n(readyLeft_.begin() + framePosition_, count, block.left + position);
        std::copy_n(readyRight_.begin() + framePosition_, count, block.right + position);
        position += count;
        framePosition_ += count;
        if (framePosition_ == kFrameSize) {
            framePosition_ = 0;
            runFrame();
        }
    }
}

/// Csound stops a note at once if its code has no release, for example most drums and plucked strings. A short
/// fade from the last sample of these notes then replaces the click.
void CsoundInstrument::releaseNotes() noexcept {
    // The notes that wait for the end of this frame did not start, so they go away. The effect continues.
    int kept = 0;
    for (int i = 0; i < eventCount_; ++i)
        if (events_[static_cast<std::size_t>(i)].instrument == kFxInstrument)
            events_[static_cast<std::size_t>(kept++)] = events_[static_cast<std::size_t>(i)];
    eventCount_ = kept;
    addEvent({kReleaseInstrument, 0, 0.0, 0.0, kFrameSeconds});
    fadeLeft_ += std::exchange(host_.cutLeft, 0.0);
    fadeRight_ += std::exchange(host_.cutRight, 0.0);
    fadeFramesLeft_ = releaseFadeFrames_;
}

void CsoundInstrument::reset() noexcept {
    if (isAbandoned_)
        return;
    eventCount_ = 0;
    framePosition_ = 0;
    hasInvalidOutput_ = false;
    log_.clear();
    failed_.store(false, std::memory_order_relaxed);
    stepValues_ = {};
    const FlushSmallNumbers flush;
    resetSound();
}

void CsoundInstrument::readControls(const RenderBlock& block) {
    for (std::size_t i = 0; i < kKnobCount; ++i) {
        const Knob& knob = part_.knobs[i];
        const double value = std::isfinite(block.knobs[i]) ? block.knobs[i] : knob.def;
        normalKnobs_[i] = limited(value, knob);
    }
    host_.beatSeconds = beatSecondsFor(block.tempo);
}

void CsoundInstrument::collectStepValues(const RenderBlock& block, int blockStart, int count) {
    for (const StepValueEvent& event : block.stepValueEvents) {
        const int sample = std::clamp(event.sampleOffset, 0, block.numSamples - 1);
        if (sample >= blockStart && sample < blockStart + count)
            stepValues_ = event.values;
    }
}

/// The step values at the end of the frame act on the complete frame. The notes that start in the frame read
/// the targets, so they get the exact values of their step.
void CsoundInstrument::updateTargets() {
    for (std::size_t i = 0; i < kKnobCount; ++i) {
        const bool isUsable = stepValues_.has(i) && std::isfinite(stepValues_.value[i]);
        host_.knobTargets[i] = isUsable ? limited(stepValues_.value[i], part_.knobs[i]) : normalKnobs_[i];
        if (stepValues_.has(i) != usedStepValues_.has(i) ||
            stepValues_.value[i] != usedStepValues_.value[i])
            fastFramesLeft_[i] = fastFrames_;
    }
    usedStepValues_ = stepValues_;
}

/// The same curve as the opcode port. The effect and the notes that sound use these values.
void CsoundInstrument::smoothKnobs() {
    constexpr double kSettled = 1.0e-6;
    for (std::size_t i = 0; i < kKnobCount; ++i) {
        const double distance = host_.knobTargets[i] - host_.knobs[i];
        if (snapKnobs_ || std::abs(distance) <= kSettled * std::abs(host_.knobTargets[i])) {
            host_.knobs[i] = host_.knobTargets[i];
            host_.knobRests[i] = 0.0;
        } else {
            const double part = fastFramesLeft_[i] > 0 ? fastSmoothing_ : smoothing_;
            host_.knobs[i] += part * distance;
            host_.knobRests[i] = 1.0 - part;
        }
        fastFramesLeft_[i] = std::max(0, fastFramesLeft_[i] - 1);
    }
    snapKnobs_ = false;
}

void CsoundInstrument::collectNotes(const RenderBlock& block, int blockStart, int count) {
    for (const NoteEvent& note : block.notes) {
        const int sample = std::clamp(note.sampleOffset, 0, block.numSamples - 1);
        if (sample < blockStart || sample >= blockStart + count)
            continue;
        addEvent({kVoiceInstrument, framePosition_ + sample - blockStart, static_cast<double>(note.pitch),
                  static_cast<double>(note.velocity), note.durationSeconds});
    }
}

/// Keeps the events in time order. Events that do not fit are lost: more notes than voices start in one
/// frame.
void CsoundInstrument::addEvent(const FrameEvent& event) {
    if (eventCount_ == kMaxEventsPerFrame)
        return;
    auto* end = events_.data() + eventCount_;
    const auto isEarlier = [](const FrameEvent& a, const FrameEvent& b) { return a.offset < b.offset; };
    auto* place = std::upper_bound(events_.data(), end, event, isEarlier);
    std::move_backward(place, end, end + 1);
    *place = event;
    ++eventCount_;
}

void CsoundInstrument::addFade() {
    if (fadeFramesLeft_ == 0)
        return;
    const double samplesLeft = fadeFramesLeft_ * kFrameSize;
    const double stepLeft = fadeLeft_ / samplesLeft;
    const double stepRight = fadeRight_ / samplesLeft;
    for (std::size_t i = 0; i < kFrameSize; ++i) {
        host_.busLeft[i] += fadeLeft_ -= stepLeft;
        host_.busRight[i] += fadeRight_ -= stepRight;
    }
    if (--fadeFramesLeft_ == 0)
        fadeLeft_ = fadeRight_ = 0.0; // without the rounding errors
}

void CsoundInstrument::runFrame() {
    if (failed())
        return;
    updateTargets();
    smoothKnobs();
    host_.cutLeft = host_.cutRight = 0.0;
    addFade();
    const bool performed = performFrame();
    eventCount_ = 0;
    if (!performed || log_.hasRuntimeError()) {
        fail();
        return;
    }
    finishFrame();
}

/// Returns false if Csound stopped. A jump from Csound can end this function, so it has no objects with
/// destructors.
bool CsoundInstrument::performFrame() {
    if (OCTET_SET_EXIT_TARGET(host_.exitTarget) != 0) {
        host_.exitTargetIsSet = false;
        isAbandoned_ = true;
        return false;
    }
    host_.exitTargetIsSet = true;
    for (int i = 0; i < eventCount_; ++i)
        sendEvent(events_[static_cast<std::size_t>(i)]);
    // Without an effect instance nothing writes the output. The last frame must then not sound again.
    host_.outLeft.fill(0.0);
    host_.outRight.fill(0.0);
    const bool performed = csoundPerformKsmps(csound_) == 0;
    host_.exitTargetIsSet = false;
    return performed;
}

void CsoundInstrument::sendEvent(const FrameEvent& event) {
    // Csound cuts times down to whole samples. The small additions keep rounding errors away from the limit.
    const double start = (event.offset + 0.1) / sampleRate_;
    double duration = event.duration;
    if (event.instrument == kVoiceInstrument) {
        const double seconds = std::isfinite(duration)
                                   ? std::clamp(duration, minNoteSeconds(sampleRate_), kMaxNoteSeconds)
                                   : 0.1;
        duration = (std::floor(seconds * sampleRate_ + 1.0e-6) + 0.01) / sampleRate_;
    }
    const std::array<double, 5> fields = {event.instrument, start, duration, event.pitch, event.velocity};
    csoundEvent(csound_, CS_INSTR_EVENT, fields.data(), static_cast<int>(fields.size()), 0);
}

void CsoundInstrument::finishFrame() {
    for (std::size_t i = 0; i < kFrameSize; ++i) {
        const double left = host_.outLeft[i];
        const double right = host_.outRight[i];
        // The comparison is also false for NaN.
        if (!(std::abs(left) <= kLoudestValidSample && std::abs(right) <= kLoudestValidSample)) {
            hasInvalidOutput_ = true;
            fail();
            return;
        }
        readyLeft_[i] = static_cast<float>(left);
        readyRight_[i] = static_cast<float>(right);
    }
}

void CsoundInstrument::fail() {
    readyLeft_.fill(0.0F);
    readyRight_.fill(0.0F);
    failed_.store(true, std::memory_order_relaxed);
}

} // namespace octet::csound
