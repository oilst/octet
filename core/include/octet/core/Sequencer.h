// Turns a position in beats into note events. The position is always the input, never a private clock (H2).
#pragma once
#include "octet/core/Backend.h"
#include <cstdint>
#include <vector>

namespace octet {

/// With all repeats of the retrigs, for one cycle of a track. An edit must not need much time or memory.
inline constexpr int kMaxPatternEvents = 4096;

/// The notes and the step values of one cycle of a track, prepared off the audio thread. The track repeats
/// them freely from beat 0 of the song (T6).
struct Pattern {
    struct Event {
        double beat = 0.0; // 0 <= beat < loopBeats
        double durationBeats = 0.25;
        int pitch = 60;
        float velocity = 0.8f;
        std::int16_t rule = -1; // an index in `rules`, or -1: the event plays in each cycle
        /// A shift can move an event across the start of the track. In the pass n, the event then belongs to
        /// the cycle n + cycleOffset. No event belongs to a cycle before the first one.
        std::int8_t cycleOffset = 0;
    };
    /// The start of a step that can be active. An active step replaces the step values of the one before it,
    /// also if it has no values.
    struct Change {
        double beat = 0.0; // 0 <= beat < loopBeats
        StepValues values;
        std::int16_t rule = -1;
        std::int8_t cycleOffset = 0;
    };
    struct Rule {
        int step = 0;
        StepCondition condition;
    };
    std::vector<Event> events;   // ascending by beat
    std::vector<Change> changes; // ascending by beat, cycleOffset and step. Empty if no step has a value
    std::vector<Rule> rules;     // the conditions of the steps
    double loopBeats = 16.0;     // of the track, not of the session
    bool hasEarlyNotes = false;  // a negative shift moves a note to a time before its step
    std::uint64_t trackId = 0;   // each track has its own sequence of probabilities
};

/// One cycle of the part with its played length (T6). It has no notes after the end and no muted steps (T8),
/// and the pitched notes are in the session scale (T4, T5). If the track ends before its last bar, a note
/// lasts at most until the end of the cycle. The events have the shift and the repeats (retrig) of their
/// step. Above kMaxPatternEvents, repeats are missing, but each note has its first event.
Pattern buildPattern(const Part&, const Scale& sessionScale, int sessionBars, std::uint64_t trackId = 0);

/// True if a step with this condition plays in the cycle. The result depends only on the parameters, also for
/// a probability, so each render is the same (H3).
bool isTrue(const StepCondition&, std::uint64_t trackId, int step, std::int64_t cycle) noexcept;

/// The step values that act at this position: those of the last active step at or before it. The search goes
/// back through 8 cycles at most. The position is the only input, so a jump and continuous playback agree
/// (H2). Before beat 0 there are no values.
StepValues stepValuesAt(const Pattern&, double beat) noexcept;

/// One pass of a part, as the user hears it.
struct NoteCycle {
    std::vector<Note> notes;  // ascending by start; the pitches are in the scale of the session
    double lengthBeats = 0.0; // the track repeats after this number of beats
};
/// The same notes as in buildPattern, for a model that must know what plays. They have the shifts, but each
/// note comes only one time, without the repeats of a retrig. Not for the audio thread.
NoteCycle makeNoteCycle(const Part&, const Scale& sessionScale, int sessionBars);

/// Adds the notes that start in [startBeat, startBeat + numSamples * beatsPerSample) to `out`.
/// Note n belongs to the sample round((beat - startBeat) / beatsPerSample) counted from a grid that is the
/// same for adjacent blocks, so adjacent calls never lose or repeat a note. Beats below 0 are silent.
/// Offsets are relative to firstSample. Does not allocate: it stops when out reaches its capacity. The notes
/// have the shifts, the retrigs and the conditions of their steps, but no step values.
void collectNotes(const Pattern&, double startBeat, double beatsPerSample, double tempo, int firstSample,
                  int numSamples, std::vector<NoteEvent>& out) noexcept;

} // namespace octet
