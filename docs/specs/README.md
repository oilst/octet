# Specs of the planned features

Each spec tells what a feature does, how it fits in the code, and how to test it. [Planned features](../features.md) has
the list and the state.

| Feature | Spec |
|---|---|
| F1 | [Record to a WAV file](F1-record.md) |
| F2 | [Match the harmony of the other tracks](F2-match-harmony.md) |
| F3 | [Store a track as a preset](F3-presets.md) |
| F4 | [Adapt the current sound](F4-adapt.md) |
| F5 | [Use an audio file in the prompt](F5-audio-prompt.md) |
| F6 | [Step sequencer for the active track](F6-sequencer.md) |
| F7 | [Four knob pages for each sound](F7-knob-pages.md) |
| F8 | [Sound modules as opcodes](F8-sound-modules.md) |
| F9 | [Teach the model to use the sound modules](F9-module-instructions.md) |
| F10 | [More sound modules](F10-more-modules.md), with [the text for the model](F10-model-text.md) |
| F11 | [Remove the companion app](F11-remove-companion.md) |
| F12 | [Explain sound design and composition](F12-explain.md) |
| F13 | [Debug panel](F13-debug-panel.md) |
| F14 | [Track description only on hover](F14-description-on-hover.md) |

This page has the rules that more than one feature uses. If a spec and this page do not agree, this page is correct.

## Order of the work

1. F1. It does not depend on the other features.
2. F6, the data and the engine. F2, F3 and F4 use its notes, its lengths and its file format.
3. F2 and F4 together. They change the same request and the same part of the interface.
4. F3.
5. F6, the interface.
6. F5. It has the largest unknown parts. All parts are built, and the owner still has to start its tests with real
   models.
