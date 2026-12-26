// The session data: what is saved, and what the interface shows. No audio and no thread code.
#pragma once
#include "octet/core/Scale.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

inline constexpr int kMaxTracks = 16;
inline constexpr int kKnobCount = 16;   // the most knobs of a part
inline constexpr int kKnobsPerPage = 4; // on a knob page (F7), and in the interface
inline constexpr int kOldKnobCount = 4; // a part from before F7 has one page
inline constexpr int kStepsPerBar = 16;
inline constexpr int kBeatsPerBar = 4;
inline constexpr int kMaxVersions = 10; // for each backend of a track (G9, S3)
inline constexpr double kMinTempo = 60.0;
inline constexpr double kMaxTempo = 180.0;
/// The global length, and the pages of a track.
inline constexpr std::array<int, 4> kBarChoices{1, 2, 3, 4};
inline constexpr int kLegacyBars = 8; // only from a session of the format version 1
inline constexpr int kMaxSteps = kBarChoices.back() * kStepsPerBar;
inline constexpr int kMaxStoredSteps = kLegacyBars * kStepsPerBar; // a part has no notes after them
inline constexpr std::size_t kMaxNotes = 400; // of a part, with the notes after its end
/// Limits of a note.
inline constexpr double kMinNoteBeats = 0.02;
inline constexpr double kMaxNoteBeats = 32.0;
inline constexpr double kMinVelocity = 0.05;
/// Limits of StepCondition.
inline constexpr int kMaxPercent = 99;
inline constexpr int kMinRatioCycles = 2;
inline constexpr int kMaxRatioCycles = 8;
/// Limits of Part::gain. The check accepts a peak up to 1e6, and 0.85 / 1e6 is the gain that it needs (G8).
inline constexpr double kMinPartGain = 0.85e-6;
inline constexpr double kMaxPartGain = 32.0;

struct Note {
    double start = 0.0;     // beats from the start of the part
    double duration = 0.25; // beats
    int pitch = 60;         // MIDI note, or a General MIDI drum number
    double velocity = 0.8;  // 0..1
    bool operator==(const Note&) const = default;
};

/// A sound knob: the definition from the model and the value from the user (K1 to K6).
struct Knob {
    std::string label;
    double min = 0.0;
    double max = 1.0;
    double def = 0.5;    // starting value: the sound as generated (K3)
    double value = 0.5;  // current value
    std::string unit;    // "Hz", "s", "%", "x" or empty
    bool locked = false; // K4
    bool operator==(const Knob&) const = default;

    /// Hz and s knobs with min > 0 and max / min >= 8 use a logarithmic travel.
    bool isLogarithmic() const;
    double toNormalised(double nativeValue) const; // limited to 0..1
    double fromNormalised(double position) const;  // limited to min..max
    /// True if the label, the unit and the range are equal, so that a step value of one knob fits the other.
    bool hasSameMeaning(const Knob&) const;
    /// For example "520 Hz", "1.2 kHz", "160 ms", "45 %".
    std::string displayValue() const;
};

/// The four knob pages of a new sound (F7). The place of a knob gives its page.
enum class KnobPage { texture, shape, effects, filter };
inline constexpr std::array kKnobPages{KnobPage::texture, KnobPage::shape, KnobPage::effects,
                                       KnobPage::filter};
/// "Texture", "Shape", "Effects" or "Filter".
std::string_view name(KnobPage);
/// Of a knob from 0 to kKnobCount - 1.
KnobPage pageOfKnob(int knob) noexcept;
/// The place of a knob in the texts for the user: "Filter 3", or "Knob 3" in a sound without knob pages.
std::string displayPlace(std::size_t knob, bool hasPages);

/// The knobs of a part: 4 in a sound from before F7, 16 in a new one. The memory is always for 16 knobs, so
/// an index below 16 is safe on each thread. A place without a knob has the default values.
class KnobList {
public:
    KnobList() = default;                  // 4 knobs
    explicit KnobList(int size);           // a size that is not 4 or 16 becomes the next larger one
    KnobList(std::initializer_list<Knob>); // the same for the number of the entries

