# F2: Match the harmony of the other tracks

The [common rules](README.md) apply. The words of this page have the meaning that the common rules give them.

## Goal

A new part must fit the chords and the melodies that already play. Today, the model sees only a summary of each other
track: the title, the number of notes, the lowest note and the highest note. With F2, the request also has the exact
notes of the other pitched tracks that the user hears. The user can turn this off for each track.

## Behaviour

### The checkbox

The side panel has the checkbox **Match harmony to existing tracks** between the prompt field and Generate.

| Property | Value |
|---|---|
| Text | `Match harmony to existing tracks` |
| Accessible name | `Match harmony to existing tracks, track 2` (with the number of the track) |
| Tooltip | `Sends the notes of the other tracks that you hear now to the model, but no drums.` |
| State of a new track, and of a track from an old session | On |
| No track in the side panel | Disabled |
| Keys on the focused checkbox | Return changes the state, as a click does. Space does not: it starts and stops the transport of the standalone app (A1) |

- The state belongs to the track. Generate in the side panel and on the pad both use it. A duplicate has the same state.
- The checkbox stays enabled during a generation, without a model, and if there are no notes to send.
- A click changes only the next request. It does not change the sound, a knob or a version.
- A pasted part, an example or a preset does not change the checkbox.

### Which tracks give their notes

A track gives its notes if all of these conditions are true:

1. It is not the track that the model writes.
2. It has a current version, and this version belongs to the backend of the session.
3. The part has the pitched flag. Drums and sounds without a pitch never give notes.
4. The track is audible.
5. At least one note is left after the muted steps and the notes after the end are removed.

A track is audible if it is not muted, its volume is more than 0, and no track of the session has solo or the track
itself has solo.

| State | Notes go to the model |
|---|---|
| Mute on, also together with solo | No |
| The track that the model writes is the only track with solo | None, because the user hears no other track |
| An empty track is the only track with solo | None, because the engine silences all other tracks |
| Volume is exactly 0 | No. Each higher value counts as audible |
| The transport is stopped | Yes, as if it plays |
| The instrument did not load, or the overload protection stopped it | Yes. The part is still in the session |

Octet reads all of this when it starts to write the request, not when the user clicks Generate. A change of the user
while the model reads the prompt thus counts. A repair (G6, K7) uses the same text as the first request.

All other tracks with a current version keep a summary, as today. The summary of drums has their drum numbers, but no
times.

### The text for the user

`kPrivacyText` changes. The first sentence is then:

> Octet sends your prompts, the code, the knobs and the notes of the tracks, and facts about the session (tempo, scale,
> other tracks) to the provider that you select.

The README gets the same change: "Octet sends your prompts, the code, the knobs and the notes of the tracks, and
facts about the session to the provider." F2 adds one message, for the limit of the notes (see "Limits and errors"). It
adds no question and no new state of a track.

## Decisions

| Decision | Source |
|---|---|
| The checkbox: on by default, for each track, saved in the session | owner |
| Its text is "Match harmony to existing tracks". Reason: the owner wrote "Match harmonic to existing tracks", and this is the correct English form | spec |
| The exact notes of all other pitched tracks that the user can hear. Never drum notes | owner |
| A pasted track gives its notes, but not its title or its prompt. The privacy text names the notes | owner |
| Volume 0 is not audible. Reason: the rule is "what the user can hear", and the engine gives silence at 0 | spec |
| A track that did not load or that was stopped still gives its notes. Reason: this is a fault and not a choice of the user. The request also stays a pure function of the session | spec |
| "Exact notes" are the start, the length and the pitch. The velocity stays out. Reason: it does not change the harmony | spec |
| MIDI numbers and beats, not chord names. Reason: the answer of the model uses the same units, and an analysis of chords can be wrong | spec |
| One pass of a track and the length of the pass, not all repeats. Reason: the text is shorter and complete | spec |
| A limit of 12,000 bytes for all notes together. The track with the longest text loses its notes first. Reason: the largest number of tracks keeps its notes | spec |
| A track gives all of its notes or none. Reason: a cut list shows a wrong harmony | spec |
| The summary also uses the notes that the model sees. Reason: the count and the list of notes must agree | spec |
| The title of a pasted part also stays out if the checkbox is off. Reason: G2 does not depend on the checkbox | spec |
| The file has the member only if the checkbox is off. Reason: `shown` works in the same way, and a session without this choice keeps its text | spec |
| Return and not Space changes the checkbox. Reason: the buttons of the pads and of the side panel do the same | spec |

