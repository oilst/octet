// A preset: the sound, the notes, or both of a track, as the text of a file (F3). Pure functions without file
// access. The specification is docs/specs/F3-presets.md.
#pragma once
#include "octet/core/Model.h"
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

/// The sound of a version.
struct Patch {
    std::string title;
    std::string backendId;
    std::string provider; // the writer of the sound (M6), or empty for an example and a pasted part
    std::string model;
    std::string prompt;
    bool pitched = true; // the kind of the sound. It selects the test pattern and the messages
    TrackCode code;
    std::array<Knob, kKnobCount> knobs; // never locked: a lock belongs to the track
    bool operator==(const Patch&) const = default;
};

/// The notes of a version with everything that belongs to them.
struct Composition {
    bool pitched = true;
    Scale scale;
    int bars = 4;
    int steps = 64;
    std::vector<Note> notes; // also the notes after the end
    std::vector<int> mutedSteps;
    std::vector<StepSettings> stepSettings; // step values only in a preset that also has a patch
    bool operator==(const Composition&) const = default;
};

/// At least one half must exist.
struct Preset {
    std::optional<Patch> patch;
    std::optional<Composition> composition;
    bool operator==(const Preset&) const = default;
};

enum class PresetContent { patchAndComposition, patch, composition };

/// Without the locks, the gain and the saved notes of the model. Step values stay only with both halves,
/// because they belong to the knobs. A composition needs a note that plays (countNotes() is not 0): if not,
/// parsePreset() refuses its text.
Preset makePreset(const TrackVersion&, PresetContent);

/// A file that is larger is not a preset.
inline constexpr std::size_t kMaxPresetBytes = 2'000'000;

/// The text of the file, so parsePreset(writePreset(p)) gives an equal preset.
std::string writePreset(const Preset&);

struct PresetLoadResult {
    std::optional<Preset> preset;
    std::string error; // for the user, set if preset is empty
};
/// Never throws. The limits are those of a session. But a member that changes the sound or the music must
/// exist, and a bad half refuses the preset.
PresetLoadResult parsePreset(std::string_view text);

struct JoinResult {
    TrackVersion version; // its number and its gain are not from the preset
    std::string note;     // for the user, or empty
};
/// Makes a complete version. The half that the preset does not have comes from `source`, the version that the
/// track plays, or null. The preset must have a patch if `source` is null. If the preset has only a patch and
/// `source` has no note that plays, the version gets a test pattern in the scale of the session.
JoinResult joinPreset(const Preset&, const TrackVersion* source, const Scale& sessionScale);

} // namespace octet
