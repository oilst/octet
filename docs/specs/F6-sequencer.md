# F6: Step sequencer for the active track

The [common rules](README.md) apply. They have the words, the data of a part, the file format and the order of the work.

## Goal

A step sequencer below the pads shows the selected track and lets the user edit it, in the style of the Elektron Analog
Rytm. The user sets notes, mutes, shifts, retrigs, conditions and knob values for each step. Each track gets its own
length and repeats it freely below a global length of 1 to 4 bars. Old sessions sound the same.

## Behaviour

Positions count from 0 in the data and in the section "Design". The interface counts from 1: step 4 shows as "Step 5".

### Length

- The list "Bars" in the header is the global length. It has 1, 2, 3 and 4. An old session with 8 bars also has 8 in
  the list, until the user selects a different value. Tooltip: `The maximum length of the tracks. A track can be
  shorter and repeats by itself.`
- The sequencer shows the length of the track as `12 / 16`: the steps that play, and the steps of all pages. The right
  value is a list with 16, 32, 48 and 64, up to the global length. The left value is a number from 1 to the right value.
- Each track starts at beat 0 of the song and repeats its own length. 12 steps against 16 steps meet again after 48.
- A smaller left value keeps the notes after the end. They come back with a larger value.
- If the user increases the right value, each new page that is empty gets a copy: page p gets the content of page
  `p mod n`, where n is the number of pages before. The copy has the notes, the mutes and the step settings. A page is
  empty if it has no note, no mute and no step setting.
- If the left value was equal to the right value, it follows the right value. If not, it stays, but it is never larger.
- A track that is longer than the global length shows the limited values, for example `32 / 32`. A change of one value
  then writes both shown values. The notes after the end stay.
- An old track with 128 steps shows `128 / 128` and eight pages. After each change of its length, it has 64 steps at
  most.
- A new part of a model, and a part from the clipboard without its own length, get the global length, but 4 bars at
  most.

### Steps and pages

The sequencer shows one page of 16 steps. It has a button for each page, the button **Follow**, the length, the button
**Reset notes** and the button **Hide**.

- **Follow** is on at first. While no step is selected, the shown page is then the page that plays. A click on a page
  shows this page and turns Follow off.
- A click on a step does the first of these actions that applies:
  1. The step is after the end: the click selects it.
  2. The step is empty (no note and no step setting): the click selects it and adds a note. An old mute goes away.
  3. The step is already selected: the click mutes it, or switches it on.
  4. All other steps: the click selects it.
- The new note starts at the step, lasts one step and has the velocity 80 percent. Its pitch is the pitch that the user
  set last in this track while the window is open. Without one, it is the lowest note of the nearest step before it,
  also across the start of the track. Without notes, it is the root of the scale from MIDI note 48, or 36 for a part
  that is not pitched.
- Delete and Backspace remove all notes of the step. The step stays selected, and its step settings and its mute stay.
- A drag moves the step with its notes, its mute and its step settings to a different step of the shown page. If that
  step has content, both steps exchange their places. The selection follows: the moved step is then selected, also if no
  step was selected before. A step after the end is not a target. A step without content has nothing to move.
- While the user holds the mouse button, the shown page does not follow the playback. If a key or an undo shows a
  different page, the drag ends, and the release of the button does nothing. The same occurs if a key changes the
  content of a step, for example Delete or Command+V.
- A muted step is fully off: no notes, no retrig, no step values. It keeps its data.
- The steps on the pads stay. A pad shows the pages of its own track, and a click there mutes a step with a note (T8).
  It does not add a note and does not select a step.
- Escape, a different track, a version without this step, or a different session ends the selection. A different session
  also forgets the pitch that the user set last.

### The page "Step" of the side panel

A selected step replaces the page "Track" with the page "Step". The button **Track** goes back and ends the selection.

| Part | Content |
|---|---|
| Title row | Button `Track`, title `Step 5`, and at the right `track 3` |
| Row 1 | Checkbox `Step on` (off: muted), button `Remove notes` |
| Notes | For a pitched part a keyboard with two octaves and two octave buttons. The notes of the scale have a dot, the root has a ring, the notes of the step are filled. A filled white key also has a dark frame. If not, a list of drums |
| List | One row for each note: name, velocity from 5 to 100 percent, length in steps, button `Remove` |
| `Sound of step 5` | The four large knobs. With F7, the row of the knob pages is above them, and they show one knob page. In the place of Lock, each has the button `Reset`. At the right of the title: `Reset all` |
| `Shift` | -50 to 50 percent of a step |
| `Retrig` | `Off`, `1/8`, `1/8T`, `1/16`, `1/16T`, `1/32`, `1/32T`, `1/64`, `1/64T`, and the length of 1 to 64 steps. The length is disabled without a retrig |
| `Fade` | -100 to 100 percent. Below 0 the retrig fades out, above 0 it fades in. Disabled without a retrig |
| `Condition` | `Off`, `Probability` (1 to 99 percent), `A:B` (B from 2 to 8, A from 1 to B), `1ST`, and the checkbox `Not`. `Not` is disabled without a condition |

- A click on a key or on a drum adds this note, or removes all notes with this pitch from the step.
- The drums are Kick 36, Snare 38, Clap 39, Closed 42, Open 46, Crash 49, Ride 51, Tom low 45, Tom mid 47, Tom high 50,
  Tambourine 54 and Shaker 70, then the other drum numbers of the part as `Drum 56`, 18 at most.
- The user makes a retrig with the selection of its rate in the list. The new retrig has the length 1 and the fade 0. A
  different rate keeps the length and the fade.
- A new probability is 50 percent. A new A:B is 1:2. A different kind of the condition keeps `Not`.
- If a change of a control is not possible, the control shows the value of the step again.
- A turn of a large knob gives the step its own value (step value). The button Reset or a double-click removes it. This
  does not lock the knob (K4), does not change the parameter of the host (K5), and does not move the knob on the pad.
- A knob without a step value shows the value of the track, dimmed. Its button shows `Track value` and is disabled.
- On the page "Track" and on the pad, a knob with step values has a small diamond. The tooltip adds
  `3 steps have their own value.`
- For a step after the end, row 1 shows `This step is after the end of the track. It does not play.` in the place of the
  checkbox and the button. In a small window, the text has two lines.
- The keyboard opens so that it shows the lowest note of the step, or of the nearest step with a note before it.
- An empty list shows `No notes`.

### Copy and paste a step

- Command+C copies one step, and Command+V pastes it. While the steps have the focus, the keys act on the step at the
  cursor. In all other places of the window, they act on the selected step. While a text field has the focus, the keys
  act only on its text. If no step is selected, the keys go to the host, except while the steps have the focus.
- The copy has the notes with their velocity and length, the mute, and all step settings: shift, retrig, condition and
  step values. It is a copy of the values, so a later change of the source does not change it.
- Command+V replaces the complete content of the target. A copy of an empty step thus makes the target empty. The target
  is then selected. One Command+Z takes back the complete paste. The user can paste the same copy many times. If the
  target has the same content already, the paste is not a change, and the history gets no entry.
- A step after the end is not a target, as for a drag. The user can copy it.
- The target can be on a different page, in a different version or in a different track:
  - The notes keep their sounding pitch. If the scale of the session changed after the copy, they move to the new scale,
    as the other notes do: a pasted note always sounds as its source.
  - A step value goes with the copy only if the knob at the same place has the same label, unit and range, as in F4.
    Both sounds must also have the same number of knobs.
  - A step with notes does not go from a part with pitches to a part without pitches, and not the other way. Nothing
    changes, and the notice bar tells the reason. A step without notes has no such limit.
- If the target track gets more notes or repeats than the limits permit, nothing changes, and the notice bar tells it.
- The copy belongs to the open window. It is not in the file and not in the clipboard of the computer, so the text there
  stays for "Paste track". It stays after a change of the track, the version or the session. Before the first copy,
  Command+V has no effect. The host does not get it if a step is selected or if the steps have the focus.
