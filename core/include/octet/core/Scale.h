// Musical scales and the rule that moves a note from one scale to another (requirements T4, T5).
#pragma once
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace octet {

enum class ScaleType {
    minor,
    major,
    dorian,
    phrygian,
    lydian,
    mixolydian,
    harmonicMinor,
    minorPentatonic,
    majorPentatonic,
    blues
};
inline constexpr int kScaleTypeCount = 10;

struct Scale {
    int root = 0; // 0 is C, 11 is B
    ScaleType type = ScaleType::minor;
    bool operator==(const Scale&) const = default;
};

/// Semitones above the root, ascending, first entry 0.
std::span<const int> intervals(ScaleType);
/// Stable identifier and display text, for example "harmonic minor".
std::string_view name(ScaleType);
std::optional<ScaleType> scaleTypeFromName(std::string_view);
/// "C", "C#" ... "B". The argument can be any integer; it wraps.
std::string_view noteName(int pitchClass);
/// For example "C minor".
std::string displayName(const Scale&);

/// Moves a MIDI note that was written in `from` to the related note of `to`.
/// If both scales have the same number of notes, the scale degree stays. If not, or if the note is not in
/// `from`, the note snaps to the nearest scale note (the lower one if two are equally near).
/// The root moves by the shortest way, from -6 to +5 semitones. The result is limited to 0..127.
int remapNote(int note, const Scale& from, const Scale& to);
/// The note of the scale that is nearest to this MIDI note, or the lower one if two are equally near. The
/// result is in 0..127. remapNote() is not the same: it does not change a note if both scales are equal.
int nearestScaleNote(int note, const Scale&);

} // namespace octet
