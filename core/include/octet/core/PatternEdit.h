// The edits of the notes and the steps of one version. Pure functions: no engine, no threads and no history.
//
// Each pitch from the interface is a sounding pitch, because it shows a pitched part in the scale of the
// session (T5). A note has no name, so the interface gives its complete value. If the note does not exist any
// more, nothing changes. A step is a number from 0 to the last page. All other steps change nothing.
#pragma once
#include "octet/core/Model.h"
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace octet {

/// Everything of a version that the step sequencer can change. The code and the knobs are not in it.
struct PatternData {
    bool pitched = true; // no edit changes it
    std::vector<Note> notes;
    Scale scale;
    int bars = 4;
    int steps = 64;
    std::vector<int> mutedSteps;
    std::vector<StepSettings> stepSettings;
    std::optional<NoteSet> modelNotes;
    bool operator==(const PatternData&) const = default;
};
PatternData patternOf(const TrackVersion&);
void setPattern(TrackVersion&, PatternData);

struct PatternResult {
    bool changed = false;
    std::string problem; // for the notice bar, or empty. `changed` can be true with a problem
};

// --- notes ---
/// Adds a note of one step with the velocity 80 percent. The step keeps its mute. A click on an empty step
/// must also call setStepMuted(false).
PatternResult addNote(PatternData&, int step, int pitch, const Scale& sessionScale);
/// Gives the note the pitch, the velocity and the length of `wanted`. The start stays. `note` becomes the new
/// note, so that a drag can continue.
PatternResult changeNote(PatternData&, Note& note, const Note& wanted, const Scale& sessionScale);
/// Removes one note.
PatternResult removeNote(PatternData&, const Note&, const Scale& sessionScale);
/// Removes all notes of the step. The mute and the settings of the step stay.
PatternResult removeNotes(PatternData&, int step);
/// Removes all notes of the step with this pitch.
PatternResult removeNotes(PatternData&, int step, int pitch, const Scale& sessionScale);
/// Brings back the notes from before the first change, with their scale and their length. The mutes and the
/// step settings stay.
PatternResult resetNotes(PatternData&);
/// The pitch for a new note in this step: the lowest note of the nearest step before it, also across the
/// start of the track. Without notes, it is a root of the scale, or the kick.
int proposePitch(const PatternData&, int step, const Scale& sessionScale, int sessionBars);

// --- steps ---
/// True if the step has no note and no setting. It can have a mute, which then has no effect.
bool isStepEmpty(const PatternData&, int step);
bool isMuted(const PatternData&, int step);
PatternResult setStepMuted(PatternData&, int step, bool muted);
/// Moves the notes, the mute and the settings of each of the two steps to the other one.
PatternResult exchangeSteps(PatternData&, int a, int b);
PatternResult setShift(PatternData&, int step, double shift); // limited to -0.5..0.5 steps
PatternResult setRetrig(PatternData&, int step, std::optional<Retrig>);
PatternResult setCondition(PatternData&, int step, std::optional<StepCondition>);
/// The value is in the unit of the knob. The caller must limit it to the range of the knob.
PatternResult setStepValue(PatternData&, int step, int knob, std::optional<double> value);
PatternResult clearStepValues(PatternData&, int step);

// --- copy and paste of a step ---
/// The complete content of a step. It has only values, so it stays the same after a change of its version,
/// and it can go to a different track or session.
struct StepCopy {
    bool pitched = true;
    Scale scale;             // of the part
    std::vector<Note> notes; // the pitches are in `scale`. The start counts from the start of the step
    bool muted = false;
    StepSettings settings;   // the number of the step has no meaning
    std::vector<Knob> knobs; // of the version: they give the step values their meaning
};
/// No value: the step does not exist.
std::optional<StepCopy> copyStep(const PatternData&, int step, std::span<const Knob> knobs);

struct PasteResult {
    bool isPasted = false; // false: the step is refused. True also if the target had this content already
    PatternResult edit;
};
/// Replaces the complete content of the step, also with nothing. `knobs` are the knobs of the target. A step
/// value goes with the copy only if the knob at the same place has the same meaning (Knob::hasSameMeaning)
/// and both versions have the same number of knobs. If a value is missing, the result has a problem.
/// Pitches do not go to a part without pitches, and drums do not go to a part with pitches.
PasteResult pasteStep(PatternData&, int step, const StepCopy&, std::span<const Knob> knobs,
                      const Scale& sessionScale);

// --- length ---
/// Both functions change the length that the interface shows: the length of the track, limited by the global
/// length. The notes after the end stay. A track with 8 pages gets 4 pages at most.
PatternResult setSteps(PatternData&, int steps, int sessionBars);
/// Each new page that is empty gets a copy of a page before it. If the copy has too many notes, the page
/// stays empty, and the result has a problem.
PatternResult setPages(PatternData&, int pages, int sessionBars);

/// The number of events with all repeats of the retrigs. It also counts the muted steps and everything after
/// the end, so a mute, a different length or an exchange of steps never gets to the limit.
int countEvents(const PatternData&);

} // namespace octet