- The screen reader says `Step 5 copied.` and `Step 9 pasted.`

### Undo, Reset notes and messages

- Command+Z takes back the last change of a note, a mute, a step setting, a length or the global length, or the removal
  of a track. Shift+Command+Z does it again. GrooveLM selects the track that changed. While a text field has the focus,
  both keys act only on its text.
- The history has 100 changes for the session. It is not in the file. New, Open and a state from the host clear it.
- **Reset notes** brings back the notes that the version had before the first change of a note, with their scale and the
  length of that time. The mutes and the step settings stay. GrooveLM disables the button if nobody changed a note.

| Case | Text in the notice bar, or place |
|---|---|
| Note 401, also from a paste | `A track can have 400 notes at most. Remove a note, then add the new one.` |
| A retrig gives too many repeats, also from a paste | `This retrig gives too many notes. Use a slower rate or a shorter length.` |
| A copied page does not fit | `Page 3 stays empty, because the track would have too many notes.` For more pages: `Pages 3 and 4 stay empty, because the track would have too many notes.` |
| Paste between pitches and drums | `This step does not fit here. One track plays pitches, and the other one plays drums.` |
| Paste with other knobs | `The step is pasted without its knob values, because this track has different knobs.` If only some knobs are different: `The step is pasted, but some knob values are missing, because this track has different knobs.` |
| High load after a change, on the track | `After your changes, the track needs 120 percent of the processor time. The audio can have breaks. Use fewer notes or slower retrigs.` |
| The load after a change fails, on the track | `After your changes, the track did not load in a test. Reason: … It plays on, but it can be silent when you open the session again.` |
| Empty track, in the sequencer | `This track is empty. Generate a sound, paste a track, or load a preset or an example.` The other controls are disabled |

## Decisions

| Decision | Source |
|---|---|
| Below the pads, for the selected track. Trig page in the side panel, large knobs at the same place | owner |
| Click, second click, Delete, muted step, several notes for each step, keyboard or drum list | owner |
| Free repeat for each track, global length of 1 to 4 bars, 8 bars only in old sessions, copy of pages, hidden notes stay | owner |
| Retrig rates, length in steps, fade; probability, A:B and 1ST, each also inverted | owner |
| A step value acts until the next active step, jumps, and also works on a step without a note | owner |
| Edits change the current version, "Reset notes", undo and redo that are not saved | owner |
| Lower sequencer in a small window, a button to hide it, same minimum size | owner |
| Command+C and Command+V copy and paste a step | owner |
| One step for each copy, also to a different track. Step values only for equal knobs. An own copy, not the clipboard of the computer. Reason: "Paste track" uses that clipboard for text | spec |
| A second click on a selected step that became empty adds a note. Reason: a mute of nothing has no effect | spec |
| GrooveLM looks back through 8 track lengths at most to find the last active step. Reason: a jump must give the same state as continuous playback, without the full history. A:B has 8 cycles at most, so it follows the rule of the owner exactly. A value ends earlier only if a probability or `1ST` gives no active step for 8 cycles | spec |
| The button "Follow" shows the page that plays. Reason: a track has up to 4 pages, and the sequencer shows only one | spec |
| The repeats of a retrig stop at the end of the track. The first hit always sounds. A hit lasts one interval at most. Reason: no pile of long notes | spec |
| Two active steps at the same position: the later step wins. Reason: a fixed rule is necessary | spec |
| All limits of the sequencer count the notes after the end also. Reason: the file has them, and the reader stops at 400 | spec |
| 4096 notes with all repeats for each cycle of a track. Reason: a fixed limit for the memory and the time of an edit. It permits 400 notes with 10 hits each | spec |
| The first change of a pitch moves all notes of a pitched part to the scale of the session. Reason: `remapNote` has no inverse, and the sound does not change at that moment | spec |
| "Reset notes" also restores the length. Reason: copied pages are changed notes, and without them the new pages would be silent | spec |
| One history for the session, with the global length and the removal of tracks. Reason: one key must take back the last action. A change from 8 bars has no other way back | spec |
| Knobs of the full track are not in the history. Reason: the host has its own undo for parameters | spec |
| A new sound gets the global length, not the length of the old notes. Reason: new notes come with their own length. F4 has its own rule | spec |
| `octet_render` uses the global length. Reason: it is a full number of bars, it is never shorter than a track, and old sessions keep their length | spec |
| The hidden state belongs to the open plugin instance and is not saved. It stays if the user closes the window and opens it again. Reason: it is not a part of the music | spec |
| The check ignores mutes, conditions and step values. Reason: the user can switch them at any time, and a step value would hide a knob from K7 | spec |

## Design

### Data

[Model.h](../../core/include/octet/core/Model.h) gets these types. `Part` gets `int steps = 64` and
`std::vector<StepSettings> stepSettings`.

```cpp
enum class RetrigRate { r8, r8t, r16, r16t, r32, r32t, r64, r64t }; // 2, 4/3, 1, 2/3, 1/2, 1/3, 1/4, 1/6 steps
struct Retrig { RetrigRate rate = RetrigRate::r32; int length = 1; double fade = 0.0; };
struct StepCondition {
    enum class Kind { probability, ratio, first };
    Kind kind = Kind::probability;
    int percent = 50;  // probability: 1..99
    int a = 1, b = 2;  // ratio (A:B): 1 <= a <= b, 2 <= b <= 8
    bool inverted = false;
};
struct StepSettings {
    int step = 0;
    double shift = 0.0; // -0.5..0.5 steps
    std::optional<Retrig> retrig;
    std::optional<StepCondition> condition;
    std::array<std::optional<double>, kKnobCount> values; // native units
};
struct NoteSet { std::vector<Note> notes; Scale scale; int bars = 4; int steps = 64; };
```

- `TrackVersion` gets `std::optional<NoteSet> modelNotes`. All types have `operator== = default`.
- `kBarChoices` becomes `{1, 2, 3, 4}`. New: `kLegacyBars = 8`, `kMaxSteps = 64`, `kMaxStoredSteps = 128`.
- `int playedSteps(const Part&, int sessionBars)` gives `min(steps, sessionBars * 16)`.
  `int stepOf(const Part&, const Note&)` has the rule of the common rules. A result at or after `bars * 16`, for a start
  before `bars * 4`, becomes the last step, as `isMuted` does today.
- `Part::lengthInBeats` gives `steps / 4.0`. Each place that sets `bars` also sets `steps`: `Recipes.cpp`,
  `FakeBackend.h`, `CsoundTestSupport.h` and the tests.
- `Session::bars` is 1 to 4, or 8 from an old file. `setBars` refuses all other values and does not accept 8.

### File format

`kSessionFormatVersion` becomes 2. Step 1 of the work adds all members, so that the version 2 is complete at once. A
part:

```json
{"title": "Acid", "pitched": true, "bars": 1, "steps": 12, "key": {"root": 0, "mode": "minor"}, "gain": 0.6,
 "knobs": [], "off": [6],
 "stepSettings": [
  {"step": 0, "shift": -0.25, "values": [820.0, null, null, 0.4]},
  {"step": 4, "retrig": {"rate": "1/32T", "length": 2, "fade": -0.5},
   "condition": {"kind": "probability", "percent": 50, "inverted": true}},
  {"step": 8, "condition": {"kind": "ratio", "a": 1, "b": 4}},
  {"step": 9, "condition": {"kind": "first"}}],
 "notes": [{"t": 0, "dur": 0.25, "note": 36, "vel": 1}, {"t": 3.5, "dur": 0.25, "note": 38, "vel": 0.8}],
 "code": []}
```

The note at 3.5 is after the end and stays. A version with changed notes also has
`"modelNotes": {"bars": 1, "steps": 16, "key": {...}, "notes": [...]}`.

- The writer leaves out an empty `stepSettings`, a missing `modelNotes`, and each member of a step setting with its
  default value. It always writes `bars`, `steps`, the rate of a retrig, and the kind of a condition with its numbers.
