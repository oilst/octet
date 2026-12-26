// The backend contract (requirements B1 to B10): describe, check, load, play, unload.
//
// A backend turns generated code plus note events into audio for one track. The core owns the sequencer, the
// knob values, the mix and the session. The core never assumes that tracks share an engine instance (S7).
#pragma once
#include "octet/core/Model.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace octet {

struct BackendCapabilities {
    bool pitched = false;
    bool drums = false;
    bool samples = false;
    bool granular = false;
    bool effectTails = false;
};

struct BackendInfo {  // B1
    std::string id;   // stable, saved in sessions
    std::string name; // shown in the dropdown
    std::string version;
    BackendCapabilities capabilities;
};

/// A note for the audio thread. The length is in seconds at the tempo of the block that starts the note.
struct NoteEvent {
    int sampleOffset = 0; // from the start of the block
    int pitch = 60;
    float velocity = 0.8f;
    double durationSeconds = 0.1;
};

/// The values that a step gives to some knobs. They replace the normal values while they act.
struct StepValues {
    std::array<double, kKnobCount> value{}; // native units; 0 for a knob without a value
    std::uint16_t mask = 0;                 // bit i: knob i has a value
    static_assert(kKnobCount <= 16);
    bool operator==(const StepValues&) const = default;

    bool has(std::size_t knob) const noexcept { return ((mask >> knob) & 1U) != 0; }
};

/// From this sample on, `values` replaces the step values before it.
struct StepValueEvent {
    int sampleOffset = 0; // from the start of the block
    StepValues values;
    bool operator==(const StepValueEvent&) const = default;
};

struct RenderBlock {
    std::span<const NoteEvent> notes;       // ascending by sampleOffset
    std::array<double, kKnobCount> knobs{}; // the normal values: native units, not smoothed
    /// At the start of the block, before its events. A note gets the exact step values of its sample, without
    /// smoothing.
    StepValues stepValues;
    std::span<const StepValueEvent> stepValueEvents; // ascending; each acts before the notes of its sample
    double tempo = 120.0;
    float* left = nullptr; // the instrument overwrites both buffers
    float* right = nullptr;
    int numSamples = 0;
};

/// One loaded version of one track (B5, B6, B8). The destructor unloads it and never runs on the audio
/// thread.
class Instrument {
public:
    virtual ~Instrument() = default;

    // Audio thread only. Real-time safe: no allocation, lock, file, or system call.
    /// Writes numSamples frames. The output must not depend on how the host divides time into blocks.
    virtual void render(const RenderBlock&) noexcept = 0;
    /// Moves all sounding notes to their release. A note without a release fades out in some milliseconds, so that
    /// there is no click. Effects continue.
    virtual void releaseNotes() noexcept = 0;
    /// Stops all sound and goes back to the state directly after load(). After it, the output is equal to the
    /// output of a new instrument for the same events (H3). It can come between any two render() calls.
    virtual void reset() noexcept = 0;

    // Any thread, constant.
    /// Constant delay in samples between a note event and its first output sample.
    virtual int latencySamples() const noexcept = 0;
    /// True after a runtime error. The instrument then gives silence.
    virtual bool failed() const noexcept = 0;
};

struct PlaybackSettings {
    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    /// load() then also measures the processor load on its worker thread and writes LoadResult::cpuLoad and
    /// LoadResult::peakLoad. Use it for parts that did not pass check() on this computer in this session, for
    /// example from a file.
    bool measureLoad = false;
};

struct CheckRequest {
    const Part& part;
    double tempo = 120.0;
    double sampleRate = 48000.0;
    const std::atomic<bool>* cancelled = nullptr; // optional
};

/// What a knob does to the sound (K7).
enum class KnobEffect {
    audible,
    hiddenByLock, // it is audible only if a locked knob has a different value
    silent
};

struct CheckResult { // B4
    bool ok = false;
    std::string error; // for the user and for the repair round
    double rms = 0.0;  // of the raw output, before gain
    double peak = 0.0;
    double gain = 1.0;                               // proposed Part::gain (G8)
    double cpuLoad = 0.0;                            // render time divided by audio time
    std::array<KnobEffect, kKnobCount> knobEffects{}; // if ok, for each knob of the part
};

struct LoadResult {
    std::unique_ptr<Instrument> instrument;
    std::string error; // set if instrument is null
    /// Processor time divided by audio time; 0 if it was not measured. load() does not reject a slow part,
    /// the controller decides.
    double cpuLoad = 0.0;
    /// The same for the short moments with the most work: several blocks of 512 samples need this load or
    /// more. A value above 1 means that the audio has a break again and again. 0 if it was not measured.
    double peakLoad = 0.0;
};

/// A module of open source code that the code of a track uses (F12).
struct SoundModule {
    std::string word;   // in the code of the track
    std::string name;   // of the original
    std::string author; // of the original
    std::string role;   // what it does, in some words
    bool operator==(const SoundModule&) const = default;
};

class Backend {
public:
    virtual ~Backend() = default;
    virtual BackendInfo info() const = 0;
    /// Empty if the backend can run. If not, the reason (B10).
    virtual std::string unavailableReason() const = 0;
    /// Text that teaches the model the language of this backend (B2).
    virtual std::string referenceText() const = 0;
    /// At least four parts with their prompts (B3).
    virtual std::vector<TrackVersion> examples() const = 0;
    /// The same code without its comments. Nobody examined the comments of a pasted part for names of
    /// artists, so they must not go to a model (G2). The code can have errors. The function never throws.
    virtual TrackCode withoutComments(const TrackCode&) const = 0;
    /// One sentence for the model of a different track if a note of this code plays more than its own pitch,
    /// for example a complete chord (F8). Else an empty text. The function never throws.
    virtual std::string harmonyNote(const TrackCode&) const { return {}; }
    /// The modules in the order of the code, each one a single time (F12). The user and the model of an
    /// explanation see the names of the originals. The function never throws.
    virtual std::vector<SoundModule> modules(const TrackCode&) const { return {}; }

    // Worker threads only. Both functions can run at the same time as each other and as playback.
    virtual CheckResult check(const CheckRequest&) = 0;
    /// Prepares a part for playback, including all allocation that playback needs.
    /// The same part and settings always give the same audio (B7, H3).
    virtual LoadResult load(const Part&, double tempo, const PlaybackSettings&) = 0;
};

/// The installed backends. To add a backend, add one module and one add() call (S6).
class BackendRegistry {
public:
    void add(std::unique_ptr<Backend>);
    Backend* find(std::string_view id) const; // null if it is not installed (S5)
    std::vector<Backend*> all() const;

private:
    std::vector<std::unique_ptr<Backend>> backends_;
};

} // namespace octet