7. F7. It changes the number of knobs in all parts of GrooveLM, so it comes after the features that use four knobs. All
   parts are built, and the owner still has to start its tests with real models.
   F7 also has the [rule](F7-knob-pages.md#together-with-f8-and-f9) for the examples of F7 and F9 together.

F8 and F9 do not depend on the steps above. F8 comes first, and F9 can start after step 2 of F8.

The order of the next features is F11, F14, F13, F12, F10. F12 uses the log of F13 and the place that F14 does not change.
F10 adds its modules to the table of F12.

Before step 3, draw one layout for all features at 800 x 512, 1180 x 756 and 1600 x 1024 pixels.

## Words

| Word | Meaning |
|---|---|
| Patch | The sound of a part: the code, the backend and the knobs. With F7, a new patch has 16 knobs. A patch from before F7 has 4 |
| Composition | The notes of a part with their scale, the pitched flag, the length, the muted steps, the retrigs, the conditions and the shifts. Step values are not in it |
| Global length | The length in the header: `Session::bars`. It is the maximum for each track |
| Track length | The number of steps that a track plays before it repeats |
| Page | 16 steps of a track |
| Knob page | Four of the 16 knobs of a sound: Texture, Shape, Effects or Filter (F7). Always write both words, because "page" alone means 16 steps |
| Step value | The value of a knob on one step. Elektron says "parameter lock". GrooveLM does not, because a locked knob already has a different meaning (K4) |
| Step settings | The shift, the retrig, the condition and the step values of one step |
| Active step | A step that is not muted, whose condition is true in this cycle, and that has a note or a step value |
| Cycle | One pass of a track through its own length. The first cycle of the song has the number 0 |

## Data of a part

F6 adds these members to `Part`. The other features use them.

| Member | Meaning |
|---|---|
| `steps` | The track length: 1 to 64. A part from an old session can have 128 |
| `bars` | The number of pages: 1 to 4, or 8 in an old session. `steps` is not more than `bars * 16` |
| `notes` | As today. This list is the only source of the notes. A step shows each note with `floor(start * 4 + 1e-6)` equal to the step |
| `mutedSteps` | As today (T8) |
| `stepSettings` | A sorted list. It has only the steps that have a setting |

One entry of `stepSettings` has these members:

| Member | Meaning |
|---|---|
| `step` | The number of the step, from 0 |
| `shift` | -0.5 to 0.5 steps. It moves all notes, the retrig and the step values of the step. The notes keep their `start` |
| `retrig` | Optional: the rate, the length in steps and the velocity fade |
| `condition` | Optional: the kind, its numbers and the inverted flag |
| `values` | For each knob of the part (4, or 16 with F7) an optional value in the unit of the knob |

Rules:

- The played length of a track is the smaller value of `steps` and `Session::bars * 16`. A smaller global length does
  not change `steps`, so the hidden steps come back later.
- Notes and settings after the end stay in the data. The reader must not remove them.
- Each track repeats freely from beat 0 of the song. There is no common restart.
- A step value acts until the next active step of the track. To find it after a jump, GrooveLM looks back through 8
  track lengths at most.
- A bar is always 4 beats. If the tracks have different lengths, a recording of full bars does not always loop without a
  break.
- Everything that a track plays is a function of the song position (H2). Two renders of the same position give the same
  samples (H3), also with a probability.
- `TrackVersion` keeps the notes of the model in an optional member after the first change of a note. "Reset notes" uses
  them.

## Notes that the model sees

F2 and F4 use one pure function in `core`. It gives one cycle of a part:

- with the played length
- without the muted steps
- with the pitches in the scale of the session (T5)
- with the shifts
- without the repeats of the retrigs. A step with a condition counts as a step that plays.

Playback uses the same rules for the length, the mutes, the scale and the shifts.

## Step settings after a change of the sound or the notes

This rule applies to F3, F4 and each generation:

1. If the notes stay the same, the mutes, the shifts, the retrigs and the conditions stay.
2. If the notes are new, they come with their own mutes, shifts, retrigs and conditions, or with none.
3. A knob keeps the step values that the track had only if the notes stay, and if the label, the unit and the range of
   the knob stay the same. With F7, both sounds must also have the same number of knobs.
4. A preset with a patch and a composition, and a pasted part, bring their own step values together with their knobs. If
   a locked knob replaces one of these knobs, rule 3 applies to this knob.
5. The version before does not change.

## File format

- The session format gets the version 2 with F6. GrooveLM reads the versions 1 and 2, and writes the version 2.
- An older GrooveLM refuses the version 2 with a message. It must not open the file, because it would remove notes.
- For version 1, `steps` is the smaller value of `Part::bars` and `Session::bars`, multiplied by 16. An old session
  sounds the same.
- F2, F3 and F4 add only optional members. They do not need a new version.
- The session format gets the version 3 with F7. GrooveLM then reads the versions 1 to 3, and writes the version 3.
- A preset has its own format name and its own version (F3).

## Side panel

The side panel has two pages: "Track" and "Step". The page "Step" shows only while a step is selected (F6). The four
large knobs are at the same place on both pages. With F7, the row of the knob pages is above them on both pages.

The page "Track" has these rows between the prompt field and Generate:

1. The checkbox "Match harmony to existing tracks" (F2).
2. The checkbox "Adapt current sound" (F4), and at the right end the button "Add audio" (F5).
3. The checkbox "Keep composition" (F4). It shows only while "Adapt current sound" is on.
4. The audio file (F5). It has three rows, which show only if the track has a file: the name with the mode, the strip
   for the start, and the state or the destination.

All checkboxes use the same drawing from `OctetLookAndFeel`, with a visible focus (U6).

## Rules for all features

- The audio thread does not allocate, lock, or use files (H7).
- Each change of the saved session goes through `PluginProcessor::editSession`, so that the host knows it (H6). A host
  parameter keeps its present way through `editParameter`. An edit that can have no effect, for example an edit of a
  step (F6), also uses `editParameter`, and then calls `markProjectChanged` only after a real change. The audio file of
  F5 is not in the saved session, so it uses `SessionGate::edit`.
- The user can do each action with the keyboard. Each control has a name for a screen reader. Colour is never the only
  signal (U6).
- Text and code of the user go to a model as JSON text, as data and not as instructions.
- The title, the prompt and the code comments of a pasted part or a preset do not go to a model, because nobody examined
  them for names (G2). The notes, the code without comments and the knob labels can go. A name in a label, in a variable
  or in the speech of an audio file (F5) is thus a known limit. [status.md](../status.md) must tell this.
- The system text and the answer schema stay the same for all requests, so that the cache of the provider works.
- A feature is ready when its tests pass, [status.md](../status.md) and [architecture.md](../architecture.md) are
  correct, `octet_ui_snapshot` shows its interface, and its checkbox in [features.md](../features.md) has a tick.