## Design

### The notes that the model sees

This is the function of the [common rules](README.md#notes-that-the-model-sees). It is in
[Sequencer.h](../../core/include/octet/core/Sequencer.h) and `Sequencer.cpp`, beside `buildPattern`:

```cpp
/// One pass of a part, as the user hears it.
struct NoteCycle {
    std::vector<Note> notes;  // ascending by start; the pitches are in the scale of the session
    double lengthBeats = 0.0; // the track repeats after this number of beats
};
NoteCycle makeNoteCycle(const Part&, const Scale& sessionScale, int sessionBars);
```

The function is pure and belongs to the message thread. F6 comes first and makes it. `buildPattern` and `makeNoteCycle`
use one internal function that lists the notes that play (F6), so that playback and the request cannot disagree. F2 does
not change `buildPattern`. Notes with the same start keep their order, because the order can change the sound. F4 calls
the same function for the notes of the current sound. Each `Note` thus keeps its velocity.

| Rule | Before F6 | With F6 |
|---|---|---|
| Length of the pass | The smaller value of `Part::bars` and `sessionBars`, in beats | The played length: the smaller value of `steps` and `sessionBars * 16`, divided by 4 |
| Notes after the end, or with a bad start | Not in the result | The same |
| Muted steps (T8) | Not in the result, with the rule of `isMuted` | The same |
| Pitch (T5) | `remapNote` if the part is pitched | The same |
| Length of a note | Shortened to the end of the pass only if the session cuts the part, as in `buildPattern` today | The rule of playback in F6 |
| Shift | Does not exist | Added to the start. A start before 0, or at the end or later, moves by one pass |
| Retrig, condition, step values | Do not exist | A step with a condition plays. Each note comes one time. Step values are not in the result |

The signature stays the same with F6. If the data of F6 exists first, F6 makes this function, and F2 only uses it.
A part without a length gives no notes and the length 0, and `buildPattern` then gives no events, as today.

### Audible tracks and examined text

Two pure functions go into [Model.h](../../core/include/octet/core/Model.h):

```cpp
/// The same rule as the mixer of the engine (Engine::Impl::readMix): mute, solo and volume 0.
bool isAudible(const Session&, const Track&);
/// False if nobody looked for names in the title and the prompt of this version (G2).
bool hasExaminedText(const TrackVersion&);
```

`isAudible` looks at the solo of all tracks of the session, also of empty tracks and of the track that the model writes.

`hasExaminedText` is false for `VersionOrigin::imported` and true for `example`, `generated` and `repaired`. It has a
`switch` without `default`, so that the compiler finds a new origin. If F3 adds an origin for presets, the result for it
is false. If F3 uses `imported`, no change is necessary. Two places test the origin today, and both must use this
function: `describeOtherTracks` in [GenerationPrompt.cpp](../../core/src/GenerationPrompt.cpp) for the title and the
prompt, and `SessionController::Impl::needsNameCheck` in [SessionController.cpp](../../core/src/SessionController.cpp)
for a prompt that is equal to the prompt of a version.

### The request

`writingRequest(const Session&, const Track&, std::string_view prompt)` keeps its signature and reads
`track.matchHarmony`. Only `describeOtherTracks` and `describeNotes` change. The system text, the schema,
`describeLockedKnobs` and `repairRequest` do not change. A second pure function gives the tracks for the message about
the limit. Both functions use the same internal list of the other tracks, so they cannot disagree:

```cpp
/// The numbers of the tracks (slot + 1, ascending) whose notes are not in this request because of the limit.
std::vector<int> tracksAboveHarmonyLimit(const Session&, const Track&);
```

**The summary line.** `describeNotes` uses `makeNoteCycle` for the count, the length and the pitches. A length in full
bars gives "in 4 bars". A different length gives the steps, for example "in 12 steps". A version without examined text
gets the words `A track without a title` in the place of the title in quotes, and no prompt.

**The line with the notes.** It comes directly after the summary line of the same track:

```
  Notes, repeated every <length> beats: <entry>, <entry>, ...
```

- An entry is `<start> <length> <pitch>`, for example `1.5 0.3 51`. The start counts from the start of the pass.
- Notes with the same start and the same length are one entry with `+` between the pitches. The pitches are ascending,
  and each pitch comes one time.
- The entries are ascending by start, then by length.
- Octet rounds the start and the length to 0.001 beats before it compares them. It writes them with `number()`, so there
  are no zeros at the end. A length is 0.001 at least. A start can become equal to the length of the pass. This is
  correct, because it is the start of the next pass.

**The introduction.** If at least one track gives its notes, this text replaces the introduction of today, which asks
for "a different register and a different rhythm":

```
The other tracks. Write a part that fits with them and leaves them room. The lines "Notes" have the exact notes that \
the musician hears now. Each entry has the start in beats, the length in beats and the MIDI numbers that start \
together. If your part is pitched, match the harmony of these notes: use the same chords, and change them on the same \
beats. Avoid long notes that clash with them. Do not copy the line of another track. Use a different register if the \
request permits it. If your part is not pitched, use the notes only for your accents and to leave room. If THE REQUEST \
asks for a different harmony, follow THE REQUEST:
```

If the checkbox is off, or if no track gives its notes, the introduction of today stays, word for word. If there are no
other tracks with a version, the text "There are no other tracks." stays.

**Example.** The user opens [examples/default.octet](../../examples/default.octet), mutes "Disco bass" and "Glass
bells", adds a track and asks for "warm bass, long notes". The list after the introduction is:

```
- "House kit": 72 notes in 4 bars, drums or sounds without a pitch, General MIDI drum numbers 36 39 42 46, prompt \
"four-on-the-floor house drums, off-beat open hats, clap on 2 and 4"
- "Disco bass": 64 notes in 4 bars, pitched, MIDI notes from 34 (A#1) to 51 (D#3), prompt "octave-jumping dark disco \
bass, 16th notes"
- "Dub chords": 24 notes in 4 bars, pitched, MIDI notes from 51 (D#3) to 63 (D#4), prompt "atmospheric dub techno \
chord stabs with delay"
  Notes, repeated every 16 beats: 1.5 0.3 51+55+58+62, 3.5 0.3 51+55+58+62, 5.5 0.3 51+55+58+62, \
9.5 0.3 51+55+58+62, 11.5 0.3 51+55+58+62, 13.5 0.3 53+56+60+63
- "Glass bells": 40 notes in 4 bars, pitched, MIDI notes from 70 (A#4) to 84 (C6), prompt "glassy FM bell arpeggio \
with a long reverb"
```

A `\` at the end of a line shows that the real text continues without a new line. If "Dub chords" is a pasted track, its
summary line is:

```
- A track without a title: 24 notes in 4 bars, pitched, MIDI notes from 51 (D#3) to 63 (D#4)
```

**The limit.** `kMaxHarmonyBytes` is 12,000. It counts all lines with notes, each with its start and its new line. While
the sum is larger, Octet removes the longest of these lines. If two lines have the same length, the later track in the
session loses its line first. The summary line of the track stays. The entries of 400 notes need less than 7,700 bytes,
so one track always fits. The entries of "Disco bass" need 790 bytes. In the 149 pitched first answers in
`quality/results`, the median is 230 bytes and the maximum is 1,442 bytes.

The controller calls `tracksAboveHarmonyLimit` together with `writingRequest`, and keeps the message in `Generation`.
The message shows with the new version, also with a repaired version, because a repair has the same request. It does not
show during the work or after a failure.

### The size of a request

This is a calculation without a provider. The request has 15 other tracks with the longest titles and prompts, a prompt
of 2,000 bytes, four locked knobs and 11,881 bytes of notes. All sizes contain the system text with the sound modules of F8 (56,516 bytes) and the
schema (753 bytes). The high estimate counts each digit, each punctuation mark and each group of four letters as one
token. The usual estimate is one token for 3 bytes. The answer has 32,000 tokens at most. A model in the list of
OpenRouter has a context of at least 80,000 tokens, so the input can have 48,000 tokens.

| Request | Bytes | Tokens, usual estimate | Tokens, high estimate |
|---|---|---|---|
| First request | 77,004 | 25,700 | 34,400 |
| Repair of the longest first answer in `quality/results` (16,795 bytes) | 94,382 | 31,500 | 43,200 |
| The same repair without the lines with notes | 81,991 | 27,300 | 33,300 |
| Repair of an answer with the most code and 400 notes (33,200 bytes) | 113,487 | 37,800 | 56,700 |
| The same repair without the lines with notes | 101,096 | 33,700 | 46,800 |

In this table, each other track has one prompt. A track with an adapted sound has two (F4). If all 15 tracks are
adapted, each request has 3,330 bytes more. These are 1,100 tokens with the usual estimate and 900 with the high
estimate.

A track that plays chords with a module has one more sentence of about 100 bytes (F8).

These sizes are from before F7. With 16 knobs, the last repair with the notes does not fit any more, see
[F7](F7-knob-pages.md#the-size-of-a-request).

All requests of this table fit with the usual estimate. With the high estimate, the first request fits, but the repairs
of long answers do not. The last repair does not fit without the notes either. The limit thus stays at 12,000 bytes
until a provider gives real numbers.

### The state

- `Track` gets the member `bool matchHarmony = true;`.
- `SessionController` gets `void setMatchHarmony(std::uint64_t id, bool);`. It uses `assign` and `touch()`. It does not
  increase `TrackState::edits`, because a repaired part (K7) must still replace the first part.
- [SessionCodec.cpp](../../core/src/SessionCodec.cpp): `writeTrack` writes `"matchHarmony": false` if the checkbox is
  off, and no member if it is on. `readTrack` uses `member(object, "matchHarmony") != false`. A missing or a wrong value
  thus gives "on". The number of the format does not change. An older Octet ignores the member and removes it with the
  next save.
- The state of the plugin and the Audio Unit has the same text, so it needs no more code.
- All new code runs on the message thread, inside the lock of `SessionGate`. The audio thread gets the same `Pattern` as
  before.

### The interface

- `OctetLookAndFeel` gets `drawToggleButton`. It draws a box with a tick, the text in `theme::typeSmall`, a weaker
  colour if the checkbox is disabled, and `drawFocus`. The tick shows the state, not only a colour. F4 uses the same
  drawing. `changeToggleButtonWidthToFitText` gives the width for this drawing, so the frame of the focus is directly
  around the text.
- [PromptSection](../../app/src/ui/PromptSection.h) gets a `juce::ToggleButton` below the text field with the height
  `theme::smallControlHeight`, the function `setMatchHarmony(bool)` and the callback
  `std::function<void(bool)> onMatchHarmonyChange`. `setTrackName` also sets the accessible name.
- `PromptSection::kMinimumHeight` increases by `theme::spaceS + theme::smallControlHeight`, so the text field keeps its
  height. `SidePanel::Content::layout` already uses this constant. F4 and F5 add their rows at the same place.
- `TrackView` gets `bool matchHarmony = true;`, and `makeTrackView` fills it. `SidePanel::Content::setView` gives it to
  the prompt section without a notification.
- `TrackActions` gets `setMatchHarmony(std::uint64_t id, bool)`. It uses `edit`, so the host gets "project changed"
  (H6). The checkbox is not a host parameter.

## Limits and errors

| Case | Result |
|---|---|
| The checkbox is on, but no other track gives its notes | The request has the introduction of today. No message |
| All steps of a track are muted | The summary has "0 notes", and there is no line with notes |
| The notes need more than 12,000 bytes | The longest lines go first. The summary stays. The new version shows: `The notes of track 3 did not go to the model, because the other tracks have too many notes.` For more tracks: `The notes of the tracks 3 and 5 did not go to the model, because the other tracks have too many notes.` |
| A different track is still in its own generation | Its current version counts. An empty track has none. Tracks that generate at the same time thus do not match each other |
| The user mutes a track after the request started | The request does not change. The next one does |
| The code of a track plays other pitches than its notes, for example a fifth above | The model sees only the notes |
| The model does not match the harmony | Octet does not measure this. The part plays, and the user can generate again |

## Changes of requirements

| Place | Change |
|---|---|
| [status.md](../status.md), G2 | The note also names the title of a pasted part |
| status.md, G3 | The request also has the notes of the other pitched tracks |
| status.md, "Known limits" | Remove the sentence about the title of a pasted track. A new sentence tells that the label of a locked knob of a pasted part still goes to the model |
| [architecture.md](../architecture.md), "Generation" | The request also has the notes that the user hears. `makeNoteCycle` is the common source for playback and for the request |
| [features.md](../features.md), F2 | The text of the checkbox is "Match harmony to existing tracks". The tick when F2 is ready |
| `kPrivacyText` in [RouteText.cpp](../../app/src/ui/RouteText.cpp), and the [README](../../README.md) | The new sentence (Q8) |

The text of Octet Companion stays, because it speaks only of "the text that Octet gives it".

## Tests

In `tests/core`:

| File | Tests |
|---|---|
| `sequencer_test.cpp` | `makeNoteCycle` gives one pass: a part of 1 bar in a session of 4 bars has the length 4 beats and each note one time |
| | A part of 4 bars in a session of 1 bar has the length 4 beats, no later notes, and a long note that ends at beat 4 |
| | Muted steps are not in the result. Pitched notes move to the scale of the session, and drums do not. All present tests of `buildPattern` pass without a change |
| | With F6: 12 of 16 steps give the length 3 beats, a shift moves the start, a retrig gives one note, and a step with a probability is in the result |
| `model_test.cpp` | `isAudible` for mute, solo and volume 0, also with the solo on an empty track. `hasExaminedText` for each origin |
| `session_controller_test.cpp` | For each combination of mute, solo and volume 0 of two tracks, the engine gives sound for a track only if `isAudible` is true |
| | `setMatchHarmony` increases the revision only for a new value, and does nothing for an unknown track. A duplicate and a track that comes back have the value |
| `session_codec_test.cpp` | `false` survives a save and a load. `true` writes no member. A missing or a wrong member gives `true` |
| `generation_prompt_test.cpp` | The chords of "Dub chords" give exactly the line of the example. A chord that is not in order and has a pitch two times gives ascending pitches, each one time |
| | A start of 1/3 gives `0.333`. Two notes with the same start and different lengths give two entries |
| | `FakeBackend::makePart` in D minor gives `Notes, repeated every 4 beats: 0 0.25 62, 1 0.25 65, 2 0.25 69, 3 0.25 72` |
| | Drums, a muted track, a track without solo, volume 0 and a different backend give a summary, but no line with notes |
| | With the checkbox off, the text has the introduction of today and no notes. It is the same text as with the checkbox on if no track gives its notes |
| | A pasted part gives its notes. Its title and its prompt are not in the text, for both states of the checkbox |
| | 15 tracks with 400 notes: the lines with notes have 12,000 bytes at most, each line is complete, and all 15 summary lines are there. Two calls give the same text |
| | The longest line goes first, and of two equal lines the later one. `tracksAboveHarmonyLimit` gives the numbers of these tracks |
| `generation_test.cpp` | The request for a second track has the notes of the first track. After `setMatchHarmony(id, false)`, it does not |
| | A mute while the model reads the prompt counts. A mute after the start of the writing step does not change the repair |
| | The new version has the message about the limit for one, two and three tracks, also after a repair. There is no message if all notes fit |

Three older tests change:

- `generation_prompt_test.cpp`: the function `makeTrack` must set the backend id `fake`. The test "The summary does not
  have the title and the prompt of an imported part (G2)" expects the text without the title.
- `generation_test.cpp`: the test "The names in the title and the prompt of a pasted part do not go to the model (G2)"
  expects that the title "Lead" is not in the request.
- `app/tests/ModelSetupTests.cpp`: the test "The screen tells which data goes to whom before the user selects a route"
  has the new sentence.

In `app/tests/GenerateViewTests.cpp`:

- The checkbox is on for a new track. A click changes only the selected track and tells the host that the project
  changed. The version, the knobs and the phase stay the same.
- Return changes the checkbox. The checkbox follows the selected track.
- Generate on the pad and in the side panel sends the notes only if the checkbox is on.
- At 800 x 512, the checkbox has space for its full text.

`app/tools/UiSnapshot.cpp` gets the state `harmony-off`. It shows the checkbox without a tick and with the focus. The
state `no-track` shows the disabled checkbox.

## Work steps

1. Examine that `makeNoteCycle` of F6 (step 2 there) has all rules of this spec. Do not make a second function.
2. Let `describeNotes` use `makeNoteCycle`.
3. Add `hasExaminedText`, use it at both places, and remove the title of pasted parts from the request. Correct
   status.md.
4. Add `isAudible` with its comparison with the engine.
5. Add `drawToggleButton` to `OctetLookAndFeel`.
6. Add `Track::matchHarmony`, `setMatchHarmony` and the member in the session file. The value has no effect yet.
7. Add the lines with notes, the new introduction, the limit, the checkbox, the privacy text and the README sentence in
   one change. The default is on, so no version of Octet may send notes without the checkbox and the new privacy text.
8. Correct architecture.md, status.md and features.md, and add the state of `octet_ui_snapshot`.

## Not in this version

- Names of chords, a selection of single tracks, or a list of the tracks whose notes went to the model.
- The code, the knobs or the velocities of the other tracks.
- A check that the new part really matches, or common work of tracks that generate at the same time.
- New rules for F4. The checkbox has the same effect with "Adapt current sound" on or off. The [spec of F4](F4-adapt.md)
  tells the model what to do with the notes of its own track.
- A change of the labels of locked knobs. They can come from a pasted part (G2). F4 also sends knobs.

## Open facts

These facts are not verified. They need a real model or a person.

| Fact | How to examine it |
|---|---|
| A model follows the chords better with these notes | The owner starts a small run with a real model, because it costs money. Use ten prompts for a bass, a pad and a lead with "Dub chords" and "Glass bells", with the checkbox on and off. For each note on a beat with a chord, count if its pitch class is in the chord. `octet_generate` has no other tracks today, so it needs an option for a session file |
| A new part does not copy the other track, and drums do not get worse | Listen to the results of the same run |
| 12,000 bytes fit with the reference text, a repair and the answer in a context of 80,000 tokens, the minimum in `OpenRouterProvider.cpp` | There is only a [calculation](#the-size-of-a-request). Read the number of input tokens in the answer of the provider for a request at the limit. If it is too large, lower `kMaxHarmonyBytes` |
| A screen reader tells the state of the checkbox | Test with VoiceOver. The test of U6 with a screen reader is still open |
