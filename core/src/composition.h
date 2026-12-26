// The composition of a version goes to a different version: an adapted sound (F4) and the patch of a preset
// (F3) keep the notes of the version before. The composition is the notes with their scale, the pitched flag,
// the length, the muted steps, the retrigs, the conditions and the shifts. The step values are not in it,
// because they belong to the knobs.
#pragma once
#include "octet/core/PatternEdit.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <tuple>
#include <utility>
#include <vector>

namespace octet {

/// Removes the step values and all entries that have no other setting.
inline void removeStepValues(std::vector<StepSettings>& list) {
    for (StepSettings& settings : list)
        settings.values = {};
    std::erase_if(list, [](const StepSettings& settings) { return settings.isEmpty(); });
}

/// Puts the composition of `source` into `target`, and also the saved notes of the model for "Reset notes"
/// (F6). Then takes the step values of each knob whose label, unit, min and max are equal, and removes all
/// others. If one sound has 4 knobs and the other one 16, the places have different meanings, and all step
/// values go away (F7). Returns true if the composition of `target` changed. A change of only the step values
/// does not count.
inline bool copyComposition(TrackVersion& target, const TrackVersion& source) {
    const auto compositionOf = [](PatternData data) {
        data.modelNotes.reset();
        removeStepValues(data.stepSettings);
        return data;
    };
    const KnobList& to = target.part.knobs;
    const KnobList& from = source.part.knobs;
    const auto keepsValues = [&](std::size_t i) {
        return from.size() == to.size() && i < to.size() && to[i].hasSameMeaning(from[i]);
    };
    PatternData next = patternOf(source);
    for (std::size_t i = 0; i < kKnobCount; ++i)
        if (!keepsValues(i))
            for (StepSettings& settings : next.stepSettings)
                settings.values[i].reset();
    std::erase_if(next.stepSettings, [](const StepSettings& settings) { return settings.isEmpty(); });
    const bool changed = compositionOf(patternOf(target)) != compositionOf(next);
    setPattern(target, std::move(next));
    return changed;
}

/// True if a model repeated the notes that it got: the same pitches, and a difference of 0.01 at most in the
/// start, the length and the velocity. The order of the lists is not important.
inline bool hasSameNotes(std::vector<Note> a, std::vector<Note> b) {
    // The pitch first: in a chord, the small differences can change the order of the starts.
    const auto isBefore = [](const Note& x, const Note& y) {
        return std::tie(x.pitch, x.start, x.duration) < std::tie(y.pitch, y.start, y.duration);
    };
    const auto isNear = [](double x, double y) { return std::abs(x - y) <= 0.01 + 1e-9; };
    std::sort(a.begin(), a.end(), isBefore);
    std::sort(b.begin(), b.end(), isBefore);
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](const Note& x, const Note& y) {
        return x.pitch == y.pitch && isNear(x.start, y.start) && isNear(x.duration, y.duration) &&
               isNear(x.velocity, y.velocity);
    });
}

/// One bar for a sound without notes. Many drum sounds have a knob for the clap or the open hat.
inline PatternData makeTestPattern(bool pitched, const Scale& scale) {
    PatternData data;
    data.pitched = pitched;
    data.scale = scale;
    data.bars = 1;
    data.steps = kStepsPerBar;
    if (pitched) {
        const int root = 48 + scale.root;
        data.notes = {{0.0, 0.9, root, 0.9},
                      {1.0, 0.45, root, 0.8},
                      {2.0, 0.9, root + 12, 0.9},
                      {3.0, 0.45, root, 0.8}};
        return data;
    }
    constexpr int kKick = 36, kSnare = 38, kClap = 39, kClosedHat = 42, kOpenHat = 46;
    constexpr double kLength = 0.25;
    data.notes = {{0.0, kLength, kKick, 0.9},      {0.0, kLength, kClosedHat, 0.5},
                  {0.5, kLength, kClosedHat, 0.5}, {1.0, kLength, kSnare, 0.8},
                  {1.0, kLength, kClosedHat, 0.5}, {1.5, kLength, kClosedHat, 0.5},
                  {2.0, kLength, kKick, 0.9},      {2.0, kLength, kClosedHat, 0.5},
                  {2.5, kLength, kClosedHat, 0.5}, {3.0, kLength, kClap, 0.8},
                  {3.0, kLength, kClosedHat, 0.5}, {3.5, kLength, kOpenHat, 0.6}};
    return data;
}

} // namespace octet