    std::size_t size() const noexcept { return size_; }
    bool hasPages() const noexcept { return size_ == kKnobCount; }
    Knob& operator[](std::size_t index) noexcept { return knobs_[index]; }
    const Knob& operator[](std::size_t index) const noexcept { return knobs_[index]; }
    Knob* begin() noexcept { return knobs_.data(); }
    Knob* end() noexcept { return knobs_.data() + size_; }
    const Knob* begin() const noexcept { return knobs_.data(); }
    const Knob* end() const noexcept { return knobs_.data() + size_; }
    bool operator==(const KnobList&) const;

private:
    std::array<Knob, kKnobCount> knobs_;
    std::size_t size_ = kOldKnobCount;
};

/// One named piece of generated code. Csound uses "voice" and "fx".
struct CodeSection {
    std::string name;
    std::string text;
    bool operator==(const CodeSection&) const = default;
};
using TrackCode = std::vector<CodeSection>;
/// Text of the section, or an empty string.
const std::string& codeSection(const TrackCode&, std::string_view name);

/// The time between two hits of a retrig, as a note value. "t" is a triplet.
enum class RetrigRate { r8, r8t, r16, r16t, r32, r32t, r64, r64t };
inline constexpr std::array<RetrigRate, 8> kRetrigRates{RetrigRate::r8,  RetrigRate::r8t, RetrigRate::r16,
                                                        RetrigRate::r16t, RetrigRate::r32, RetrigRate::r32t,
                                                        RetrigRate::r64, RetrigRate::r64t};
/// For example "1/32T". The interface and the files use this text.
std::string_view name(RetrigRate);
/// The time between two hits, in steps.
double intervalSteps(RetrigRate);

/// Repeats the notes of a step.
struct Retrig {
    RetrigRate rate = RetrigRate::r32;
    int length = 1;    // 1..kMaxSteps steps
    double fade = 0.0; // -1..1: below 0 the velocity fades out, above 0 it fades in
    bool operator==(const Retrig&) const = default;
};

/// The number of hits for each note, also after the end of the track.
int countHits(const Retrig&);

/// Decides in each cycle of the track if a step plays. The numbers that `kind` does not use keep their
/// defaults, because the files do not have them.
struct StepCondition {
    enum class Kind { probability, ratio, first };
    Kind kind = Kind::probability;
    int percent = 50; // probability: 1..99
    int a = 1;        // ratio (A:B): 1..b
    int b = 2;        // ratio: 2..8
    bool inverted = false;
    bool operator==(const StepCondition&) const = default;
};

/// The settings of one step. They act on all notes of the step.
struct StepSettings {
    int step = 0;       // from the start of the part, below kMaxStoredSteps
    double shift = 0.0; // -0.5..0.5 steps. The notes keep their start
    std::optional<Retrig> retrig;
    std::optional<StepCondition> condition;
    /// The step values, in the unit of the knob. A place without a knob has no value.
    std::array<std::optional<double>, kKnobCount> values;
    bool operator==(const StepSettings&) const = default;

    bool hasValue() const;
    /// True if the step has no setting. Such an entry must not be in Part::stepSettings.
    bool isEmpty() const { return shift == 0.0 && !retrig && !condition && !hasValue(); }
};

/// The settings of the step, or null. The list must be ascending by step.
const StepSettings* findSettings(const std::vector<StepSettings>&, int step);

/// Notes with all that gives them a meaning.
struct NoteSet {
    std::vector<Note> notes;
    Scale scale;
    int bars = 4;
    int steps = 64;
    bool operator==(const NoteSet&) const = default;
};

/// One generated part: everything needed to play it.
struct Part {
    std::string title;
    bool pitched = true; // the kind of the notes: musical pitches (T5), or drums
    /// F3: the sound is for the other kind of notes, because a preset brought only one of the two.
    bool mixed = false;
    TrackCode code;
    std::vector<Note> notes; // ascending by start; also the notes after the end, which do not play
    KnobList knobs;
    int bars = 4;                // the pages of 16 steps: 1 to 4, or 8 in an old session
    int steps = 64;              // the track length: the part repeats after them; 1 to bars * kStepsPerBar
    Scale scale;                 // the scale in which the notes were written
    std::vector<int> mutedSteps; // T8: sixteenth steps from the start of the part, ascending, unique
    std::vector<StepSettings> stepSettings; // ascending by step, unique; only the steps that have a setting
    double gain = 1.0;           // from the level measurement of the check (G8)
    bool operator==(const Part&) const = default;

    bool isSoundPitched() const { return pitched != mixed; }
    double lengthInBeats() const { return static_cast<double>(steps) * kBeatsPerBar / kStepsPerBar; }
};