- The reader sorts the settings and keeps the first entry of each step. It limits numbers to their ranges and the values
  to the range of the knob. It rounds a fraction of a whole number. It ignores an entry with a step outside 0 to 127 and
  an entry without a setting. An unknown rate removes only the retrig, and an unknown kind removes only the condition.
- Version 2: notes, mutes and settings can start before beat 32 (step 128), also after `bars * 16`. `steps` is limited
  to 1 to `bars * 16`. If it is missing, it is `bars * 16`.
- Version 1: notes and mutes are limited to `bars`, as today. `steps` is `min(part.bars, session.bars) * 16` for each
  version of each track.
- `readSessionPart` thus needs the format version and `Session::bars`.
- `writePart` and `parsePart` (clipboard) use the same members, without `modelNotes`. With `steps` in the text, the
  reader uses the rules of version 2. Without a note before the end of the track, it refuses the text, for example with
  `The track has no usable notes in its 12 steps.` A text without `steps` can have `stepSettings`.
- `PartImportOptions::acceptsSteps` is false for an answer of a model: GrooveLM then ignores `steps` and `stepSettings`.
  The answer schema does not change. Without `bars`, `barsForNotes` gives 1 to 4 bars. An answer with `"bars": 8` counts
  as an answer without `bars`. `defaultBars` is `min(Session::bars, 4)`. A pasted text with `"bars": 8` stays complete.
- The message after the paste tells how many notes are missing and the last bar with notes. This is bar 8 for a text
  with `steps`, or else the last bar of the part.
- If a locked knob replaces a knob of a pasted part (`applyLockedKnobs`, `addNewLocks`), the step values of this knob go
  away, except if the label, the unit and the range are the same.

### From a part to a pattern

[Sequencer.h](../../core/include/octet/core/Sequencer.h) keeps its idea: the position is the only input. New:

```cpp
struct Pattern {
    struct Event {
        double beat, durationBeats;
        int pitch;
        float velocity;
        std::int16_t rule = -1; // an index in rules
        std::int8_t cycleOffset = 0;
    };
    struct Change {
        double beat;
        StepValues values;
        std::int16_t rule = -1;
        std::int8_t cycleOffset = 0;
    };
    struct Rule { int step; StepCondition condition; };
    std::vector<Event> events;   // ascending by beat
    std::vector<Change> changes; // ascending by beat, cycleOffset, step; empty if no step has a value
    std::vector<Rule> rules;
    double loopBeats = 16.0;     // of the track
    bool hasEarlyNotes = false;  // a negative shift moves a note to a time before its step
    std::uint64_t trackId = 0;
};
Pattern buildPattern(const Part&, const Scale& sessionScale, int sessionBars, std::uint64_t trackId = 0);
bool isTrue(const StepCondition&, std::uint64_t trackId, int step, std::int64_t cycle) noexcept;
StepValues stepValuesAt(const Pattern&, double beat) noexcept;
```

`collectWindow` in [engine_timeline.h](../../core/src/engine_timeline.h) gets one more parameter,
`std::vector<StepValueEvent>& values`, beside the list of the notes. `collectNotes` in `Sequencer.h` still gives only
the notes, with the shifts, the retrigs and the conditions.

