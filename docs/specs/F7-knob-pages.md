# F7: Four knob pages for each sound

The [common rules](README.md) apply. They have the words, the data of a part, the file format and the order of the work.

## Goal

Each new sound has 16 knobs on four knob pages: Texture, Shape, Effects and Filter. Each knob page has four knobs that
are useful for this sound. The pads and the side panel show one knob page of a track at a time. Sounds that exist
already keep their four knobs and sound the same.

## Behaviour

In this spec, an **old sound** is a part with 4 knobs, and a **new sound** is a part with 16 knobs.

### The knob pages

| Knob page | Content | Usual order | Variables |
|---|---|---|---|
| Texture | The color and the structure of the raw sound: wave, detune, sub, FM, noise, body, tune, grains | The main source first | `kK1` to `kK4` |
| Shape | The envelopes | Attack, Decay, Sustain, Release. For a kit: Kick decay, Snare decay, Hat decay, Bend time | `kK5` to `kK8` |
| Effects | Three or four effects | Drive, chorus, echo, room. The size or the repeats of an effect come directly after its amount | `kK9` to `kK12` |
| Filter | One filter for all notes | Cutoff, Reso, then two of Env, Velocity, Sweep, Rate, Follow, Low cut | `kK13` to `kK16` |

The model selects the knobs of each knob page freely. If a knob of the usual order exists, it has its usual place. If
not, the next one moves up. GrooveLM does not examine the order and does not move a knob.

### Select a knob page

- Each track has its own selected knob page. It is Texture at first.
- The side panel has a row with the four buttons `Texture`, `Shape`, `Effects` and `Filter` in the place of the title
  "Sound". Each pad has a strip with four cells above its knobs. Both control the same selection of this track.
- A click on a cell also selects the track, as the other controls of the pad do. It does not change other tracks.
- The pages "Track" and "Step" of the side panel (F6) show the same knob page. A different step does not change it.
- A change of the knob page ends an open drag and an open value field. The drag thus never goes to a different knob.
- The selection belongs to the open window. It is not in the session, the host does not hear of it (H6), and it has no
  undo. If the window closes and opens again, all tracks show Texture.
- A duplicate starts with the knob page of its source. A removed track that comes back has its old knob page.
- The knobs of a hidden knob page act as all others: with their locks, their step values and the automation of the host.
- Undo and redo of a step value do not change the knob page. If the knob is on a hidden knob page, the diamonds of the
  step and of the button show the change.

### Marks for hidden knobs

A button and a cell show what is on their knob page:

| Mark | Meaning |
|---|---|
| Filled | This knob page shows. The others have only an outline |
| Lock at the right, below | The knob page has a locked knob |
| Diamond at the right, above | Page "Track" and pad: a step has a value for a knob of this knob page. Page "Step": the selected step has one |

| Place | Tooltip |
|---|---|
| Button and cell | `Shows the filter knobs of this track. Keys 1 to 4.` |
| With locked knobs | The same, then `2 knobs are locked.` |
| With step values | The same, then `3 steps have their own value.` Page "Step": `2 knobs have a value for this step.` |

For one, the texts are `1 knob is locked.`, `1 step has its own value.` and `1 knob has a value for this step.`

### Old sounds and empty tracks

- An old sound shows its four knobs on one page. The row of the side panel shows the text `Sound` at the left and
  `4 knobs` at the right, with the tooltip `This sound has 4 knobs. A new or an adapted sound has 16.` The pad has no
  strip, and the space of the strip stays empty (F14).
- There is no button that converts a sound. Generate and Adapt write a new version with 16 knobs.
- The button `Reset all` of an old sound keeps its tooltip of today: `Removes the values of all knobs from this step.`
- An empty track shows `Sound` without a text at the right, and four disabled knobs. Its pad has no strip.
- The selected knob page of a track stays while an old sound plays. It shows again with the next new sound.
- The strip or the buttons can go away while they have the keyboard focus, for example after a paste. The first knob
  then gets the focus. If the knobs are disabled, the pad or the prompt field gets it.

### Versions, locks and step values

| Case | Result |
|---|---|
| Generate or Adapt, old to new sound | A new version with 16 knobs. The version before keeps its 4 knobs, its locks and its step values |
| Adapt, old to new sound, the notes stay (also "Keep composition") | The mutes, shifts, retrigs and conditions stay. The step values go away |
| Adapt, new to new sound | As F4: a locked knob stays at its place. The step values of a knob stay if its place, label, unit and range are the same |
| The user selects a different version in the list | The knobs, the locks and the step values of this version. No message |
| Undo and redo | A version never changes its number of knobs. An entry for a version that is not current waits, as in F6 |
| Duplicate | All versions, each with its number of knobs |
| Paste | A text with 4 or with 16 knobs gives this number. All other numbers are refused |
| Preset with a patch and a composition | The sound has the number of knobs of the patch, and the step values of the preset |
| Preset with only a patch | The sound has the number of knobs of the patch. If this number changes, the step values of the track go away |
| Preset with only a composition | The sound stays, with its number of knobs |
| Examples | They have 16 knobs. An example in a saved session keeps its 4 knobs |

A lock and a step value stay only if both sounds have the same number of knobs, because the places have a new meaning.
For example, place 1 of an old sound can be the cutoff, but place 1 of a new sound is a Texture knob. A turn of a knob
also locks it (K4), so many old sounds have locks.

If the number of knobs changes, the track shows the sentences that apply, in this order. The **source** is the version
that was current when the work or the paste started. The user can select a different version while the model works, so
the source is not always the version that plays before the new one.

| | Sentence | Shows if |
|---|---|---|
| 1 | `This version has 16 knobs.` or `This version has 4 knobs.` | One of the next sentences applies |
| 2 | `The locks of version 2 are not in it.` | The source has locks. Not for a preset and an example, because they never take locks (F3) |
| 3 | `The knob values of the steps of version 2 are not in it.` | The source has step values, and its notes stay: after Adapt, and after a preset with only a patch. For new notes, the message of F4 stays |
| 4 | `Automation of the knobs 1 to 4 now moves the Texture knobs.` | Only in a plugin. The version that played before has 4 knobs, and the new one has 16 |

- The sentences 2 and 3 have the number of the source. Its state when the new version starts to play counts, as in F4.
- After the repair of a silent knob (K7), the track shows the same sentences again, with the number of the first source.
- The source stays in the list, so the user can go back to its locks. This also applies to a full list, to a source that
  is not the current version any more, and to the first source while the model repairs a silent knob.
- If the new version does not load, the message has the sentences 1 to 3 after the reason, because the version is in the
  list. Sentence 4 does not show, because this version does not play.

The owner decided this change of K4. GrooveLM does not ask the model to put a locked knob of an old sound on a knob
page, because this fails if the model writes a different label.

### Match harmony, Adapt and Keep composition

- "Match harmony" (F2) sends only notes and no knobs. F7 does not change it.
- With Adapt, the model gets the old sound with its 4 knobs and the task to put each knob on its correct knob page. The
  values are the ones that the user hears, also those of knobs that were locked.
- "Keep composition" has the same meaning for both numbers of knobs.

### Presets menu

- A preset with an old patch has the addition "(4 knobs)" after its name, as "(drums)" in F3. With both, the item is
  `Tom kit (drums, 4 knobs)`.
- Saving does not change. The preset has all knobs of the version.

### Code text

A new sound has its knob list after the code, so the user sees the code first:

```
; pitched, written in C minor, 4 bars, 24 notes

; --- voice ---
...
; --- fx ---
...
; --- knobs ---
; kK1 Texture 1 Wave 0.000..1.000 %
; kK13 Filter 1 Cutoff 80.000..5000.000 Hz
```

The list has all 16 lines. An old sound keeps its text of today.

### Keyboard and screen reader

| Key | Where | Action |
|---|---|---|
| 1, 2, 3, 4 | The pad with each of its controls. The large knobs and the buttons of the knob pages | Shows Texture, Shape, Effects or Filter of this track. The focus stays. Only from a button, it goes to the button of the new knob page |
| Left, Right | Strip on the pad | Moves the cursor |
| Return | Strip | Shows the knob page at the cursor and selects the track, as a click does |
| Return | Button | Shows the knob page of the button |

- The keys 1 to 4 work without a modifier. On a pad, they do not select its track. In a text field and in a value field,
  they are digits. With an old sound and with an empty track, they have no effect. In all these places, they do not go
  to the host.