/// The steps that a track plays before it repeats (T6). A shorter session does not change the part, so the
/// hidden steps come back later.
int playedSteps(const Part&, int sessionBars);
/// The step that shows the note, also after the end of the part. -1 for a start that is not usable.
int stepOf(const Part&, const Note&);
/// The same for notes that are not in a part. `bars` is the number of pages.
int stepOf(int bars, const Note&);
/// The number of notes before the end of the track, also on muted steps.
int countNotes(const Part&);
/// Puts a different knob at this position. The step values of the old knob go away, except if the label, the
/// unit and the range are the same. Does nothing for a place that the part does not have.
void replaceKnob(Part&, std::size_t index, const Knob&);
/// "1 bar" or "4 bars" for full bars, or else the number of steps, for example "12 steps".
std::string displayLength(int steps);

enum class VersionOrigin { example, imported, preset, generated, repaired };
std::string_view name(VersionOrigin);

/// The text of a model that tells how a version is made (F12). It is plain text in English.
struct Explanation {
    std::string soundDesign;
    std::string composition;
    std::string model;       // that wrote it
    bool isOutdated = false; // the user changed a knob, a note or a step of the version after the request
    bool operator==(const Explanation&) const = default;
};

struct TrackVersion {
    int number = 1;
    std::string prompt;
    std::string backendId;
    std::string provider; // empty for examples and pasted parts (M6). A preset can have one
    std::string model;
    VersionOrigin origin = VersionOrigin::example;
    Part part;
    /// The notes from before the first change of a note by the user, or empty if there was no change.
    std::optional<NoteSet> modelNotes;
    /// F4: the prompt of the sound from which the adaptations started. No value: this version is not adapted.
    /// Empty: that sound had no prompt that can go to a model (G2).
    std::optional<std::string> adaptedFrom;
    std::optional<Explanation> explanation; // F12: only of this version, so a new version has none
    bool operator==(const TrackVersion&) const = default;
};

/// False if nobody looked for names of artists in the title and the prompt of this version. These texts must
/// then not go to a model (G2).
bool hasExaminedText(const TrackVersion&);

struct Track {
    std::uint64_t id = 0; // unique in the session, never used again
    int slot = 0;         // 0..15: the host output and parameters. It does not change on reorder (T2)
    std::string prompt;   // the text in the prompt field
    double volume = 0.8;  // 0..1
    double pan = 0.0;     // -1..1
    bool mute = false;
    bool solo = false;
    bool matchHarmony = true; // a request for this track has the notes of the other tracks (F2)
    /// F4: the model changes the current version. No value: no choice of the user and no first sound.
    std::optional<bool> adapt;
    bool keepComposition = false; // F4: such a change keeps the notes
    std::vector<TrackVersion> versions; // ascending by number, at most kMaxVersions for each backend
    int currentVersion = -1;            // index in versions, or -1 if the track shows no version
    /// Backend id to the version number that the track showed with that backend, or -1 for none (S4).
    std::map<std::string, int> shownVersions;
    bool operator==(const Track&) const = default;

    const TrackVersion* current() const;
    TrackVersion* current();
};

struct Session {
    double tempo = 120.0;
    Scale scale;
    int bars = 4; // the global length, the maximum for each track: 1 to 4, or 8 in an old session
    std::string backendId = "csound";
    std::vector<Track> tracks; // display order
    std::uint64_t nextTrackId = 1;
    bool operator==(const Session&) const = default;

    Track* find(std::uint64_t id);
    const Track* find(std::uint64_t id) const;
    /// Lowest slot without a track, or -1.
    int freeSlot() const;
};

/// True if the user can hear the track: the rule of the mixer in the engine (Engine::Impl::readMix) for mute,
/// solo and the volume 0. The solo of an empty track counts also.
bool isAudible(const Session&, const Track&);

/// True if the model can change the current version (F4): it belongs to the backend of the session.
bool canAdapt(const Session&, const Track&);
/// True if the button of the track adapts the current version. If not, the model writes a new sound.
bool isAdaptOn(const Session&, const Track&);

/// The length of a part without its own length, for example a new part of a model: the global length, but not
/// the 8 bars of an old session.
int newPartBars(const Session&);

/// A session with one empty track (T1).
Session makeNewSession(std::string backendId);

} // namespace octet
