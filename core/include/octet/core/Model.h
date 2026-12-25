// The session data: what is saved, and what the interface shows. No audio and no thread code.
#pragma once
#include "octet/core/Scale.h"
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace octet {

inline constexpr int kMaxTracks = 16;
inline constexpr int kKnobCount = 4;
inline constexpr int kStepsPerBar = 16;
inline constexpr int kBeatsPerBar = 4;
inline constexpr int kMaxVersions = 10; // for each backend of a track (G9, S3)
inline constexpr double kMinTempo = 60.0;
inline constexpr double kMaxTempo = 180.0;
inline constexpr std::array<int, 4> kBarChoices{1, 2, 4, 8};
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
    /// For example "520 Hz", "1.2 kHz", "160 ms", "45 %".
    std::string displayValue() const;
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

/// One generated part: everything needed to play it.
struct Part {
    std::string title;
    bool pitched = true;
    TrackCode code;
    std::vector<Note> notes; // ascending by start
    std::array<Knob, kKnobCount> knobs;
    int bars = 4;
    Scale scale;                 // the scale in which the notes were written
    std::vector<int> mutedSteps; // T8: sixteenth steps from the start of the part, ascending, unique
    double gain = 1.0;           // from the level measurement of the check (G8)
    bool operator==(const Part&) const = default;

    double lengthInBeats() const { return static_cast<double>(bars * kBeatsPerBar); }
};

enum class VersionOrigin { example, imported, generated, repaired };
std::string_view name(VersionOrigin);

struct TrackVersion {
    int number = 1;
    std::string prompt;
    std::string backendId;
    std::string provider; // empty for examples and imported parts (M6)
    std::string model;
    VersionOrigin origin = VersionOrigin::example;
    Part part;
    bool operator==(const TrackVersion&) const = default;
};

struct Track {
    std::uint64_t id = 0; // unique in the session, never used again
    int slot = 0;         // 0..15: the host output and parameters. It does not change on reorder (T2)
    std::string prompt;   // the text in the prompt field
    double volume = 0.8;  // 0..1
    double pan = 0.0;     // -1..1
    bool mute = false;
    bool solo = false;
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
    int bars = 4;
    std::string backendId = "csound";
    std::vector<Track> tracks; // display order
    std::uint64_t nextTrackId = 1;
    bool operator==(const Session&) const = default;

    Track* find(std::uint64_t id);
    const Track* find(std::uint64_t id) const;
    /// Lowest slot without a track, or -1.
    int freeSlot() const;
};

/// A session with one empty track (T1).
Session makeNewSession(std::string backendId);

} // namespace octet