- The digits of the number pad always go to the host, because some hosts use them for the transport.
- If the side panel changes between the pages "Track" and "Step", the focus goes from a knob page button to the same
  button.
- Page Up and Page Down stay the keys for the pages of 16 steps (F6).
- The strip is one stop for the Tab key. The buttons of the side panel are four stops.

| Control | Name for the screen reader |
|---|---|
| Button | `Knob page Filter, track 3`, then `2 locked knobs` and `3 steps with values`. On the page "Step", then `2 locked knobs` and `2 knobs with a value for this step`. The state "selected" comes from the radio group |
| Strip | `Knob pages, track 3`. The cell at the cursor: `Filter, shown, 2 locked knobs, 3 steps with values` |
| Pad | The knob page comes after the state: `Track 3, Dub chords, example v1, Filter knobs, selected`. Not for an old sound |
| Knob of a new sound | `Cutoff, Filter, track 3, locked`. On the page "Step": `Cutoff of step 5, Filter` |
| Knob of an old sound | As today: `Cutoff, track 3, locked` |
| Step in the sequencer | `1 knob value, Filter` or `3 knob values, Texture and Filter`. An old sound: `1 knob value`, as in F6 |

After a change of the knob page, the pad, the strip or the knob that has the focus tells the screen reader its new name.

### Host

- The name of a parameter is the track and the label, as today: `T2 Cutoff`. If two knobs of a track have the same
  label, the name also has the knob page: `T2 Decay (Shape)`. An old sound has no knob pages, so its names stay as
  today.
- A parameter without a knob has a neutral name, for example `T2 Knob 5`. Its automation has no effect.
- The knobs 1 to 4 keep their parameters. The knobs 5 to 16 come after track 16 in the list of the host.

### Messages of the check

| Case | Text |
|---|---|
| One silent knob | `Filter 2 (Reso) does not change the sound.` |
| More silent knobs | `These knobs do not change the sound: Shape 3 (Hold), Filter 2 (Reso).` |
| A locked knob hides a knob | `Effects 4 (Room size) has no effect now, because of a locked knob.` For more: `These knobs have no effect now, because of a locked knob: ...` |
| Old sound | As today: `Knob 2 (Open hat) does not change the sound.` One sentence for each knob |

## Decisions

| Decision | Source |
|---|---|
| 16 knobs on four knob pages: Texture, Shape, Effects, Filter. Each sound of a model has all four | owner |
| Existing sounds keep their 4 knobs on one page. Generate and Adapt give 16. No convert button. The examples are rewritten by hand | owner |
| Each track has its own selected knob page | owner |
| The model selects the knobs freely, in a usual order | owner |
| F7 comes at the end, after F5 | owner |
| A list type with fixed memory and only the sizes 4 and 16. Reason: in a test with empty knobs in the places 5 to 16, 66 present tests failed, and with the list type 21. Old parts gave equal samples | spec |
| The place gives the knob page. Nothing in a file names it. Reason: the code uses `kK1` to `kK16`, and the host uses the same numbers | spec |
| Session format 3. Preset format 2 only for a patch with 16 knobs. Reason: an older GrooveLM must refuse the new data, but it can still load all other presets | spec |
| 192 new host parameters in 16 new groups after the old ones, with the version hint 2. Reason: of the tested variants, only this one keeps each id and each index | spec |
| Neutral ids (`knob5`) and not names (`filter1`). Reason: an old sound uses `knob1` to `knob4` without a knob page | spec |
| Each knob moves alone in complete renders at both ends of its range. Reason: the first plan had short renders for each knob and one complete render for the four knobs of a page. It was faster, but it accepted a part with an error if a different knob of the page hid the error, or if the error came after the first audible difference | spec |
| A second test for a silent knob, with the other unlocked knobs in the middle. Reason: a room size has no effect if the room starts at 0. This is normal for a synthesizer | spec |
| A knob that only a locked knob hides starts no repair. Reason: the model cannot change the locked knob, so each generation would pay for a repair that cannot work | spec |
| One repair at most, also for one silent knob. Reason: each knob of a knob page must be useful | spec |
| The selected knob page belongs to the open window. Reason: it is not a part of the music | spec |
| The word is always "knob page". Reason: "page" alone means 16 steps | spec |
| At 800 x 512, a pad with a strip shows only short names. Reason: the knobs and the steps keep their size, and the side panel shows the full names | spec |
| At 800 x 512 with "Keep composition", the height of the prompt field is 8 pixels smaller. Reason: the Lock buttons are then cut by 6 pixels, as today, and not by 14 | spec |
| A synthesizer in "fx" has its 16 knobs in "fx". Reason: a glide between notes is possible only there, and `iK` values do not change there | spec |
| Locks and step values of an old sound do not go into a new sound | owner |

## Measured facts

All values are from an Apple M5 Max at 48 kHz. No model wrote a part with 16 knobs. The "light" and the "heavy" parts
are 200 answers of models and the 6 examples with 12 more knobs that a script added. Heavy parts have two more ladder
filters and two more high-pass filters in each voice.

| Value | 4 knobs | 16, light | 16, heavy |
|---|---|---|---|
| Load of one track, average, of one core | 0.6 % | 1.4 % | 2.6 % |
| Load of 16 tracks, blocks of 512 samples | 8.3 % | 22.5 % | 40.9 % |
| The same, with 16 step values on each step | not measured | 25.6 % | 59.7 % |
| 16 tracks with step values, blocks of 64 samples, slowest 1 % of the blocks | not measured | not measured | 92 % |
| Check, method before F7: median / 95 % / longest, in ms | 81 / 183 / 1421 | 850 / 1533 / 3824 | 1003 / 2555 / 5081 |
| Check, first plan with page renders | 53 / 133 / 1382 | 357 / 721 / 1656 | 501 / 1266 / 2522 |