`buildPattern` and `makeNoteCycle` ([F2](F2-match-harmony.md#the-notes-that-the-model-sees)) use one internal function
that lists the notes that play, with their step, pitch, start and length. Its rules, with P = `playedSteps` and
`loopBeats = P / 4.0`:

1. A note plays if its step is less than P and is not muted.
2. **Length.** If P is less than `bars * 16`, or if a note exists after P, the end of a note is limited to the end of
   the track: `min(duration, loopBeats - start)`, with the start before the shift. If not, the length stays, as today.
3. **Shift.** `t = start + shift * 0.25`. If t is below 0, the event is at `t + loopBeats` with `cycleOffset` 1. If t is
   at the end or later, it is at `t - loopBeats` with `cycleOffset` -1. If not, `cycleOffset` is 0.
4. **Retrig.** With the interval r and the length L in steps, there are `n = ceil(L / r - 1e-6)` hits for each note, at
   `t + k * r * 0.25`, with t from rule 3 before its move. Rule 3 then applies to each hit alone. Hits with k > 0 at the
   end of the track or later do not exist. Each hit lasts `min(length, r * 0.25)`. With `x = k / (n - 1)`, the velocity
   is multiplied by `1 + fade * x` for a fade below 0, and by `1 - fade * (1 - x)` for a fade above 0. It is 0.02 at
   least. With n = 1, nothing changes: the note also keeps its length and its velocity.
5. **Limit.** The list has 4096 events at most. It gets the hits with k = 0 of all notes first, then the others in the
   order of the steps. Then it is sorted.
6. **Changes.** If a step below P that is not muted has a value, each step that can be active gets a change. Its
   position is the start of the step or its first note, the earlier one, plus the shift, with `cycleOffset` as in rule
   3.

`collectWindow` calculates the cycle of an event as `repeat + cycleOffset`. It drops events with a cycle below 0 and
events whose rule is false in this cycle. All hits of a step share one rule. A note of step 0 with a negative shift thus
sounds at the end of the cycle before, with the condition of its own cycle. In cycle 0, its first hit is silent, because
no cycle is before it. Later hits of its retrig sound.

**Conditions.** `ratio` is true if `cycle mod b == a - 1`. `first` is true if `cycle == 0`. Probability uses unsigned
64-bit numbers that wrap:

```
x = trackId * 0x9E3779B97F4A7C15 + step * 0xBF58476D1CE4E5B9 + cycle * 0x94D049BB133111EB
x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9;  x = (x ^ x >> 27) * 0x94D049BB133111EB;  x = x ^ x >> 31
r = ((x >> 32) * 100) >> 32              // 0..99; true if r < percent
```

`inverted` changes the result to its opposite. Example: track id 3 and step 4 give r = 84, 91, 92, 35, 92, 51, 18, 80
for the cycles 0 to 7. With 50 percent, the step plays in the cycles 3 and 6. The numbers never change, because old
sessions must sound the same.

**Step values.** `stepValuesAt(beat)` starts at the last change at or before the beat and goes back through 8 track
lengths at most, by index and not by a comparison of beats. The first change with a cycle of 0 or more and a true rule
gives the values of all knobs of the part. A knob without a value in this change uses the normal value. Without such a
change, there are no values. At the position of each change, also of one with a false rule, `collectWindow` adds an
event with `stepValuesAt` of this position. Playback and a jump thus always agree. Before beat 0 there are no values.
The change of step 0 with a negative shift belongs to cycle 0 and acts from beat 0. A window that starts before beat 0
thus also gets an event at beat 0. This occurs at each start of the song, because the first window starts half a sample early.

### Engine and backend contract

[Backend.h](../../core/include/octet/core/Backend.h):

```cpp
struct StepValues { std::array<double, kKnobCount> value{}; std::uint16_t mask = 0; }; // bit i: knob i (8 bits before F7)
struct StepValueEvent { int sampleOffset = 0; StepValues values; };
// New in RenderBlock:
StepValues stepValues;                          // at the start of the block, before its events
std::span<const StepValueEvent> stepValueEvents; // ascending; each acts before the notes of the same sample
```

`RenderBlock::knobs` stays the normal value. A step value replaces it at the sample of the event, without smoothing for
the values at the note start. Csound and `FakeInstrument` change in the same step of the work.

- [Engine.cpp](../../core/src/Engine.cpp): for each segment that plays, `renderCurrent` calls `stepValuesAt` for the
  start of the window and `collectWindow` for the notes and the changes. The engine thus has no state to repair after a
  jump, a host loop, a start or a new program. The song position is the only input (H2, H3).
- At the end of the host loop, the notes of a track go to their release, as today. There is one exception: a negative
  shift puts the note of the first step before the start of the loop, so it sounds at the end of the pass before. The
  release would remove it in each pass. If the track has such a shift and the host loop has full cycles of the track
  (with a tolerance of 0.001 beats), the notes thus continue as without the loop.
- `Voice` keeps the last step values. A tail and a stopped transport use them, so that the effect does not jump. A reset
  of the host clears them.
- `Engine::setKnob`, `ParameterBank` and the parameters do not change (128 with F6, 320 with F7). A step value covers
  the automation of the host only while it acts.
- `LoadedProgram` reserves both buffers on the message thread with `capacityFor`: the number of entries times the
  repeats in 8 beats, 256 at most. A track of one step has 33 repeats. `collectWindow` stops at the capacity.
- `SessionController::Impl::makeProgram` gives the track id to `buildPattern`. An edit sends a new program with the same
  instrument, as `sendPattern` does today. It acts at the next block. Notes that sound continue to their end.

**Csound** ([CsoundInstrument.cpp](../../backends/csound/src/CsoundInstrument.cpp)) calculates a frame of 32 samples
after all its events arrived:

1. `render` copies `block.stepValues` at the first sample of each block. In the loop, it applies the events of the
   sample range of `CsoundInstrument::collectNotes` before the notes.
2. At the first sample of a frame, `readControls` reads the normal knobs, as today.
3. `runFrame` writes `host_.knobTargets`: the step value at the end of the frame, or else the normal value. It limits
   both to the range of the knob. `iK1` to `iK4` (with F7 to `iK16`) read the targets, so each note of the step has the
   exact value.
4. `smoothKnobs` has two speeds. If the step value of a knob starts, ends or changes, this knob uses a half time of 2 ms
   for 20 ms, then again 20 ms as today. `kK1` to `kK4` (with F7 to `kK16`) and the effect use the smoothed value. The
   first frame after a load or a reset jumps to the target, as today. With F8, a new note also starts with the exact
   value in `kK1` to `kK16`, and then follows the changes. Reason: a struck or plucked module takes its colour from the
   first values, and with the old value the complete note had a wrong colour and a wrong level.

A change acts on the full frame, so it can be 31 samples early for sounds that already play. The latency stays 32
samples. If two active steps are in one frame, the notes of both get the values of the later step.

### Edits, undo and generations

A new module `PatternEdit.h` and `PatternEdit.cpp` in `core` has pure functions for one part: `addNote`, `changeNote`,
`removeNote`, `removeNotes`, `setStepMuted`, `exchangeSteps`, `setShift`, `setRetrig`, `setCondition`, `setStepValue`,
`clearStepValues`, `copyStep`, `pasteStep`, `setSteps`, `setPages`, `resetNotes`, `proposePitch` and `countEvents`.
They work on `PatternData`: the members `pitched`, `notes`, `scale`, `bars`, `steps`, `mutedSteps`, `stepSettings` and
`modelNotes` of a version, but no code and no knobs. `SessionController` gets:

```cpp
struct PatternTarget { std::uint64_t trackId = 0; int version = 0; }; // the version that the interface shows
struct PatternResult { bool changed = false; std::string problem; };  // changed can be true with a problem
using PatternAction = std::function<PatternResult(PatternData&, const Scale& sessionScale)>;
PatternResult editPattern(PatternTarget, std::uint64_t gesture, const PatternAction&);
bool canUndo() const;
bool canRedo() const;
std::optional<std::uint64_t> undo(); // the track that changed, if there is one
std::optional<std::uint64_t> redo();
```

- `editPattern` works on a copy. If the version is not current any more, or if `changed` is false, nothing changes.
  `problem` is a text for the notice bar. A page that stays empty gives a problem, but the edit is done. If the notes
  or their scale changed and `modelNotes` is empty, it gets the old notes, scale and length. The scale counts also,
  because the same numbers have a different pitch in a different scale. Then the controller increases
  `TrackState::edits`, writes the history, sends the pattern and calls `touch`. `toggleStep` uses `editPattern`.
- The interface names a note by its complete value, not by its index, because a version can change between two calls.
  The pitch in this value is the sounding pitch. `changeNote` changes the pitch, the velocity and the length, but not
  the start. It gives back the new note, so that a drag can continue. If the note does not exist, nothing changes.
- An action can call several functions. A click on an empty step calls `setStepMuted` and `addNote`, because `addNote`
  alone keeps the mute of the step.
- Each pitch from the interface is a sounding pitch. If `part.scale` is not the scale of the session, `addNote` and a
  change of a pitch first move all notes of a pitched part with `remapNote` and set `part.scale`. Drums never move.
- `exchangeSteps(a, b)` adds `(b - a) / 4` beats to the starts of a, and the opposite to b. The places inside a step
  stay. A start below 0, which the rounding of `stepOf` permits, becomes 0. If the rounding puts a note into the step
  beside the correct one, the note goes to the edge of the correct step.
- `setSteps` and `setPages` limit a track with 8 pages to 4 pages. Pages that do not fit stay empty, see the messages.
  A note very near to the end of a page can be in a different step with a new number of pages, because of the limit in
  `stepOf`. The note then goes to the edge of its old step.
  Both functions and `proposePitch` also need the global length, because the interface shows the limited length.
- `copyStep` gives a `StepCopy`: the notes with their pitches in the scale of the part, this scale, and all knobs of the
  version. Sounding pitches are not sufficient: in a scale with fewer notes, two notes can have the same sound, and
  their difference must come back with the next scale. The start of a note counts from the start of the step, so a small
  offset in the step stays. `pasteStep` replaces the content of a step. It gets the knobs of the target and compares
  them with `Knob::hasSameMeaning`, the function of F3 and F4. Its result also tells if the step is pasted, because a
  paste of equal content changes nothing but is not refused. Two starts are equal if their distance is less than
  0.000002 beats: a step that goes to a different step and back can get a very small rounding error.
- `countEvents` counts the hits of all notes of the part, also after the end of the track, and without the cut at the
  end. A longer track, a mute or an exchange of steps thus never fails at this limit. If a part from a file already has
  more events, the user can still make them fewer. `resetNotes` never fails: `buildPattern` then stops at the limit.

**History.** `core/src/edit_history.h` has two lists, for undo and for redo. An entry is one of these:

| Entry | Undo and redo |
|---|---|
| Track id, version number and `PatternData` | Exchanges the data with the version |
| The global length | Exchanges the value |
| A removed track, in the place of `Impl::removed` | Undo restores it as `undoRemove` does today. Redo removes it again |

- Undo takes the newest entry that is usable. An entry is usable if its track exists and its version is current, or if a
  slot is free for a removed track. Other entries stay in the list, for example until the user selects their version.
- Changes with the same `gesture` number (not 0) as the newest entry make no new entry. The interface gives a new number
  to each drag, to each typed value and to each movement of the wheel. A pause of 500 ms, a key, a click or a loss of
  the focus ends a movement of the wheel.
- If a gesture comes back to its start, its entry goes away, and the version is as before the gesture. The redo list
  stays empty.
- Redo of a removal gives back no track, because the track is not in the session any more.
- A new entry clears the redo list. After 100 entries, the oldest one goes. 16 removed tracks at most stay, as today.
- The button on "Add track" restores the last removed track, also if newer entries exist, and removes its entry.

**Generations.** An edit changes the version that is current at that moment. A generation that runs continues, and its
result becomes a new version. The old version keeps the edits. During the repair of a knob (K7), `edits` differs from
`FirstVersion::edits`, so the repaired part goes only into the list, as today. An undo is also an edit. The wait for the
start of the loop (`isLoopStartNear`, `loopSeconds`) uses the played length of the track. A new version with
new notes has no `modelNotes`. If the new version keeps the notes of its source (F4, or a patch from F3), it also gets
the `modelNotes` of the source, so "Reset notes" continues to work.

### Check and processor load

- `Timeline` in [PartCheck.cpp](../../backends/csound/src/PartCheck.cpp) uses `buildPattern` with the own length of the
  part (`sessionBars` 8), with retrigs and shifts, but without mutes and conditions. Notes after the end do not count.
  An excerpt still has two bars. A track that ends earlier repeats in the excerpt. If a shift moves the first note
  into the second pass of the track, the excerpt starts there.
- The check does not use step values. `measureCpuLoad` uses them, because they can increase the load. It also ignores
  mutes and conditions, so all steps with values act.
- After an edit, the instrument, the gain and the sound continue without a check. The known load of the version gets the
  mark "old", so that the next reload measures again. 2 seconds after the last edit, `update` starts one load job with
  `measureLoad`. Its result writes only `TrackState::loads` and the message of the track, and the controller drops its
  instrument. A new edit cancels the job. The controller starts no job while the track loads, has a change or is
  stopped. It then keeps the time and starts the job later. A reload in the meantime measures the load, so it replaces
  the job, with the same result: the track plays on, also above 100 percent, and gets the message. The same rule applies
  if the user selects a different version before the job and then comes back, and to a duplicate. A version that did not
  play before the edit has the normal limits. If the job fails, the track plays on with a message, and the known load
  stays "old".
- If the new load is more than 100 percent, or its peak is above the limit of `apply`, the track gets its message and
  plays on: `After your changes, the track needs 120 percent of the processor time. The audio can have breaks. Use
  fewer notes or slower retrigs.` The number is the average, or the peak if only the peak is too high. The message is
  in the place of the common message about a high load. It also replaces the message of an older failure, for example of
  a pasted text. It goes away with the next good measurement, with a different version, or when the user clears the
  messages. The overload protection stays the last protection.
- `CsoundInstrument::warmUp` uses the events of `buildPattern` for `estimatePolyphony`, with one loop over the sorted
  events. It counts the repeats of a short track, and also the muted steps and the steps with a condition, because they
  can sound at any time. The warm-up itself plays the notes of the part. A part without notes warms up 16 voices with
  the note 60, so that the first note of the user is safe (H7).
- The estimate is large for a dense retrig, because each hit counts with a release of 2 seconds. It must not decide if a
  part loads. For this reason, `warmUp` measures the memory of the first voice. The voices then fill three quarters of
  the arena at most, but there are 16 voices at least. A note that needs one more voice takes it from the rest.

### Interface

| File in `app/src/ui` | Work |
|---|---|
| `StepSequencer.h`, `.cpp` (new) | The component below the pads: `PageStrip` (a `BarStrip` with numbers), Follow, length, Reset notes, Hide, and `SequencerStrip`, a `CellStrip` with keys and drag |
| `StepText.h`, `.cpp` (new) | The list of the drums, the names of the notes, and the text of a step for a screen reader |
| `StepPage.h`, `.cpp` (new) | The page "Step" of the side panel. It sends all edits through `TrackActions::editPattern` |
| `NotePicker.h`, `.cpp` (new) | `NoteKeyboard` and `DrumList`, with the common cursor, keys and clicks |
| `NoteList.h`, `.cpp` (new) | The rows of the notes of a step |
| `NumberField.h`, `.cpp` (new) | A number that the user drags, moves with keys or types: velocity, length, percent, A and B |
| `ChoiceBox.h` (new) | A list for the retrig, the condition and the number of pages, and for the scale and the bars in the header. JUCE tells a choice later, and an update of the view before that does not take the choice back |
| `ValueControl` | One movement of the wheel is one gesture. A control with full steps moves at least one step with Shift and an arrow key. After a movement, the control shows the newest value of the view |
| `SidePanel` | Shows one of two pages. `Content::layout` gives the position of the knobs to `StepPage`. The Tab key scrolls the panel and the list to the control with the focus |
| `KnobControl` | The mode "step" with an optional value, the button Reset and no lock. The diamond for step values |
| `CellStrip` | `StepStrip` gets the end of the track. `BarStrip` shows the pages. In their texts, "bar" becomes "page" |
| `TrackView` | `playedSteps` and `pages` for each track. `SessionView::sequencer` has the notes with their sounding pitches, the mutes, the step settings and the version of the selected track |
| `TrackActions` | `selectedStep`, `selectStep`, `undo`, `redo`, `copyStep`, `pasteStep`. It has the copy of a step, because it lives as long as the window. The edits of the notes and the steps go through `editPattern`, and never through `connectGesture`. It uses `editParameter`, and `markProjectChanged` only after a real change. An edit from the view of a different session does nothing |
| `PluginEditor`, `PadGrid`, `TrackPad` | `showPlayback` gives the beat, not a step. Each track calculates `floor(beat * 4) mod playedSteps` |
| `PluginEditor` | Command+Z, Shift+Command+Z, Command+C and Command+V in all places except the steps. A text field with the focus keeps them |
| `HeaderBar` | The list "Bars" |

**Layout.** The sequencer has the width of the pads. A gap of 8 pixels is above it. The height depends on the height of
the area below the header and the notice bar:

| Window | Area | Width | Form | Height | Pads |
|---|---|---|---|---|---|
| 800 x 512 | 422 | 486 | compact, below 510 | 76: margins 4, head 20, gap 4, steps 44 | 338, one full row of 192, the rest scrolls |
| 1180 x 756 | 666 | 804 | normal | 112: margins 8, head 28, gap 4, steps 64 | 546, two rows of 270 |
| 1600 x 1024 | 968 | 1172 | large, from 900 | 146: margins 8, head 28, gap 4, steps 98 | 814, two rows of 400 |
| each | | | hidden | 20: only the button `Show sequencer` | at 800 x 512: 394, two rows of 194 |

A step is 29, 49 or 72 pixels wide. The head has from the left: the track number (20), the pages (112 for 4 or 8 pages),
Follow (52), the length (104), Reset notes (84), and at the right end Hide (44). With gaps of 8, this is 456 of 470
pixels in the smallest window. The normal and the large form use the same widths. With 1 to 3 pages, the buttons of the
pages keep their width of 28 pixels, and the rest of the place stays empty.

The page "Step" keeps the title row, the message and the position of the knobs from the page "Track". Between them there
are at least 164 pixels: row 1 (20), gap 4, keyboard or drums (48), gap 4, list (88: four rows, more rows scroll). Below
the knobs, the four rows Shift, Retrig, Fade and Condition have 20 pixels each with gaps of 4. In a small window, the
page scrolls, as the page "Track" does today. The keyboard has 14 white keys of 15 pixels at the smallest width. The
drum list has 6 columns and up to 3 rows. The rows of F2, F4 and F5 make the list higher.

**Look of a step.** Colour is never the only signal (U6):

| State | Shape and colour |
|---|---|
| Empty | Flat line of 3 pixels in the slot colour, alpha 0.22, on each fourth step 0.4 |
| Notes | Filled bar in the slot colour. The height is the largest velocity. More than one note: the number at the top left, on a dark area |
| Muted | The bar as an outline |
| Step value | Diamond of 7 pixels at the top right in `theme::text`. Muted: an outline. Without a note: only the diamond and the flat line. If the number of the notes needs the place, the diamond is below the number |
| Retrig, condition, shift | A row at the bottom: letter `R`, sign `?`, arrow to the left or to the right |
| After the end | All shapes at alpha 0.35, with a diagonal line. The first such step has a thick line at its left side |
| Plays | Bar of 3 pixels in `theme::text` at the top edge |
| Selected | Frame of 2 pixels in the slot colour and a small triangle at the bottom |
| Keyboard focus | Frame of 1.5 pixels in `theme::accent` outside the other shapes |

**Keys of the sequencer.** Other keys go to the editor and then to the host. A key of this table does not go to the
host, also if it has no effect at this step. If not, Delete on an empty step would remove something in the project of
the host. The only exception is Escape without a selection. The keys act on the step at the cursor. Page Up, Page Down
and Escape work in each part of the sequencer, the others only in the steps.

| Key | Action |
|---|---|
| Left, Right | The step before or after, also on the next page. The selection moves with it, but does not add a note |
| Return | The same as a click |
| Delete, Backspace | Removes the notes of the step |
| Command+Left, Command+Right | Moves the step by one step, as a drag does, also to the next page |
| Command+C, Command+V | Copies the step, pastes the copy on the step. See [Copy and paste a step](#copy-and-paste-a-step) |
| Page Up, Page Down | The page before or after, and Follow goes off |
| Escape | Ends the selection |

On the keyboard and in the drum list, the arrow keys move the cursor and Return changes the note. Up and Down move by
one octave on the keyboard. Checkboxes and buttons use Return. Space stays the key of the transport.

**Screen reader.** The strip has the title `Steps of track 3` and the state of the step at the cursor, in this order:

```
step 5, page 1, 2 notes, D#3 and G3, on, 1 knob value, retrig 1/32, condition 50 percent, shift -25 percent, selected
step 6, page 1, no note
step 13, page 1, 1 note, C3, off, after the end of the track
```

The number of a step counts from the start of the track: the first step of page 2 is `step 17, page 2`. A step without a
note says `on` or `off` only if it has a setting or a mute. In a part without pitches, the names of the drum list are in
the place of the notes, for example `Kick`.

A step with an inverted condition says `condition not 50 percent`, `condition not 1 of 4` or `condition not first
cycle`. The other titles are `Pages of track 3`, `Follow the playing page`, `Steps that play`, `Steps of all pages`,
`Notes of step 5`, `Velocity of D#3`, `Length of D#3`, `Cutoff of step 5`, `Shift of step 5`, `Retrig of step 5` and
`Condition of step 5`. With F7, the step also tells the knob pages with a value (`1 knob value, Filter`), and a large
knob tells its knob page (`Cutoff of step 5, Filter`). Names of notes use the rule of `noteWithOctave`: 60 is C4.

Before the page "Step" shows a different step, track or version, open drags and value fields end (`cancelInteraction`).
If a control with the keyboard focus goes away or gets disabled, a control beside it gets the focus. If the page changes
while a knob has the focus, the knob at the same place gets it. `PluginEditor::setContentAccessible` includes the
sequencer.

## Limits and errors

| Case | Result |
|---|---|
| 400 notes, also with hidden notes | `addNote` refuses with the message. Copied pages that do not fit stay empty |
| More than 4096 events | `setRetrig` and `addNote` refuse with the message about the retrig. Copied pages that do not fit stay empty. `buildPattern` stops at the limit for a part from a file |
| All notes of a part are gone | The track is silent and keeps its sound. The session opens again. "Copy track" gives a text that GrooveLM refuses to paste, as today |
| Step 0 with a negative shift and `1ST` | Without a retrig it never sounds, because no cycle is before cycle 0 |
| The host starts or jumps to the middle of the song | Same notes, conditions and step values as in continuous playback. Notes that started before the jump do not sound, as today |
| A host loop that is shorter than the common cycle of the tracks | Each repeat of the host loop is the same. Not all combinations of the tracks occur |
| A host loop that does not have full cycles of the track, with a shifted step at its start or its end | A note before the start of the loop stops at the end of the loop. A note that a shift moves from the last step to after the end of the loop does not sound |
| A duplicate of a track | It has a new id, so its probabilities have a different sequence |
| The version changes while the user drags | The drag ends. `editPattern` ignores a version that is not current |
| A different session opens while the user drags or types | The drag and the value field end, also if the track and the version have the same numbers. This applies to the sequencer, both pages of the side panel, the pads and the tempo in the header. A prompt that the old session did not get yet goes away |
| The user takes back a change during a drag | The step keeps the old value. If the drag continues, this is a new change. After the drag, the control shows the value of the step |
| More than 64 voices, or 128 events in one frame | Csound stops the oldest voices or drops events, as today |
| An older GrooveLM opens a new file | The message of [SessionCodec.cpp](../../core/src/SessionCodec.cpp): "A newer version of GrooveLM made this session. Update GrooveLM to open it." |
| The edited part needs more than 100 percent when the session opens | It does not play, with the message of today (Q9) |
| The current version belongs to a different backend | Edits work and stay silent |

## Changes of requirements

| Id or text | Change |
|---|---|
| T6 | Old rule: a part repeats or is cut to the loop of the session. New rule: each track repeats its own length, limited by the global length |
| T8 | A muted step also has no retrig and no step values. The sequencer has the same mute as the pad |
| T2 | Undo of a removed track is a part of the common history, with redo |
| G3, G4 | The request names the global length. An answer has 4 bars at most, and no step settings |
| G5, G8 | The check uses the own length of the part with its repeats and retrigs |
| K4, K5 | A step value does not lock a knob and is not a parameter of the host |
| K7 | The repaired part waits for the start of the track, not of the session |
| H2, H3, H7 | Also for step values, retrigs and conditions |
| D4, H6 | The session format has the version 2 and reads the version 1 |
| B1 to B10 | The contract has step values in `RenderBlock` |
| U2, U4, U6, U8 | Pages on the pads, the page "Step", keys and names of the sequencer, the layout for three sizes |
| [architecture.md](../architecture.md) | "Time" (free repeat, step values), "Generation" (start of the track), "Checks before a part plays", "Limits for processor time" (4096 events, measurement after an edit), "Session state" (version 2, history) |
| Comments | `buildPattern`, `RenderBlock`, `parsePart`, `SessionController::generate`, `OfflineOptions::bars` |

## Tests

| File | Tests |
|---|---|
| `tests/core/sequencer_test.cpp` | Lengths of 1, 12, 24, 48 and 63 steps for 20 cycles with random block sizes: the same notes as a list that the test calculates. Replace the two T6 tests about "shorter" and "longer" |
| | Old parts of 1, 2, 4 and 8 bars in sessions of 1, 2, 4 and 8 bars give the same note events as a copy of the old `buildPattern` in the test |
| | Shift: step 0 with -0.25 sounds at the end of each cycle, but not before beat 0. The last step with 0.5 and a late note sounds in the next cycle |
| | Retrig: the hits, lengths and velocities of all eight rates; the end of the track; two notes in one step; the limit of 4096 |
| | Conditions: the eight numbers of the example; A:B and 1ST for 16 cycles; each inverted result is the opposite; a chance of 25 percent for 16 tracks, 64 steps and 64 cycles is between 24 and 26.5 percent |
| | `stepValuesAt` for each sixteenth of 20 cycles is equal to the state of continuous playback, with random conditions, mutes and shifts. A value with the condition 1:8 on the only active step acts for 8 cycles. A value with `1ST` ends after 8 track lengths |
| `tests/core/pattern_edit_test.cpp` (new) | Each function, with undo by equality. Exchange of two steps with notes, mutes and settings. Copy of pages for 1 to 2, 1 to 4, 2 to 3 pages. 12 / 16 and back loses nothing. Note 401. Two equal pitches in one step. A pitch edit with a different scale keeps all other sounding pitches, for a scale of 7 and of 5 notes |
| | Copy and paste of a step: the complete content with the offset of a note, an empty step, equal content, also after a paste to a different step and back, a part and a session with a different scale, a copy that does not depend on the scale of the session, pitches and drums, each part of the meaning of a knob, a different number of knobs, 400 notes, 4096 events, and a note at the edge of its step |
| `tests/core/part_json_test.cpp`, `session_codec_test.cpp` | Round trip of all new members with random values. Bad and duplicate settings. Notes after the end stay. An answer of a model with `steps` and `stepSettings` ignores them. Version 1 gives `min(part.bars, session.bars) * 16`. Version 3 gives the message |
| `tests/core/session_controller_test.cpp` | Edits keep the instrument and do not change `versionChanges`. Undo and redo across tracks, versions and a removed track. One entry for one gesture, and none for a gesture that comes back to its start. "Reset notes". An edit during a generation and during a repair (K7). The measurement 2 seconds after an edit with the test clock. A paste is one change, and "Reset notes" takes back its notes. `setBars(3)` works, `setBars(8)` does not |
| `tests/core/generation_prompt_test.cpp`, `generation_test.cpp` | The request in an old session with 8 bars names 4 bars. A result after an edit is a new version without `modelNotes`, and the version before keeps the edit |
| `tests/core/engine_test.cpp`, `engine_realtime_test.cpp` | Step values with blocks of 1, 17, 480 and 512 samples, a host loop, a jump, a stop and a reset. An early note in a host loop with full cycles. A tail keeps its last step values. No allocation with 4096 events, a track of one step and an edit in each block |
| `tests/csound/instrument_test.cpp` | A note at sample 17 of a frame reads the exact step value in `iK1` and in `kK1`. In a note that sounds, `kK1` has more than 99 percent of the change after 20 ms. The output does not depend on the block size. A reset gives the same samples |
| `tests/csound/check_test.cpp`, `realtime_test.cpp` | A part of 12 steps repeats in the check. A retrig increases the load. Notes after the end do not count. A knob with step values on all steps is still audible for K7. A part without notes plays new notes without a call of the system allocator |
| `tests/csound/internals_test.cpp` | The load makes 16 voices for a part without notes, and enough voices for the repeats of a short track and for muted steps. A part whose estimated voices are larger than the arena loads |
| `tests/integration/render_test.cpp` | `session-v1.octet` (new, in the same folder, a copy of the present `default.groovelm`) gives the same samples as the new `default.groovelm`. Two renders with probabilities are equal |
| `app/tests/SequencerTests.cpp` (new, add it to `app/CMakeLists.txt`) | Click on an empty step, on a selected step and on a step after the end. Delete, Return, arrows, Escape. A drag onto a step with content. A large knob in step mode sends no gesture, does not lock and does not move the parameter. The playhead of tracks with 12 and 16 steps. The keyboard, the drum list, the length, Follow and Hide. The knobs have the same bounds on both pages. A press while the page or the length changes, or while a key changes the step. A different session. No overlap at the three sizes. The three texts for the screen reader |
| `app/tests/StepPageTests.cpp` (new) | The page "Step": all its controls, the limits, one undo for one drag and for one movement of the wheel, an undo during a drag, an update before the choice in a list, the marks of the keyboard, the refused retrig, the focus, the Tab key, and the bounds at the three sizes |
| `app/tests/StepCopyTests.cpp` (new) | Command+C and Command+V with the focus in the steps, on the page "Step", on a pad and in a text field, with a hidden sequencer, without a step and without a copy. A step after the end, a different page, track, version and session, equal and different knobs, pitches and drums, undo, a new scale after the copy, a paste while the user holds the mouse button, and the texts for the screen reader |
| `app/tests/EditorTests.cpp`, `ProcessorTests.cpp` | Command+Z after an edit and a removal, in both orders. A drag and a value field on the page "Track" and on a pad end when a session with the same tracks opens. An update of the header before the choice in a list. A drag of the tempo, its value field and a text in the prompt field do not change a session that opens in the meantime. The present tests of the pads pass. An edit marks the project as changed (H6) |

`octet_ui_snapshot` gets the scenes `sequencer`, `sequencer-end` (the page with the end of the track, and a selected
step after it), `sequencer-old-session`, `sequencer-hidden`, `sequencer-empty`, `sequencer-drag` (the target of a drag)
and `sequencer-values` (the diamonds on the page "Track"). The page "Step" has `sequencer-step`,
`sequencer-step-settings` (the lower part in the smallest window), `sequencer-step-ratio` (many notes),
`sequencer-step-empty`, `sequencer-step-message` and `sequencer-drums`.

## Work steps

All steps are ready.

Part 1: data and engine. After these steps, the interface looks as before, except for the length of a pad.

1. Add the types, the limits and the format version 2 with all its members. Read the version 1. Write
   `examples/default.groovelm` again and add `session-v1.octet`. The list "Bars" gets 3 and shows 8 only for old
   sessions.
2. Add `playedSteps`, `stepOf` and `makeNoteCycle`. Let `buildPattern` use the played length. Give the beat to the pads.
   Use the length of the track in `isLoopStartNear`. Let `partSession` of `octet_render` make its session with
   `replaceSession`, because `setBars` refuses 8.
3. Use the real length and the repeats in the check. Correct the length in the request and in `makeCode`.
4. Add `PatternEdit`, `editPattern` and `modelNotes`. Move `toggleStep` to it.
5. Add the history with redo. Move the removal of tracks and the global length to it.
6. Add shifts and retrigs to `buildPattern` and to the check.
7. Add conditions.
8. Add step values to the contract, the engine, Csound and `FakeInstrument` in one change.
9. Add the measurement after an edit and the warm-up without notes.

Part 2: interface. It starts after F2, F3 and F4.

10. Add `SessionView::sequencer` and a `StepSequencer` that only shows: pages, Follow, playhead, the four forms.
11. Add the selection, the click, the keys, the drag, Reset notes, undo and redo.
12. Add the length control and the copy of pages.
13. Add the page "Step" with Step on, the keyboard, the drum list and the list of notes.
14. Add the step mode of the large knobs and the diamond on the other knobs.
15. Add Shift, Retrig, Fade and Condition.
16. Add the pictures, then correct status.md, architecture.md and features.md.
17. Add copy and paste of a step.

## Not in this version

- The conditions FILL, PRE and NEI, swing, slide between step values, and a speed for each track.
- A common restart of the tracks, copy and paste of several steps at the same time, and a drag to a different page. The
  keys can cross a page.
- Live recording, MIDI input and a sound when the user clicks a key.
- A piano roll, and a control for the exact start of one note in a step. Such starts from a model stay.
- Undo for the knobs, the mix, the prompt and new versions.
- Step settings from the model. A master length for a recording without a break: F1 records full bars only.

## To examine first

| Fact that is not verified | How to examine it |
|---|---|
| The half time of 2 ms for a step value gives no click and is fast enough | Measured and decided, see [The half time of a step value](#the-half-time-of-a-step-value): the half time stays 2 ms, and the filter `zdf_2pole` replaces the `butter` filters where the cutoff moves. Open: the owner listens to all examples with alternating minimum and maximum values. The points under "What stays" in that section are the most important |
| New notes after a load without notes, and dense retrigs, stay in the arena of 64 MB | Verified. "Grain cloud" used 10.7 MB after the load without notes, and 42.0 MB after 64 voices and 2048 notes at retrig speed. All other examples used 10.3 MB at most. `realtime_test.cpp` plays 64 voices in each example without a call of the system allocator |
| 4096 events do not make an edit slow | Verified on an Apple M5 Max. An edit without step values took 0.1 ms on average, and 0.8 ms at most. `buildPattern` and `setProgram` with 4096 events, 64 conditions and 64 changes took 0.05 ms on average, and 0.09 ms at most in 2000 calls. The limit is 5 ms |
| The search through 8 track lengths is short on the audio thread | Verified on an Apple M5 Max. With 64 steps that all have a false condition, one call took 0.6 microseconds on average, and 6.4 at most in 20000 calls. The limit is 1 percent of a block of 64 samples, which is 13.3 microseconds at 48 kHz |
| Hosts give Command+Z, Shift+Command+Z, Command+C and Command+V to the editor | Test in Logic Pro and in one VST3 host. If a host keeps the keys for undo, only its own undo works there, and GrooveLM needs two buttons |
| The measurement after an edit does not disturb: the header shows "Engine: working" for its time | Look at the header while you edit "Grain cloud" |
| The Tab key goes from the pads to the sequencer and then to the side panel | Verified by a test. `PluginEditor` sets explicit orders, because without them the side panel comes before the sequencer |
| The calculated sizes fit the texts at 800 x 512 | Verified with the pictures of the sequencer and of the page "Step". A test finds no overlap at the three sizes, also with the rows of F4 and with a message |
| Many notes do not make the interface slow | Verified on an Apple M5 Max with 16 tracks of 400 notes, also with all 400 notes in one step. An update of the side panel took 0.7 ms at most, an update of the sequencer 0.2 ms, and a complete picture of the side panel 1.4 ms on average |
| Free repeats, host loops and recorded automation together with step values work in a DAW | Test by hand in the two hosts from above |
| A screen reader reads the changing title of the strip | Test with VoiceOver, also the keyboard and the drum list of the page "Step". This test of U6 is still open |

### The half time of a step value

The measurement played each example for 4 seconds of 120 BPM steps at 48 kHz. One knob changed between its minimum and
its maximum at each sixteenth. The table gives the largest jump between two samples, divided by the largest jump with a
fixed minimum or maximum. A number near 1 means that the changes add no click.

| Knob | 1 ms | 2 ms | 5 ms | 20 ms |
|---|---|---|---|---|
| "Grain cloud", Tone, with `butterlp` | 167 | 67 | 17 | 2.2 |
| "Grain cloud", Tone, now | 1.0 | 1.0 | 1.0 | 1.0 |
| "Grain cloud", Grain size | 3.0 | 2.0 | 1.8 | 2.2 |
| "Wood harp", Bright, with `butterlp` | 4.8 | 2.0 | 0.6 | 0.7 |
| "Wood harp", Bright, now | 0.3 | 0.5 | 0.6 | 0.7 |
| "House kit", Drive | 1.1 | 1.1 | 1.0 | 1.0 |
| The 20 other knobs of the examples | 1.0 at most | 1.0 at most | 1.0 at most | 1.0 at most |
| Test part: level of a sine of 100 Hz | 4.4 | 4.0 | 2.6 | 1.0 |

**The cause.** With `butterlp aL, kK4`, the Tone of "Grain cloud" gave a loud click: at 2 ms, the peak was 3.6 in place
of 0.41. The memory of this filter has large values at a low cutoff, and a fast increase of the cutoff multiplies them.
`butterhp`, `butterbp`, `butterbr` and `skf` have the same fault.

**The decision of the owner.** The half time stays 2 ms, and the engine does not change. Where a knob or another moving
value sets the cutoff, the examples and the recipes use `zdf_2pole` with a `k` value and the q 0.7071. The `butter`
filters stay where the cutoff is fixed. The list of opcodes gives the same rule to the model.

A cutoff at the audio rate, `butterlp aL, a(kK4)`, is not sufficient. It leaves a loud pulse for low notes, because the
memory of the filter still needs time to follow.

This table has the largest factors at 2 ms, with the own notes and with long notes from MIDI 36 to 84, and with changes
at each sixteenth and each eighth. The peak is also a factor: the largest sample, divided by the largest sample with a
fixed knob.

| Part and knob | Jump with `butter` | Jump now | Peak with `butter` | Peak now |
|---|---|---|---|---|
| "Grain cloud", Tone | 1113 | 5.0 | 23 | 1.0 |
| "Grain pad", Tone | 1133 | 3.0 | 23 | 1.0 |
| "Flute", Tone | 98 | 1.0 | 10 | 1.0 |
| "Bowed string", Tone | 34 | 1.1 | 4.9 | 1.1 |
| "Wood harp", Bright | 4.3 | 1.0 | 4.6 | 1.0 |
| "Plucked string", Bright | 5.6 | 1.0 | 5.7 | 1.0 |
| "Steam", Tone (noise hides the jump) | 1.0 | 1.0 | 2.2 | 1.0 |
| "Kit", Hats (noise hides the jump) | 0.9 | 0.9 | 1.0 | 1.0 |

The loud click is gone: the peak stays the same. The factor of 5 at MIDI 36 is a quiet tick, see "What stays".

**The same sound.** With a fixed knob, the difference to the `butter` filter is 101 dB or more below the sound at 44.1,
48 and 96 kHz, with each knob at both ends. The load is almost the same: at 48 kHz, each part needs at most 0.03 percent
of one core more.

"Steam" is a band-pass, and there the two filters are not fully equal at a high cutoff. At the starting value, each
third octave differs by 0.14 dB at most. With the Tone at its maximum, the sound is 1.2 dB quieter at 16 kHz.
`butterbp` with `a()` gives the exact sound, but then a model can copy the bad form.

**The other filters.** This table has a triangle at MIDI 33 through one filter in the voice, with a knob from 80 to
2500 Hz (from 200 Hz for `tbvcf`).

| Filter | Jump | Peak |
|---|---|---|
| `butterlp` with `k` | 5300 | 31 |
| `butterlp` with `a()` | 160 | 21 |
| `zdf_2pole` with `k`, q 0.7071 | 4.3 | 0.9 |
| `zdf_2pole` with `k`, high-pass, q 0.7071 | 2.6 | 1.0 |
| `zdf_2pole` with `k`, band-pass, q 5 | 5.6 | 1.0 |
| `skf` with `a()`, resonance 1.2 | 120 | 18 |
| `eqfil` with `k`, bandwidth 300 Hz, gain 3 | 50 | 2.6 |
| `pareq` with `k`, gain 3, q 1 | 1.8 | 1.0 |
| `tbvcf` with `k` | 52 | 0.9 |
| `tbvcf` with `a()` | 1.9 | 0.9 |
| `streson` with `k`, feedback 0.9 | 140 | 1.2 |

- The list of opcodes permits `skf` and `eqfil` only for a fixed frequency, and tells the model to write `a(kcut)` for
  `tbvcf`. It has no warning for `streson`.
- `tone`, `moogladder`, `lpf18`, `K35_lpf`, `diode_ladder`, `bqrez`, `rezzy`, `lowpass2` and `rbjeq` give no loud click
  with a `k` value in this range. A larger range gives larger jumps with all filters: with a knob from 80 to 10000 Hz,
  `zdf_2pole` gives 22 and `moogladder` with the resonance 0.95 gives 27. The peak stays the same.
- `moogvcf` is as good only up to the resonance 0.8. With 0.9, it starts to whistle at a cutoff of some kHz, also if
  the cutoff is fixed. With a knob from 80 to 10000 Hz, the jump is 65 and the peak 1.9. So the list of opcodes permits
  0.8 at most.
- The band-pass and the notch of `zdf_2pole` need a fixed q. A knob that changes the q from 0.5 to 20 gave a jump of 16
  to 18 with a bass. For this reason, the list of opcodes asks for a plain number.

**What stays.**

- Parts that exist already, or parts that a model writes against the rule, can click.
- The Tone of "Grain cloud" and "Grain pad" gives a short, quiet tick with low notes. A `k` value changes the cutoff
  only once in 32 samples, so a fast change has few steps. This table has the level above 3 kHz in 5 ms, relative to
  the peak, at 48 kHz:

  | Part and note | Fixed knob, maximum | Fast steps | Fast steps with `a(kK4)` in `zdf_2pole` |
  |---|---|---|---|
  | "Grain cloud", MIDI 33 | -81 dB | -45 dB | -63 dB |
  | "Grain cloud", MIDI 48 | -72 dB | -41 dB | -56 dB |
  | "Grain cloud", MIDI 60 | -51 dB | -46 dB | -51 dB |
  | "Grain pad", MIDI 33 | -77 dB | -46 dB | -65 dB |
  | "Grain pad", MIDI 48 | -78 dB | -48 dB | -63 dB |
  | "Grain pad", MIDI 60 | -54 dB | -44 dB | -54 dB |

  With `butterlp`, "Grain cloud" gave -5 to -1 dB. If the owner hears the tick, `a(kK4)` in `zdf_2pole` is an option
  for these two parts.
- If a step sets a dark value and starts a note, the attack still has some of the bright sound of the step before it,
  because the knob needs some milliseconds. With Bright from its maximum to its minimum, the first 50 ms of the note
  have a larger peak than the same note with a fixed dark knob. At 48 kHz, the factor is 4 to 12 for "Plucked string",
  and 2 to 6 for "Wood harp". The filter is not the cause: `butterlp` gave almost the same values.
