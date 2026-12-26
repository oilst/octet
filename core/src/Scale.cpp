#include "octet/core/Scale.h"
#include <algorithm>

namespace octet {
namespace {

struct ScaleData {
    std::string_view name;
    std::array<int, 7> steps;
    std::size_t count;
};

constexpr std::array<ScaleData, kScaleTypeCount> kScales{{
    {"minor", {0, 2, 3, 5, 7, 8, 10}, 7},
    {"major", {0, 2, 4, 5, 7, 9, 11}, 7},
    {"dorian", {0, 2, 3, 5, 7, 9, 10}, 7},
    {"phrygian", {0, 1, 3, 5, 7, 8, 10}, 7},
    {"lydian", {0, 2, 4, 6, 7, 9, 11}, 7},
    {"mixolydian", {0, 2, 4, 5, 7, 9, 10}, 7},
    {"harmonic minor", {0, 2, 3, 5, 7, 8, 11}, 7},
    {"minor pentatonic", {0, 3, 5, 7, 10}, 5},
    {"major pentatonic", {0, 2, 4, 7, 9}, 5},
    {"blues", {0, 3, 5, 6, 7, 10}, 6},
}};

constexpr std::array<std::string_view, 12> kNoteNames{"C",  "C#", "D",  "D#", "E",  "F",
                                                      "F#", "G",  "G#", "A",  "A#", "B"};

int wrap12(int value) {
    return ((value % 12) + 12) % 12;
}

const ScaleData& data(ScaleType type) {
    return kScales[static_cast<std::size_t>(type)];
}

int limitToMidi(int note) {
    return std::clamp(note, 0, 127);
}

bool isInScale(int note, const Scale& scale) {
    const auto notes = intervals(scale.type);
    return std::find(notes.begin(), notes.end(), wrap12(note - scale.root)) != notes.end();
}

} // namespace

std::span<const int> intervals(ScaleType type) {
    const auto& d = data(type);
    return {d.steps.data(), d.count};
}

std::string_view name(ScaleType type) {
    return data(type).name;
}

std::optional<ScaleType> scaleTypeFromName(std::string_view text) {
    for (std::size_t i = 0; i < kScales.size(); ++i)
        if (kScales[i].name == text)
            return static_cast<ScaleType>(i);
    return std::nullopt;
}

std::string_view noteName(int pitchClass) {
    return kNoteNames[static_cast<std::size_t>(wrap12(pitchClass))];
}

std::string displayName(const Scale& scale) {
    return std::string(noteName(scale.root)) + " " + std::string(name(scale.type));
}

int remapNote(int note, const Scale& from, const Scale& to) {
    if (from == to)
        return limitToMidi(note);

    const int shift = wrap12(to.root - from.root + 6) - 6;
    const auto source = intervals(from.type);
    const auto target = intervals(to.type);

    if (source.size() == target.size()) {
        const auto degree = std::find(source.begin(), source.end(), wrap12(note - from.root));
        if (degree != source.end())
            return limitToMidi(note + shift + target[static_cast<std::size_t>(degree - source.begin())] -
                               *degree);
    }

    const int moved = note + shift;
    for (int distance = 0; distance <= 6; ++distance) {
        if (isInScale(moved - distance, to))
            return limitToMidi(moved - distance);
        if (isInScale(moved + distance, to))
            return limitToMidi(moved + distance);
    }
    return limitToMidi(moved);
}

int nearestScaleNote(int note, const Scale& scale) {
    note = limitToMidi(note);
    for (int distance = 0; distance <= 12; ++distance) {
        if (note - distance >= 0 && isInScale(note - distance, scale))
            return note - distance;
        if (note + distance <= 127 && isInScale(note + distance, scale))
            return note + distance;
    }
    return note; // not possible: each octave has a note of the scale
}

} // namespace octet