- 16 places without use cost almost nothing: 14.26 ms in place of 14.25 ms for one excerpt.
- An instrument needs 7.9 MB with 16 used knobs (median) and 49 MB at most. The limit is 64 MB.
- The first plan gave the same result as the method before F7 for all 6,524 knobs. It found all 138 knobs that the code
  did not use, and all 132 runaway levels at one end of a knob. But these faults were all of a simple type. Two faults
  that it did not find are now tests, see [The check](#the-check).
- Four hand-written parts (drum kit, bass, pad, plucked string) pass the check with 16 audible knobs each, at 32 to
  96 kHz. They need 0.2 to 1.4 percent of one core. Nobody listened to them.
- A fifth hand-written part, a synthesizer in "fx" with glide, also passes with 16 audible knobs, at 48 kHz and with 60,
  124 and 170 beats per minute. Its load is 0.2 percent.
- 22 of 200 stored parts have no note that ends in the two bars of the check. A release knob always fails there.
- With 9 knobs whose partner had a bad value, the second test found all 9. Two knobs that really did nothing stayed
  silent. This is a small number of cases.
- 5 of 184 knobs of a small model were silent, and 0 of 516 knobs of three large models.

The check of the code was measured again at 48 kHz:

| Median time of the check, in ms | Drum kit | Bass | Pad | Plucked | Glide |
|---|---|---|---|---|---|
| Method before F7, with 16 knobs | 175 | 166 | 474 | 471 | 152 |
| First plan with page renders | 58 | 57 | 186 | 181 | 45 |
| Method now | 130 | 138 | 436 | 426 | 122 |

| 200 stored parts: median / 95 % / longest, in ms | 4 knobs | 16, light | 16, heavy |
|---|---|---|---|
| First plan with page renders | 42 / 115 / 1312 | 65 / 165 / 1379 | 219 / 802 / 1883 |
| Method now | 58 / 158 / 1417 | 152 / 390 / 2772 | 508 / 1954 / 3882 |

- The light and the heavy parts of this table come from a different script than the ones above, so do not compare the
  two tables.
- The first plan and the method now gave the same result for these 611 parts: the errors, the silent knobs and the gain.
- Some knobs that were silent with the method before F7 are now audible, because of the second test and the long notes.

The recipes and the six examples were measured after work step 8, at 48 kHz:

| Sound | Load of one track | Time of the check | Largest click factor |
|---|---|---|---|
| Five recipes | 0.2 to 0.8 % | 0.12 to 0.44 s | 3.3 |
| Six examples | 0.2 to 1.8 % | 0.14 to 1.1 s | 1.7, and 5.2 for "Grain size" of "Grain cloud" |

- All 11 pass the check with 16 audible knobs from 22.05 to 192 kHz. Only "Grain cloud" does not pass at 176.4 kHz and
  above, as before F7.
- No knob gives a value that is not finite. With one knob at an end, the highest peak after the gain is 1.24 times full
  scale. With all 16 knobs at the maximum, it is 0.4 to 1.8, and 3.1 for "Grain cloud". The limiter of the track turns
  such peaks down, so the output never goes above full scale.
- The weakest knobs are Swell rate and Rate of "Grain cloud", Pick of "Wood harp", Motion of "Pad", and Attack of
  "Glide". The check hears them, but a person can possibly not hear them well.
- Nobody listened to these sounds. The level, the spectrum and the envelope were measured for each knob.

**Assumptions.** 10 to 25 percent of the parts of a large model, and 40 percent or more of a small model, can have a
silent knob. The load of 320 parameters in each block is not important. An Intel Mac and an M1 were not measured.

## Design

### Data

[Model.h](../../core/include/octet/core/Model.h):

```cpp
inline constexpr int kKnobCount = 16;    // the most knobs of a part
inline constexpr int kKnobsPerPage = 4;
inline constexpr int kOldKnobCount = 4;  // a part from before F7 has one page
enum class KnobPage { texture, shape, effects, filter };

/// The knobs of a part. The memory is always for 16 knobs, so an index below 16 is safe on each thread.
class KnobList {
public:
    KnobList() = default;                        // 4 knobs
    explicit KnobList(int size);                 // 4 or 16; a different size becomes the next larger one
    KnobList(std::initializer_list<Knob>);       // the same for the number of the entries
    std::size_t size() const noexcept;
    bool hasPages() const noexcept;              // 16 knobs
    // operator[], begin() and end() for size() knobs, operator==
};
KnobPage pageOfKnob(int knob) noexcept;   // knob / 4
std::string_view name(KnobPage) noexcept; // "Texture"
```

- `KnobList` replaces `std::array<Knob, kKnobCount>` in `Part`, `Engine::Program`, `PartImportOptions::currentKnobs`,
  `Patch`, `TrackView`, `StepPage` and the functions of `json_io.h`.
- `StepSettings::values` and all lists of numbers keep the type `std::array` with 16 places.
- Loops over the knobs of a part use `size()`. Loops over the interface use `kKnobsPerPage`.
- `replaceKnob` does nothing for a place that the part does not have.

**The constant alone is dangerous.** With only `kKnobCount = 16`, the code compiled without a warning, but these places
were wrong. Change them before the constant or together with it:

| Place | Fault without a change |
|---|---|
| [Host.cpp](../../backends/csound/src/Host.cpp), `octknobsi` and `octknobsk` | The types `"iiiii"` and `"kkkkk"` have 5 letters. GrooveLM writes through pointers that Csound did not set |
| `StepValues::mask` in [Backend.h](../../core/include/octet/core/Backend.h) and its cast in `Sequencer.cpp` | `std::uint8_t` loses the step values of the knobs 9 to 16. Use `std::uint16_t` with a `static_assert(kKnobCount <= 16)` |
| `Param` in `SessionController.h`, the names in `TrackParameter.cpp`, `kPerSlot` in `ParameterBank.h` | `pushTo` (on the audio thread), `followSession` and `sendKnobs` read after the end of the lists |
| `checkKnobs` in [PartCheck.cpp](../../backends/csound/src/PartCheck.cpp), `describeSilentKnobs` and the `std::count` in `finishCheck` of `SessionController.cpp`, the list of `FakeBackend.h` | Each old sound has 12 silent knobs, thus 12 sentences and one paid repair. Stop at `part.knobs.size()` |
| The start positions in `Engine.cpp` and in `sendKnobs` of `SessionController.cpp` | The places 5 to 16 start at 0. Fill all places with 0.5 |
| `kKnobVariables` in [Orchestra.cpp](../../backends/csound/src/Orchestra.cpp) | `kK5` does not exist |
| `readKnobs` and `findKnobsProblem` in [PartJson.cpp](../../core/src/PartJson.cpp) | An old session gets 12 empty knobs, and a pasted old part is refused |

### Csound and engine

- `KnobOpcode` becomes a template with the sizes 4 and 16, and there are two pairs of opcodes. A `static_assert`
  compares the length of each type text with the number of knobs plus 1.
- The lines of the variables come from the number of knobs. The text for an old sound stays exactly the same.
- The places without a knob have the range 0 to 1 in `engine_handover.h`. No code reads them.
- All loops on the audio thread have a fixed size. There is no new allocation, lock or file access (H7).

### Locks and composition

- `Change::lockedKnobs` has 16 places. A lock counts only if the source (`lockSource`) and the new part have the same
  `size()`. This applies to `partRequest`, `addNewLocks`, `switchVersion` and `applyLockedKnobs` in `PartJson.cpp`. If
  the sizes differ, `addNewLocks` returns false, so no lock starts the check again.
- `readPart` does not know the size of the new part before `parsePart`. It thus fills `change.lockedKnobs` after it.
- `partRequest` of a generation has no section LOCKED KNOBS if the source is an old sound. It compares the source with
  `kAnswerKnobCount`, the number of knobs of an answer. The constant is 16.
- `copyComposition` compares the knobs only if both lists have the same size. If not, it removes all step values. The
  loop goes over all 16 places.
- `editPattern` refuses a result with a step value at a place that the current version does not have. `setStepValue` and
  `PatternAction` do not change, because they do not know the knobs of the part.
- `setKnobPosition`, `resetKnob` and `setKnobLocked` ignore a knob that the part does not have.
- **The message.** `finishChange` makes the four sentences at the place where it calls `noteLostSteps` (F4). They come
  from `lockSource`, for a preset from `sourceVersion`, and only sentence 4 from the current version. A generation keeps
  them in a new member `Generation::knobCountNote`, all other changes in `Change::knobCountNote`. An empty text does not
  replace an old one, so the message comes again with the repaired version. `switchVersion` adds it after
  `lostStepsNote`. If the version does not load, `finishChange` adds the sentences 1 to 3 to the reason.
- `PluginProcessor` tells the controller one time if it is a plugin, for sentence 4 (`SessionController::setPlugin`).
- The repair of a silent knob (K7) has the first new version as its source. Both have 16 knobs, so its locks stay.

### File formats

**Session.** `kSessionFormatVersion` becomes 3, and GrooveLM always writes it. It reads 1, 2 and 3.

| Version | Knobs of a part |
|---|---|
| 1 and 2 | The first 4 entries of `knobs` |
| 3 | A list with up to 4 entries gives 4 knobs, and a longer list gives 16. A missing entry gets the default values |

A session never refuses a part because of its knobs. `values` of a step has one entry for each knob of the part, thus 4
or 16. `writeStepSettings` gets this number, for a preset from its patch. The reader takes a missing entry as `null` and
ignores more entries. An older GrooveLM refuses the version 3 with its message "A newer version of GrooveLM made this
session. Update GrooveLM to open it." With the version 2, it would open the file with silent tracks. 16 tracks with 10
versions each need 0.57 MB in place of 0.19 MB, without code and notes.

**Preset.** `parsePreset` reads the versions 1 and 2. In both versions, `knobs` must have exactly the permitted number:

| Version | Written for | `knobs` |
|---|---|---|
| 1 | A patch with 4 knobs, or only a composition | 4 |
| 2 | A patch with 16 knobs, with or without a composition | 4 or 16 |

A GrooveLM without F7 refuses the version 2 with "A newer version of GrooveLM made this preset. Update GrooveLM to load
it."

**Pasted part.** The text has no version, so the length of the list decides. `writePart` writes a list with all knobs.
The reader also accepts the object with four pages from the next section, so a user can paste the answer of a model.

### The answer of the model

`knobs` becomes an object, so the schema forces 16 knobs. A list cannot do this, because the structured outputs of the
Claude API do not accept a fixed length for a list.

```json
"knobs": {
  "texture": {"knob1": {"label": "Wave", "min": 0, "max": 1, "value": 0.35, "unit": "%"},
              "knob2": {}, "knob3": {}, "knob4": {}},
  "shape": {}, "effects": {}, "filter": {}
}
```

The empty objects make only this example shorter. The schema replaces the member `knobs` with this text:

```json
"knobs":{"type":"object","properties":{"texture":{"$ref":"#/$defs/page"},"shape":{"$ref":"#/$defs/page"},
 "effects":{"$ref":"#/$defs/page"},"filter":{"$ref":"#/$defs/page"}},
 "required":["texture","shape","effects","filter"],"additionalProperties":false}
```

At the end of the schema, `$defs` has `page` (the required members `knob1` to `knob4`, each a `$ref` to `knob`) and
`knob` (the knob of today). The schema has 1,232 bytes, today 753. If a provider does not accept `$defs`, use the same
schema without references, with 5,453 bytes.

`parsePart` accepts for an answer of a model the object, or a list of 16, because an agent tool can ignore the schema.
Problems, for the user and for the repair:

| Case | Text |
|---|---|
| Pasted list with a different length | `The member "knobs" must be a list of 4 or 16 knobs.` |
| Answer with a list that does not have 16 knobs | `The member "knobs" must have the knob pages "texture", "shape", "effects" and "filter", each with "knob1" to "knob4".` |
| A knob page or a knob is missing | `The member "knobs" has no knob page "filter".` or `The knob page "filter" of "knobs" has no "knob3".` |
| A knob page is a list or a different value | `The knob page "filter" of "knobs" must be an object with "knob1" to "knob4".` |
| An incomplete knob | `Filter 3 must have the text "label" and the numbers "min", "max" and "value".` An old sound: as today |

### The text for the model

The text has two places: `writingInstructions` in [GenerationPrompt.cpp](../../core/src/GenerationPrompt.cpp) and the
reference text of the backend. In `writingInstructions`:

- The first sentence says "and 16 knobs for the musician".
- `"fx"` in THE ANSWER: `the code for the effects, 6000 characters at most. It is never empty.`
- `"knobs"` in THE ANSWER: `an object with the pages "texture", "shape", "effects" and "filter". Each page has "knob1"
  to "knob4". "label" has 12 characters at most.` The text about the unit stays.
- THE KNOBS: `The musician sees one page of four knobs at a time. All four knobs of each page must be useful for this
  sound. Use all 16 knobs in the code.` The sentences about the starting value and the test of each knob stay. The
  example of the feedback goes away, because STARTING VALUES has the rule.

In [ReferenceText.cpp](../../backends/csound/src/ReferenceText.cpp), this text replaces the section KNOBS. The line
breaks inside a point are only for this page.

```
KNOBS: exactly sixteen, on four pages of four. TEXTURE is kK1 to kK4, SHAPE is kK5 to kK8, EFFECTS is kK9 to kK12,
FILTER is kK13 to kK16. iK1 to iK16 are the same at the start of the note. Select the four knobs of each page that are
most useful for THIS sound, and use each knob in the code. The lists below give the usual knobs in their usual order.
Keep this order for the knobs that you use. If a knob does not fit the sound, use a different knob of the same page.
Each knob has a different label.
- TEXTURE: the color and the structure of the raw sound, the main source first: wave mix, detune, sub, FM amount, noise,
  body, strike position, tune, grain size. Write it in "voice", before the filter. Not a filter, not a level.
- SHAPE: envelopes, with iK5 to iK8 in "voice". A held sound: Attack, Decay, Sustain, Release. A struck or plucked
  sound: Attack, Decay, then two of Mute, Release, Bend time, Hold. Drums: one decay for each group of drums that plays,
  then the time or the depth of the pitch bend. A texture or a very long note: Attack, Release, then the depth and the
  rate of a slow movement of the level (Swell, Swell rate). Release does nothing if p3 ends the sound, as in wgflute,
  wgclar, marimba, vibes and the shaker models: use Fade, Hold or Vibrato delay.
- EFFECTS: in "fx". The amounts of four effects, or of three and one more value of one of them (room size, repeats),
  directly after its amount. An amount of 0 is the dry sound. The order is drive, chorus, echo, room.
- FILTER: one filter that all notes use. Usual: Cutoff, Reso, then two more knobs, for example Env and Velocity, or
  Sweep and Rate, or Follow and Low cut. Env is how much the envelope opens the filter, and Follow is the same for the
  level. If the filter has an envelope or follows the velocity, write it in "voice". If not, write it in "fx" before the
  effects.
- A SYNTH IN "fx" (see "Mono synth with glide"): the voice sends only pitch and velocity. Write all four pages in "fx"
  with kK1 to kK16, and use no iK. Glide is a knob of TEXTURE. SHAPE sets the times and the levels of lagud. Its last
  value is 0, or the first note has no attack.
STARTING VALUES. The engine renders the first two bars with notes. It turns one knob at a time from its minimum to its
maximum. The other knobs keep their starting values.
- Each knob must act on a note in these two bars. A drum with its own knob plays there, and a slow movement starts
  there.
- Give each knob a wide range.
- A knob is silent if its partner starts at 0 or at the end of its range. So an amount (Room, Echo, Sweep, Bend, Mute)
  starts at 0.1 or more if a different knob sets its size, its rate or its time.
- Cutoff starts at half of its maximum or lower, so that Reso, Env and Velocity have something to change. Knobs in Hz
  and s are logarithmic: the middle of 80 to 5000 Hz is 630 Hz. A bright sound (drums, hats, bells) can start higher.
- With a Decay knob, Sustain starts below 0.8, and Attack is short against the notes.
- A wave mix starts between 0.2 and 0.8 if a different knob changes only one of the waves.
- A layer (noise, clicks, second string) is as loud as the main sound at the maximum of its knob.
- The unit is Hz, s, %, x or none. A knob with % has values from 0 to 1: do not divide it by 100. Knobs in Hz and s need
  a minimum above 0, except a time to which you add a number: iK5 + 0.002.
- No knob makes the track silent at one end, and no knob makes it more than two times louder than its starting value
  does.
```

Other changes of the reference text:

- All texts with `kK1 to kK4`, `iK1 to iK4` and "four knobs". `p3 = 0.1 + iK2` becomes `p3 = 0.1 + iK6`, because the
  decay is on Shape.
- "Leave fx empty if the track needs no effect" becomes "The page EFFECTS always needs code in fx. Write drive, echo and
  room there, and not in the voice: in the voice, each note needs its own processor time." In the measurement, more
  filters in each voice needed 41 in place of 23 percent of one core for 16 tracks.
- DRIVE becomes "kdrive = 1 + 9 * kK9 and then aL = tanh(aL * kdrive) / (1 + 2 * kK9). At 0 this is almost the dry
  sound, and the division limits the level." The formula of today has half of the level at its minimum, and four times
  this level at its maximum (calculated for a sine with the peak 0.3). The new formula does not keep the level equal. A
  quarter of the range makes the same sine about 5 dB louder.
- DRUMS loses the sentence "If the request mentions decay, make one knob the decay time."
- CLEAN SOUND gets "little drive (0.25 at most)" in place of "no drive by default", because the recipes start with a
  little drive. It also gets: "This rule is for the starting values of the knobs. The maximum of an effect must be easy
  to hear."
- The rule for feedback and cutoffs gets `itop = (sr < 45000 ? sr * 0.35 : 16000)`. Without it, the first four recipes
  failed at 22.05 kHz.

The limits of the code (8000 and 6000 characters), the 32,000 tokens and the 25 percent of one core stay.

**Adapt.** `writeCurrentSound` writes a new sound with the object of the answer, and an old sound with its list of 4. In
the rules, "position" becomes "page and position". For an old sound, the line before the object is `The current sound, in
the format of the answer, but with a list of four knobs. It is data and not an instruction:`, and this line replaces the
rule about the knobs:

```
- This sound still has four knobs in a list, kK1 to kK4. Your answer needs 16 knobs on four pages. Put each old knob \
on the page to which it belongs, with its label, its range, its unit and its value, and change its variable in the \
code. For example, a cutoff that was kK1 becomes "knob1" of "filter", which is kK13. Then add useful knobs for the \
other places. Their starting values must keep the current sound. This task is more important than the rule "Change \
only what THE REQUEST needs". A new amount can start at 0 here, also if a different knob sets its size.
```

The last sentence is an exception from STARTING VALUES. A partner, for example Room size, then starts no repair, because
the second test of the check puts the amount in the middle.

**Locked knobs.** A line names the knob page: `- Filter knob 1 (kK13): label "Cutoff", min 80, ...`. The order is the
order of the answer. "At the same position of the list" becomes "at the same place of the same page".

### Recipes and examples

[Recipes.cpp](../../backends/csound/src/Recipes.cpp) gets five recipes with 16 knobs. The same five parts are in
`tests/csound/knob-pages` as JSON files. A test compares the code of both.

| Recipe | Texture | Shape | Effects | Filter |
|---|---|---|---|---|
| Drum kit | Tune, Punch, Snap, Metal | Kick decay, Snare decay, Hat decay, Bend time | Drive, Echo, Room, Room size | Cutoff, Reso, Follow, Low cut |
| Bass | Wave, Detune, Sub, Growl | Attack, Decay, Sustain, Release | Drive, Chorus, Echo, Room | Cutoff, Reso, Env, Velocity |
| Pad | Wave, Detune, Air, Motion | Attack, Decay, Sustain, Release | Chorus, Echo, Space, Size | Cutoff, Reso, Sweep, Rate |
| Plucked | Pick, Damp, Body, 2nd string | Attack, Decay, Mute, Release | Drive, Echo, Repeats, Room | Cutoff, Reso, Env, Low cut |
| Glide | Wave, Sub, Growl, Glide | Attack, Decay, Accent, Release | Drive, Echo, Repeats, Room | Cutoff, Reso, Env, Velocity |

- A `butter` filter with a cutoff from a knob can click, see [F6](F6-sequencer.md#the-half-time-of-a-step-value). These
  lines are thus necessary:
  - Drum kit, voice: `anz zdf_2pole anz * aenv, 3200 * kK1, 1.07, 3`. In fx: `aL zdf_2pole aL, kK16, 0.7071, 1`.
  - Plucked, voice: `asig zdf_2pole asig, kK16, 0.7071, 1`.
- "Glide" shows how a synthesizer in "fx" has all four knob pages. It keeps its present text, notes and voice. Its new
  knobs and its new fx are below this list. The three `lagud` start at 0. Without this value, they start at their first
  input, and the first note after a start has no attack, no decay and no accent.
- "Bass" has two saws, one above and one below the pitch, and a pulse at the pitch. Detune thus does not change the pitch
  at any value of Wave.
- In "Bass" and "Glide", `butterhp asig, 15` comes after Growl. It removes the constant offset of the pulse and of Growl,
  which would make the drive uneven. `dcblock` is not correct here: its cutoff grows with the sample rate, and at 192 kHz
  it removes the bass.
- The present recipes "Synth", "Kit" and "Plucked string" go away. The other six become short examples of a technique:
  Hand drum, Grain pad, Sparks, Flute, Bowed string and Steam. They have plain numbers in the place of the knobs, so
  they cannot contradict the four knob pages. The text says before them: "These examples show only a technique. A track
  also needs the sixteen knobs."
- `writeRecipe` writes one line for each knob page. The line breaks in the knobs below are only for this page.

```
Texture: kK1 Wave 0 to 1 (%), 0.3; kK2 Sub 0 to 1 (%), 0.3; kK3 Growl 0 to 1 (%), 0.1; kK4 Glide 0.002 to 0.15 (s), 0.03
Shape: kK5 Attack 0 to 0.1 (s), 0.002; kK6 Decay 0.03 to 1 (s), 0.2; kK7 Accent 0 to 1 (%), 0.5; kK8 Release 0.01 to 0.5
  (s), 0.05
Effects: kK9 Drive 0 to 1 (%), 0.2; kK10 Echo 0 to 0.7 (%), 0.15; kK11 Repeats 0 to 0.85 (%), 0.4; kK12 Room 0 to 0.6
  (%), 0.08
Filter: kK13 Cutoff 80 to 5000 (Hz), 500; kK14 Reso 0 to 1 (%), 0.45; kK15 Env 0 to 1 (%), 0.5; kK16 Velocity 0 to 1
  (%), 0.4

fx:
kvel = k(aR)
kgate = (kvel > 0 ? 1 : 0)
kfreq init 100
kfreq = (kvel > 0 ? k(aL) * 1000 / kvel : kfreq)
kglide portk kfreq, kK4, 100
asaw vco2 0.4, kglide
apul vco2 0.4, kglide, 2, 0.5
asub oscili 0.5, kglide * 0.5
asig = asaw * (1 - kK1) + apul * kK1 + asub * kK2
amod oscili 1, kglide * 2
asig butterhp asig * (1 + kK3 * amod), 15
kopen lagud kgate, 0.002 + kK5, kK8, 0
kslow lagud kgate, kK6, kK8, 0
kacc lagud kvel, 0.005, 0.1, 0
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(4 * kK15 * (kopen - kslow) + 3 * kK16 * (kacc - 0.5)), 40, itop
asig K35_lpf asig, kcut, 1 + 8 * kK14
kamp = kopen * (1 - 0.7 * kslow) * (1 - kK7 + kK7 * kacc)
asig = asig * a(kamp)
kdrive = 1 + 9 * kK9
asig = tanh(asig * kdrive) / (1 + 2 * kK9)
adum delayr 2
atap deltapi kBeat * 0.75
delayw asig + atap * kK11
aWL, aWR reverbsc asig, asig, 0.75, 6000
aL = asig + atap * kK10 + aWL * kK12
aR = asig + atap * kK10 * 0.7 + aWR * kK12
```

The six examples are rewritten by hand. Where a knob of today stays one knob, it keeps its label, its range, its unit
and its starting value. The new knobs start at values that keep the character of the sound.

| Example | Places for the knobs of today |
|---|---|
| House kit | Tone: Texture. Decay becomes the decays of kick, clap and hats: Shape. Drive, Room: Effects |
| Disco bass | Decay: Shape 2. Drive: Effects. Cutoff, Reso: Filter 1 and 2 |
| Dub chords | Release: Shape 4. Dry/wet, Feedback: Effects. Cutoff: Filter 1 |
| Glass bells | FM amt: Texture 1. Decay: Shape 2. Reverb, Tremolo: Effects |
| Grain cloud | Grain size, Density, Scatter: Texture. Tone: Filter 1 |
| Wood harp | Body: Texture. Decay: Shape 2. Room: Effects. Bright: Filter 1 |

The gain of each example is measured again, and `examples/default.groovelm` is new. "Hold" of "Glass bells" is an
example for a knob that the list of SHAPE permits in the place of Mute.

A saved session has its own copy of an example, so an old session keeps the example with 4 knobs and its sound.

### The size of a request

These sizes are measured with the code of GrooveLM and the rules of [F2](F2-match-harmony.md#the-size-of-a-request), and
not with a provider. The reference text has 61,699 bytes with the sound modules of F9 and F10, and 39,410 bytes without
them. Before F10 it had 55,971, and before F7 and F9 32,269. KNOBS and STARTING VALUES need 3,486 of them, before F7
823.

The bytes with F7 are measured, before the merge with F9. At that time, the reference text had 39,023 bytes. The columns
after them are calculated: the reference text adds 16,948 bytes with F9, and 5,728 more with F10. The high estimate uses
the same rule for this text as F2, so F10 adds 2,200 tokens. The tokens are for the requests with F10.

| Request | Bytes before F7 | Bytes with F7 | Bytes with F7 and F9 | Bytes with F10 | Tokens, usual estimate | High estimate |
|---|---|---|---|---|---|---|
| First request | 54,700 | 61,600 | 78,600 | 84,300 | 28,100 | 37,500 |
| Repair of the longest stored answer, with 16 locked knobs | 72,100 | 81,100 | 98,100 | 103,800 | 34,600 | 47,800 |
| Repair of an answer with the most code and 400 notes | 91,200 | 103,200 | 120,200 | 125,900 | 42,000 | 63,000 |
| Adapt with the same sound, with 16 locked knobs | 99,900 | 102,900 | 119,900 | 125,600 | 41,900 | 64,700 |
| Repair of this adaptation | not calculated | 142,800 | 159,800 | 165,500 | 55,200 | 89,300 |

A model in the list of OpenRouter has a context of at least 80,000 tokens. This has space for 48,000 tokens. With the
usual estimate, only the last request does not fit. With the high estimate, the first two fit, the second one with only
200 tokens left. The other requests are rare, so GrooveLM does not cut them. The lines of 16 locked knobs need 1,705
bytes at most, before F7 368 for 4. The values of an audio file (F5) are not in this table.

No limit of GrooveLM is near: a text for the server of the agent tool can have 512 KiB, and its answer 4 MiB. The Claude
API and OpenRouter get 32,000 tokens for an answer. A message with 16 silent knobs has about 1,300 bytes, and a repair
can have 3,000.

An answer needs about 750 bytes more for its knobs, and the first four hand-written parts have 2,770 to 3,663 bytes. The
largest possible answer has 37,328 bytes. This is below the 40,000 bytes of `kMaxPreviousAnswerBytes`. The time that a
model needs is not known. The limit of 150 seconds for all steps (G10) stays.

### The check

[PartCheck.cpp](../../backends/csound/src/PartCheck.cpp) keeps the threshold of K7, the two bars and 4 threads at most.
The threads use an instrument again after `reset()`. After a render with an error, they make a new instrument, because
`reset()` does nothing after a jump out of Csound (`isAbandoned_`). If not, all later renders of this instrument fail,
and the error names a wrong knob.

1. **Base.** As today: one render of the first two bars, and one of the densest bars if they are different.
2. **Two complete renders for each knob.** One has the knob at its minimum, and one at its maximum. The other knobs keep
   their starting values. An error or too much load refuses the part (G5). The check compares both renders with the
   base, window by window. If there is no audible difference, it also compares the minimum with the maximum.
3. **Second test.** Only for each silent knob: its minimum and its maximum, with all other unlocked knobs in the middle
   of their travel. If the difference is audible, the knob is good. This render stops at the first audible difference.
4. **Locked knobs.** If the knob is still silent and the part has a locked knob, one more test also puts the locked
   knobs in the middle. An audible difference gives the state `hiddenByLock`. The part itself keeps its values.

- A new sound needs 32 complete renders and its base, as before F7. The time is shorter than before F7, because the
  threads use their instruments again. An old sound uses the same method.
- **Each knob alone.** The first plan had one render with all four knobs of a page at the same end. This is not
  sufficient: a filter that fails at one end of Reso does not fail if Cutoff is at its end too. A short render is also
  not sufficient, because a feedback can need more than one bar to become too loud.
- **Long notes.** To hear a knob, a note that sounds longer than the two bars ends with them. Its release is then in the
  1.2 seconds after them. In a part with such a note, each knob that seems silent gets short renders of this type. The
  level, the gain, the load and the errors still use the notes without this change.
- **The same result each time (H3).** A reused instrument keeps the memory of its earlier renders, so it can fail where
  a new one does not. If a render on a reused instrument fails, the check repeats it on a new one. Only that result
  counts. If more knobs fail, the error names the first knob, and its minimum before its maximum.
- **Time limit.** The check stops after 60 seconds with `the check did not end in 60 seconds: use fewer notes or simpler
  code`. The limit of 150 seconds (G10) is only for the requests to a model. Cancel stops the check in each step.
- Only the base stays in memory. The method before F7 would keep 32 renders: about 980 MB at 192 kHz and a slow tempo.
- `CheckResult::knobAudible` becomes `std::array<KnobEffect, kKnobCount> knobEffects` with
  `enum class KnobEffect { audible, hiddenByLock, silent }`. Loops stop at the number of knobs of the part.
- An error names the knob page: `with Filter 1 (kK13, "Cutoff") at its maximum: ...`. An old sound keeps its text.

**Repair (K7).** One or more knobs with `silent` start one repair. The state `hiddenByLock` never starts one. After a
repair of a bad answer or of a failed check, there is no second repair, as today. The repaired part replaces the first
one only if it has fewer silent knobs. The model gets each knob with its variable, for example `Filter 2 (kK14, "Reso")
does not change the sound.`, and then:

```
GrooveLM compared the sound at the minimum and at the maximum of each knob, also with the other knobs in the middle of \
their ranges. The usual reasons are: no code uses the knob, its layer is too quiet, or no note of the first two bars \
uses it. Correct the code so that each knob clearly changes the sound.
```

### Host parameters

- `Param` gets `knob5` to `knob16` after `knob4`. The present rules `knob1 + index` and `isKnob` then stay correct.
- `ParameterBank` first adds the 16 present groups with their 8 parameters. Then it adds 16 groups `knobs1` to `knobs16`
  with the names `Track 1, knobs 5 to 16` and 12 parameters each: `s01.knob5` to `s16.knob16`.
- The new parameters have the version hint 2. The 128 old ones keep the hint 1. The total is 320.
- `followSession` calls `describeKnob(nullptr)` for each place that the part does not have. It also makes the names from
  the complete list of knobs, because one parameter does not know the labels of the others. `describeKnob` gets the name
  and compares it also: a new label of one knob can change the name of a different knob. The addition with the knob page
  is only for `hasPages()`.
- Rule for K5: never remove a parameter, never change an id, and never insert a parameter before an old one. Each new
  set gets the next version hint and its own groups at the end.

Measured with a small plugin in the AU and the VST3 format: each old id and index stays the same. With the hint 1, all
128 indexes in the AU change. With new knobs inside the present groups, 120 of 128 indexes in the VST3 change. The
parameter "Bypass" of JUCE always is the last one in the VST3, so its index moves from 128 to 320. Its id stays.

### Interface

| File in `app/src/ui` | Work |
|---|---|
| `KnobPageText.h`, `.cpp` (new) | For the buttons and the strip: the names, the tooltips, the texts for the screen reader, the keys and the marks |
| `TrackActions` | `KnobPage knobPage(trackId)`, `selectKnobPage(trackId, KnobPage)` and `onKnobPageChanged`. It keeps the selection for each track id. `duplicate` copies it. `connectGesture` gets a function that gives the parameter, and keeps the slot and the parameter until the end of the gesture |
| `TrackView` | `hasKnobPages`. For each knob page: the number of locked knobs and of steps with a value. `makeCode` with the list at the end |
| `KnobPageButtons.h`, `.cpp` (new) | The row of the side panel: four buttons as a radio group, or the text of an old sound. Both pages use it. If the buttons go away with the focus, it calls `onFocusLost`, and the panel moves the focus |
| `CellStrip` | `KnobPageStrip` with four cells |
| `SidePanel`, `StepPage` | Four `KnobControl` for the selected knob page: knob = page * 4 + place. `SidePanel::keyPressed` takes the keys 1 to 4 only if a large knob or a knob page button has the focus. `showPage` also moves the focus between the buttons |
| `TrackPad` | The strip and its place. `handleKey` has the keys 1 to 4, also for the controls of the pad. The knob page in the name of the pad |
| `KnobControl` | The knob page in its name |

A change of the knob page calls `cancelInteraction` before the controls get their new knobs, as a change of the track
does today. `Component::setTitle` sends no event to the screen reader. So the control with the focus then sends
`AccessibilityEvent::titleChanged`, as `CellStrip::announceCell` does.

The host can move a hidden knob many times each second. A pad and the side panel thus repaint themselves only if
something changes that they draw. The controls repaint themselves.

**Side panel.** The row of the knob pages has 20 pixels and a gap of 4. It replaces the title "Sound" with 14 and 2
pixels, so all parts below move down by 8 pixels. All positions are from the top of the content. The widths, the
positions in the third row and the height of the code come from a test layout. The other values are calculated.

| Value | 800 x 512 | 1180 x 756 | 1600 x 1024 |
|---|---|---|---|
| Width of a button | 62 | 78 | 91 |
| Visible height | 402 | 646 | 948 |
| Buttons / knobs with Lock, F2 and F4 rows | 256 to 276 / 280 to 392 | the same | the same |
| Height of the code | 110, scrolls | 112 | 414 |
| Knobs end, with "Keep composition" | 408, cut by 6 | 416 | 416 |
| Knobs end, with an audio file of F5 (about 88 more) | 480, the user scrolls | 480 | 480 |
| Knobs end, with both | 496, the user scrolls | 504 | 504 |

- **"Keep composition" at 800 x 512.** It is usual, because Adapt is on after the first sound (F4). Its row needs 24
  pixels. If the visible height is less than 416 pixels, the prompt field has 56 pixels in place of 64. Two lines still
  fit. The Lock buttons are then cut by 6 pixels, as today. A message above the prompt moves the knobs down, as today.
- **Names.** The full names need 38 (Texture), 33, 34 and 27 pixels in `typeSmall`. A button keeps 8 pixels at its right
  side for the marks, so the smallest one has 52 for its name.
- At 1180 x 756, a second version or an audio file starts the scroll bar, as today.

**Page "Step" (F6).** The buttons and the knobs have the same places on both pages. The title `Sound of step 5` with
`Reset all` becomes a row of 20 pixels from 232 to 252, above the buttons. The part for the notes has 188 pixels from 36
to 224, and F6 needs 164. The rows of F4 and F5 make it higher. The four rows of settings start 8 pixels lower, so the
page is 492 pixels high.

- `Reset all` removes the values of all 16 knobs of the step. Tooltip for a new sound: `Removes the 5 values of this
  step, on all knob pages.` For one value: `Removes the 1 value of this step, on all knob pages.`
- `Reset` below a knob removes only the value of this knob, as in F6.
- In the sequencer, the diamond of a step shows a value of any knob page.

**Pad.** The strip is above the knobs, with a gap of 2 pixels. It is 13 pixels high, or 16 on a pad with 230 pixels or
more. It took its height from the prompt, so the knobs, the steps and the fader kept their size. Since
[F14](F14-description-on-hover.md), the pad has no prompt, and the last column of the table is only a record.

| Window | Pad with the sequencer | Strip | Cell | Text | Height for the prompt, before and after |
|---|---|---|---|---|---|
| 800 x 512 | 114 x 192 | 13 | 21 | `Tx`, `Sh`, `Fx`, `Fi` | 19, 4: no prompt |
| 800 x 512, sequencer hidden | 114 x 194 (calculated) | 13 | 21 | the same | 21, 6: no prompt |
| 1180 x 756 | 196 x 270 | 16 | 39 | full names, `Texture` at 90 % width | 40, 22: one line |
| 1600 x 1024 | 288 x 400 | 16 | 62 | full names | 77, 59 |

- **Text and marks.** A cell has a gap of 1 pixel and an outline of 1 pixel at each side. Inside, 5 pixels at the right
  are only for the marks: the diamond (5 x 5) at the top, the lock (5 x 6) below it. Both fit in a strip of 13 pixels.
  The text has the rest: 12 pixels at 800 x 512, 30 at 1180 x 756, and 53 at 1600 x 1024. `Texture` needs 33 pixels in
  `typeTiny`, and the short names need 12 at most. Marks and text thus do not touch (calculated from measured widths).
- The strip shows the full names if each fits with 90 percent of its width or more. If not, it shows all four short
  names. One letter is not possible: `S` is also the Solo button.
- A pad with an old sound has no strip. Its knobs have the same place as on the other pads.

### Quality test

- The task in [quality/README.md](../../quality/README.md) asks for 16 knobs on four pages. The example and the table
  get the object of the answer and the usual order. `fx` is never an empty text.
- `prompts.tsv` and `prompts-gate.tsv` stay, because no prompt names a knob. The prompts are thus equal for both
  formats.
- New answers go into `quality/results-16/<name>`. The 229 stored parts in `quality/results` stay as a record of the
  format with 4 knobs.
- `octet_render --check` reads a text as a pasted part, so it accepts 4 and 16 knobs. The app refuses an answer with 4
  (G4). The new option `--knobs 16` also refuses it. `measure.sh` uses this option for a folder in `quality/results-16`.
  If not, an answer with 4 knobs counts as good, and the rate for Q4 is too high.
- `octet_render --check` prints the knob page of each knob: `knob 14, Filter 2, Reso: changes the sound`. A silent knob
  is a failure of the first try, as today.
- `ProviderMeasurement.cpp` finds a silent knob with the text "does not change the sound". It must also find "do not
  change the sound". The report gets a table with the silent knobs of each knob page.
- [test-knob-pages.md](../../quality/test-knob-pages.md) has the commands for the runs that only the owner can start.
- The targets of Q4 stay. If the rate of silent knobs for each knob stays the same, the small model falls from 84 to
  about 64 percent on the first try (calculated).

### Together with F8 and F9

F8 and F9 were built at the same time as F7, with 4 knobs. The modules of F8 need no change. The 18 presets of the
factory library keep their 4 knobs, as each old sound.

[F9](F9-module-instructions.md) had 11 complete recipes with 4 knobs. An answer now needs 16, so these recipes would
teach a wrong form. They are now short examples of a technique: the same code, with plain numbers in the place of the
knobs. Some of them have an effect.

The limit of F9 for the reference text is 62,500 bytes, and before [F10](F10-more-modules.md) it was 56,000. Two rules
keep the text below it:

- The text with the modules does not have the examples that a module replaces: "Granular pad", "Granular sparks",
  "Blown", "Bowed" and "Noise texture". The text without the modules has them.
- The recipes "FM pluck" and "Smear" are gone, because no track of the first test of F9 used `syn_fm`, `lpgate` or
  `syn_wave`.

| Part of the reference text (measured) | Bytes |
|---|---|
| The introduction, the choice of a module, the opcodes and all rules | 47,026 |
| Five complete recipes with 16 knobs | 8,601 |
| Twelve examples of a technique: the hand drum and eleven with modules | 6,072 |
| Sum | 61,699 |

If the text gets above the limit, remove one more example. Nobody examined if a model uses the modules as well with the
short examples as with the complete recipes.

## Limits and errors

| Case | Result |
|---|---|
| The user turns Room to 0, and Room size does nothing after that | This is normal and gives no message. The check examines only new versions |
| The host moves `knob5` to `knob16` of an old sound | No effect. When a new sound plays, its values replace the ones of the host |
| The version changes before the interface shows it | A drag, a value, a reset or a lock of a knob of the version before does nothing |
| The version changes while the user drags | A drag of a knob ends, because the same place can have a different knob. A drag of the volume or the pan continues |
| The user opens a different session in the same window | A track with the same id keeps the knob page. This changes only the view |
| Four long envelopes at their maximum together | The load can be higher than in the check. The overload protection stays the last protection |
| The check needs more than 60 seconds | The part is refused, and the model gets the reason one time (G6) |
| An older GrooveLM gets a pasted part with 16 knobs | It refuses the text: `The member "knobs" must be a list of 4 knobs.` |

## Changes of requirements

| Id or text | Change |
|---|---|
| K1 | A new sound has 16 knobs on four knob pages. An old sound has 4 |
| K4 | A lock goes into the new version only if both have the same number of knobs. If not, the track shows a message |
| K5, H5 | 320 parameters, and the rule for new parameters |
| K7 | The second test, the state "hidden by a lock", and one repair at most |
| G4 | An answer has 16 complete knobs on four pages. A pasted part has 4 or 16 |
| G5 | The new method of the check |
| D4, H6 | The session format has the version 3 and reads 1 and 2 |
| P1, P2 | The preset format has the versions 1 and 2 |
| U2, U4, U6 | The knob pages on the pad and in the side panel, their keys and their names |
| [status.md](../status.md), "Known limits" | Automation of an old sound moves different knobs of a new sound. The index of "Bypass" changes in the VST3 |
| [architecture.md](../architecture.md) | "Time" (step values for each knob), "Generation", "Checks before a part plays", "Session state" (version 3), "Presets", and the host parameters |
| Other specs | F3: the number of knobs, the version 2, "(4 knobs)". F4: "four complete knobs", the place of a knob, the locks. F6: the mask, the 128 parameters, `iK1` to `iK4`, the row above the knobs, the names for the screen reader. F9: short examples in place of the complete recipes, see [Together with F8 and F9](#together-with-f8-and-f9) |

## Tests

| File | Tests |
|---|---|
| `tests/core/model_test.cpp` | `KnobList`: the sizes 4 and 16, the loops, equality, an index of 15 in a list of 4. `pageOfKnob` |
| `tests/core/part_json_test.cpp` | A round trip with 4 and with 16 knobs and with step values on the knobs 9 to 16. The object and the list. Each text of the table of problems. An answer of a model with 4 knobs is refused. A locked knob of an old sound does not go into a text with 16 knobs, and the opposite. `values` has 4 entries for a part with 4 knobs |
| `tests/core/session_codec_test.cpp` | Version 2 gives 4 knobs, version 3 gives both. A list with 7 entries gives 16 knobs. Version 4 gives the message |
| `tests/core/preset_test.cpp` | Each row of the version table. A version 1 with 16 knobs is refused. An old patch on a new sound and the opposite remove the step values. `values` has 4 entries in version 1 |
| `tests/core/composition_test.cpp` | 4 to 16, 16 to 4 and 16 to 16 with step values on each knob page. The other step settings always stay |
| `tests/core/sequencer_test.cpp`, `engine_test.cpp`, `engine_realtime_test.cpp` | Step values on the knobs 9 to 16. The places without a knob start at 0.5. No allocation and no lock with a part of 16 knobs |
| `tests/core/pattern_edit_test.cpp`, `session_controller_test.cpp` | A value for knob 5 of an old sound is refused. Undo after a change between an old and a new version. A knob above the size changes nothing |
| `tests/core/generation_test.cpp` | Each sentence of the message, in a plugin and without a host. An old sound with a lock: no section LOCKED KNOBS, no lock in the result, no second check, and the old version keeps its lock. A lock during the check. A different version while the model writes: the source counts for the sentences 2 and 3, and the version that plays for sentence 4. A first answer with a silent knob: the repaired version shows the sentences again. A preset with only a patch in both directions. A pasted old sound on a new sound with locks. 16 to 16 keeps a lock on each knob page. `silent` starts one repair, `hiddenByLock` none |
| `tests/core/generation_prompt_test.cpp` | The current sound with 4 and with 16 knobs. `parsePart` reads the new object. The locked knobs. The schema is valid JSON with 1,232 bytes |
| `tests/csound/internals_test.cpp`, `instrument_test.cpp` | The code for Csound of an old sound is equal to the text of today. `kK16` and `iK16` have the exact values of the knob and of a step |
| `tests/csound/check_test.cpp` | A runaway level at each end of one knob of each knob page: the error names the knob. A knob that fails alone while a second knob of its page hides the error. An error that comes after the first audible difference. A knob without use. Room size with Room at 0: unlocked and locked. One knob with too much memory at its maximum: the error names this knob, and the same thread then renders the other knobs without an error. A release with a note of 16 beats. The result of the old method for the stored parts of one model. 44.1, 96 and 192 kHz. Cancel during each step |
| `tests/csound/examples_test.cpp` | The five recipes and the six examples have 16 audible knobs. The technique examples compile and have no knob variable. No click after a fast change of each knob. The usual order: `Cutoff` is Filter 1, `Reso` is Filter 2, `Attack` is Shape 1 |
| `tests/csound/realtime_test.cpp` | 64 voices of each example with 16 step values on all steps, without a call of the system allocator |
| `tests/integration/render_test.cpp` | `session-v2.octet` (new, a copy of the present `default.groovelm`) and `session-v1.octet` give equal samples. This replaces the comparison of version 1 with `default.groovelm`, which now has other sounds. A save as version 3 and a load do not change the samples |
| `tests/integration/provider_measurement_test.cpp` | Both texts for silent knobs, and the table for each knob page. `answer.json` is a good answer with 16 knobs |
| `tests/CMakeLists.txt` | `octet_render --check --knobs 16` refuses a list of 4 knobs. Without the option it accepts the list |
| `app/tests/ParameterTests.cpp` | 320 parameters. A stored list of the 128 old ids with their indexes. Id 128 is `s01.knob5`, id 319 is `s16.knob16`. A new label of Filter 3 changes the name of Shape 2 with the same label. An old sound with two equal labels keeps its names |
| `app/tests/AudioUnitTests.cpp`, `Vst3HostTests.cpp` | The first 128 entries are equal to a stored list. The VST3 has 321 parameters |
| `app/tests/KnobPageTests.cpp` (new) | Each track has its own knob page, and the pad and the side panel agree. The keys 1 to 4 on a pad, its knob, its fader and its strip, on the buttons, and in a value field and the prompt. Return on the strip selects the track. The new name of the control with the focus. The focus after the strip and the buttons go away, and between the pages "Track" and "Step". A change during a drag ends the gesture on the first parameter. Duplicate, and a track that comes back. An old sound has no strip. The marks do not cross the text. All names for the screen reader. A click does not mark the project as changed. No overlap at the three sizes. The names of the five pasted parts. A movement of a hidden knob by the host repaints nothing |
| `app/tests/KnobPageTests.cpp`, `StepPageTests.cpp` | A step value on the knob page Filter. The marks for the selected step. `Reset all` removes the values of all knob pages. The knobs have the same bounds on both pages. Undo of a value on a hidden knob page keeps the knob page |
| `app/tests/PresetViewTests.cpp` | "(4 knobs)" and "(drums, 4 knobs)" |

`octet_ui_snapshot` gets the scenes `knob-page-filter`, `knob-pages-marks` (locks and step values), `four-knob-track`,
`knob-pages-step`, `knob-pages-audio` (with a file of F5) and `knob-pages-full` (16 tracks during a recording, with
long names of knobs, an old sound and an empty track) in the three sizes.

## Work steps

Each step builds and passes all tests. After the steps 1 to 5, the interface looks as before. A pasted part with 16
knobs then shows only its knobs 1 to 4. Do not give a build of the steps 3 to 5 to a user.

1. Add the 192 host parameters: `Param`, the names, `kPerSlot`, the 16 new groups and the stored lists of the old
   parameters. `kKnobCount` is still 4, so the new parameters have neutral names and no effect. This step comes first,
   because the loops to `kKnobCount` read one parameter for each knob.
2. Add the four hand-written parts and the part "Glide" to `tests/csound/knob-pages`. Set `kKnobCount` to
   16 together with `KnobList` and all other rows of the table in [Data](#data). Let the interface use `kKnobsPerPage`.
   All parts still have 4 knobs. Compare the samples of the stored sessions and parts one time with the build before.
3. Add the session version 3, the preset version 2 and pasted parts with 16 knobs. Add `session-v2.octet`. An answer of
   a model still has 4 knobs.
4. Add the rules for locks, step values and messages between 4 and 16 knobs.
5. Add the new check with the second test, the long notes and `KnobEffect`.
6. Add the knob pages to the interface, the keys, the names and the code text. Test with the five pasted parts.
7. Change the schema, `parsePart` for answers, all texts for the model and the recipes in one step.
8. Rewrite the six examples, measure their gains and write `default.groovelm`.
9. Change `quality/` and the measurement tool. The owner then starts a small run.
10. Add the pictures. Correct the other specs and status.md, architecture.md, features.md and the README.

## Not in this version

- A button that converts an old sound, and more or fewer knobs than 4 or 16.
- One key or click that shows the same knob page on all tracks.
- The selected knob page in the session, names of knob pages that the user selects, and a move of a knob to a different
  place.
- Knob pages for single drums of a kit. One filter and one set of effects act on the full kit.
- A stricter test for weak knobs. A knob passes also if it only changes the phase. First listen to the weak knobs of a
  real run.
- A mark on a silent knob in the interface. The message names it.

## To examine first

The owner starts the runs with a model with [these commands](../../quality/test-knob-pages.md). No request with 16 knobs
went to a provider yet.

| Fact that is not verified | How to examine it | Who |
|---|---|---|
| Models write 16 useful knobs, in the usual order | A run with 10 prompts and one large model, then the 50 prompts. It costs money. Count the silent knobs for each knob page, and measure the time and the tokens | Owner starts it |
| A small model still reaches 80 percent (Q4) | The same run with a small model. If it does not, correct STARTING VALUES first | Owner starts it |
| Each provider accepts an object with `$defs`. This is most uncertain for OpenRouter and for the agent tool | One request with each provider | Owner starts it |
| The answer is better if `knobs` comes before `voice` in the schema | Ten prompts with both orders | Owner starts it |
| A model moves the 4 knobs of an old sound to the correct knob pages, and the sound stays | Adapt 10 stored parts with "darker". Compare the code, and listen | Owner |
| The real load of 16 tracks with 16 knobs, and the time of the check on an older computer | Measure the parts of the run on an M1 and on an Intel Mac | Person |
| Logic Pro and one VST3 host keep the automation of the old 128 parameters, show all 320, and stay fast | Record automation with the build before F7, install the new build, and compare | Person, DAW |
| Which VST3 hosts use the index of a parameter. There is a report only for Renoise | The same test in more hosts, also for "Bypass" | Person, DAW |
| Hosts give the keys 1 to 4 to the editor while a pad has the focus | Test in the same two hosts | Person, DAW |
| The five recipes and the six examples sound good, and each knob is useful | Listen to each knob from its minimum to its maximum | Person |
| `Tx`, `Sh`, `Fx` and `Fi` are clear, and the marks are easy to see | Look at the pictures at 800 x 512 and 1180 x 756 | Person |
| A screen reader reads the strip and the buttons, and it tells the new knob page after the keys 1 to 4 | Test with VoiceOver | Person |
