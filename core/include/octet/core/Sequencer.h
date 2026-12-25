// Turns a position in beats into note events. The position is always the input, never a private clock (H2).
#pragma once
#include "octet/core/Backend.h"
#include <vector>

namespace octet {

/// The notes of one track in session time, prepared off the audio thread.
struct Pattern {
    struct Event {
        double beat = 0.0; // 0 <= beat < loopBeats
        double durationBeats = 0.25;
        int pitch = 60;
        float velocity = 0.8f;
    };
    std::vector<Event> events; // ascending by beat
    double loopBeats = 16.0;
};

/// Repeats a part that is shorter than the loop, cuts a longer one (T6), removes muted steps (T8), and moves
/// pitched notes to the session scale (T4, T5).
Pattern buildPattern(const Part&, const Scale& sessionScale, int sessionBars);

/// Adds the notes that start in [startBeat, startBeat + numSamples * beatsPerSample) to `out`.
/// Note n belongs to the sample round((beat - startBeat) / beatsPerSample) counted from a grid that is the
/// same for adjacent blocks, so adjacent calls never lose or repeat a note. Beats below 0 are silent.
/// Offsets are relative to firstSample. Does not allocate: it stops when out reaches its capacity.
void collectNotes(const Pattern&, double startBeat, double beatsPerSample, double tempo, int firstSample,
                  int numSamples, std::vector<NoteEvent>& out) noexcept;

} // namespace octet
