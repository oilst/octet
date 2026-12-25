# F3: Store a track as a preset

The [common rules](README.md) apply. This spec uses their words "patch", "composition" and "step value".

## Goal

The user stores the sound, the notes, or both of a track in a file, and loads the file into any track of any session.
The standalone app and the plugins use the same files. A load always makes a new version, so the user can go back.

## Behaviour

### The Presets menu

One menu has all commands. It opens from three places:

- a new button on each pad, between Generate and "...". Its title is "Presets of track 3", its tooltip is "Save or load
  a preset". A click also selects the track, because the side panel shows the messages.
- the menu "..." of the pad: the submenu "Presets" replaces "Load an example"
- the side panel: the button "Presets" replaces "Examples". Its tooltip is "Saves this track as a preset, or loads a
  preset or an example."

| Item | Content | Disabled if |
|---|---|---|
| Save as preset | Submenu: "Patch and composition...", "Only the patch...", "Only the composition..." | The track has no version. The two items with a composition also need a note in the part |
| Patch and composition | Submenu with the presets of this kind | The backend of the session is not available |
| Patches | The same | The same |
| Compositions | The same. Without a sound on the track, the first line is "Load a patch first" and all items are disabled | The same |
| Examples | The examples of the backend, as today | Never |
| Not usable (2) | One disabled item for each file that Octet cannot read, with the reason. It shows only if there is such a file | Never |
| Show presets in Finder | Opens the folder, and makes it first if it does not exist | Never |

- An item shows the file name without the extension. The order is alphabetical, with "Bass 2" before "Bass 10".
- If a preset has drum notes or a patch for drums, its item has the addition "(drums)".
- A patch of a different backend is disabled: `Fat bass (needs the backend "other")`.
- An empty submenu has the disabled item "No presets".
- Octet reads the folder each time the menu opens, so the presets of a different program with Octet are also there.

### Save

1. The user selects a save item. Octet copies the version that plays at this moment.
2. A small window opens in the middle of the editor. The rest of the editor is darker and not active.
3. The user presses Return or "Save". Octet writes the file, and the window closes. The session does not change.

| Part of the window | Text |
|---|---|
| Heading | "Save a preset" |
| Line below it | "Patch and composition of track 3", "Patch of track 3", or "Composition of track 3, without step values" |
| Field "Name of the preset" | The proposed name, all selected. 60 characters at most |
| Message | One line, empty at the start |
| Buttons | "Save", "Cancel" |

- The proposal is the title of the part. If this name exists, the proposal has the next free number: "Fat bass 2".
- If the user types a name that exists, "Save" writes nothing. The message is `A preset with the name "Fat bass"
  exists.`, and the button becomes "Replace". A second press replaces the file. A change of the name brings "Save" back.
- If no usable character is in the name, "Save" is disabled and the message is "Type a name."
- If the write fails, the window stays open with the message "Octet could not write the preset. Examine the free space
  and the permissions of the folder."
- Escape, "Cancel" and a click outside close the window. The focus goes back to the control that had it.

### Load

A click on a preset starts the load. The track shows "checking" and "loading", as for a pasted part. The old version
plays until the new one is ready, and Cancel stops the load. After it, the state is, for example, "preset v4".

| Preset | Track with a version | Empty track |
|---|---|---|
| Patch and composition | The sound, the notes and the step values are the ones of the preset | The same |
| Only a patch | The sound changes, the notes stay | Octet adds a test pattern |
| Only a composition | The notes change. The sound stays, with its knobs and locks | Refused |

- The prompt follows the patch: a preset with a patch puts its prompt in the prompt field. If its prompt is empty, the
  field becomes empty, but text that the user typed stays. A composition does not change the field.
- The tempo, the scale and the global length of the session do not change. The notes move to the scale of the session at
  play time (T5). If a composition is longer than the global length, its last steps are hidden.
- Volume, pan, mute, solo, the checkboxes of F2 and F4, and the audio file of F5 are not in a preset. A load does not
  change them, but a preset counts as first sound (F4).

| Case | Message on the track |
|---|---|
| Test pattern | "The track had no notes, so Octet added a test pattern." |
| Drum patch with pitched notes | "The patch is for drums, but the notes are pitched." |
| Pitched patch with drum notes | "The patch is for pitched notes, but the notes are drums." |
| A knob does nothing (K7) | As today: "Knob 2 (Open hat) does not change the sound." The part plays, without a repair |
| The check fails (G7) | As today: "The new part did not pass the check. Reason: ... Version 3 continues." |
| Only a composition, no sound | "Octet cannot load the preset. Reason: The track has no sound. Load a patch first. The track stays empty." |
| Different backend | `Octet cannot load the preset. Reason: The patch needs the backend "other". Version 3 continues.` |

The menu prevents the last two cases. The controller also refuses them, because the session can change while the menu is
open.

## Decisions

| Decision | Source |
|---|---|
| A "Presets" button on each track. Three kinds: both, only patch, only composition | owner |
| A patch load keeps the notes, a composition load keeps the sound. Each load is a new version | owner |
| One file for each preset, one folder for the app and the plugins | owner |
| A small window proposes the title of the track as name. Return accepts it | owner |
| Only a patch into an empty track: test pattern. Only a composition: refused. A composition has no step values | owner |
| Examples are in the same menu. The row of the side panel has no space for a fourth button | spec |
| The name window is a component in the editor, as `ModelSetup`. A system window of a plugin can go behind the host | spec |
| The name is only the file name, and the track gets the title of the patch. The user can rename the file, and its name can contain the name of a person or an artist | spec |
| A proposal is always free, and "Replace" needs a second press. Return must accept the proposal, and no file may get lost | spec |
| All kinds share one folder and one set of names. This is the simplest rule in the Finder | spec |
| Knobs from a preset have no lock, and locked knobs of the track do not replace them. A lock belongs to the sound before | spec |
| The check examines each preset, also a complete one. The file can come from a different person or computer (Q6, G5) | spec |
| The prompt follows the patch, because it describes mostly the sound | spec |
| A drum patch can join pitched notes. In a test, only 6 of 160 such parts did not pass the check | spec |
| The file has two halves and does not use the format of "Copy track". That format refuses a half, and it knows only the code sections of Csound | spec |
| The gain is not in the file, because the check measures it again (G8) | spec |
| The menu lists unusable files. A preset must not disappear without a reason | spec |

## Design

### The file

- Folder: `~/Library/Application Support/Octet/Presets`, next to `model.json`. Subfolders and hidden files do not count.
  The temporary files of `replaceWithData` are hidden and have the same extension.
- Name: `<name>.octetpreset`. Content: one JSON object in UTF-8, 2,000,000 bytes at most.
- `format` is `"octet-preset"`, and `version` is 1. It is independent of the version of the session.
- The members `patch` and `composition` give the kind. One of them must exist. Unknown members are ignored. A change
  that an older Octet would read incorrectly needs a new version.

Only a patch:

```json
{"format": "octet-preset", "version": 1,
 "patch": {"title": "Dark pluck", "pitched": true, "backend": "csound",
  "provider": "Claude API", "model": "claude-opus-5-6", "prompt": "dark short pluck, a little drive",
  "knobs": [
   {"label": "Cutoff", "min": 200, "max": 8000, "def": 1400, "value": 900, "unit": "Hz"},
   {"label": "Decay", "min": 0.05, "max": 1.5, "def": 0.3, "value": 0.3, "unit": "s"},
   {"label": "Drive", "min": 0, "max": 1, "def": 0.2, "value": 0.35, "unit": "%"},
   {"label": "Space", "min": 0, "max": 0.8, "def": 0.3, "value": 0.3, "unit": "%"}],
  "code": [
   {"name": "voice", "text":
    "k1 linsegr 0, 0.01, 1, iK2, 0, 0.1, 0\na1 vco2 iVel*k1, iFreq\naL moogladder tanh(a1*(1+kK3)), kK1, 0.3\naR = aL"},
   {"name": "fx", "text":
    "aWL, aWR reverbsc aL, aR, 0.75, 8000\naL = aL + aWL * kK4\naR = aR + aWR * kK4"}]}}
```

Only a composition:

```json
{"format": "octet-preset", "version": 1,
 "composition": {"pitched": true, "key": {"root": 9, "mode": "minor"}, "bars": 1, "steps": 12, "off": [6],
  "stepSettings": [{"step": 3, "shift": 0.25}],
  "notes": [{"t": 0, "dur": 0.25, "note": 45, "vel": 0.9}, {"t": 0.75, "dur": 0.5, "note": 52, "vel": 0.7},
            {"t": 1.5, "dur": 0.25, "note": 57, "vel": 0.8}]}}
```

A patch and a composition: one object with both members. Only here, `stepSettings` can have step values. This example
sets knob 1 to 2500 Hz on step 3. The members "..." stand for the members of the examples above:

```json
{"format": "octet-preset", "version": 1,
 "patch": {"...": "as in the first example"},
 "composition": {"...": "as in the second example",
  "stepSettings": [{"step": 3, "shift": 0.25, "values": [2500, null, null, null]}]}}
```

`composition` has the same members as the part of a session with the version 2. F6 defines the names in `stepSettings`.
`pitched`, `key`, `bars` (1 to 4, or 8), `steps` and `notes` are necessary, because a wrong guess changes the music.
`off` and `stepSettings` are optional, with the limits of a session.

| Member of `patch` | Meaning | Missing or bad |
|---|---|---|
| `title` | `Part::title`, 18 characters at most | "Track" |
| `pitched` | `Part::pitched` of the stored track. It selects only the test pattern and the messages | Refused |
| `backend` | `TrackVersion::backendId` | Refused |
| `provider`, `model` | The writer of the sound (M6). Empty for an example or a pasted part | Empty |
| `prompt` | `TrackVersion::prompt`, not the text in the prompt field. For an adapted version (F4), it is the last request | Empty |
| `knobs` | Four knobs with the limits of `readKnob`. A member `locked` has no effect | Refused |
| `code` | The list of sections, as in a session. One section must have text | Refused |

### The core

New files `core/include/octet/core/Preset.h` and `core/src/Preset.cpp`, without JUCE and without file access:

```cpp
struct Patch { std::string title, backendId, provider, model, prompt; bool pitched; TrackCode code;
               std::array<Knob, kKnobCount> knobs; };
struct Composition { bool pitched; Scale scale; int bars; int steps; std::vector<Note> notes;
                     std::vector<int> mutedSteps; std::vector<StepSettings> stepSettings; }; // StepSettings: F6
struct Preset { std::optional<Patch> patch; std::optional<Composition> composition; };
enum class PresetContent { patchAndComposition, patch, composition };
struct PresetLoadResult { std::optional<Preset> preset; std::string error; };
struct JoinResult { TrackVersion version; std::string note; }; // the note is for the user

Preset makePreset(const TrackVersion&, PresetContent); // without locks; step values only with both halves
std::string writePreset(const Preset&);
PresetLoadResult parsePreset(std::string_view text);   // never throws; ignores step values without a patch
/// `source` is the current version of the track, or null. The preset must have a patch if it is null.
JoinResult joinPreset(const Preset&, const TrackVersion* source, const Scale& sessionScale);
```

`Preset.cpp` uses the readers and writers of [PartJson.cpp](../../core/src/PartJson.cpp), so that a session, a pasted
part and a preset have the same limits. `json_io.h` gets functions for the knobs, the code list and the composition. The
check of the knobs in `findStructureProblem` becomes a function of its own.

`joinPreset` makes a complete version. The copy of a source composition is `copyComposition` from F4:

| Member | Patch and composition | Only a patch | Only a composition |
|---|---|---|---|
| Title, code | Preset | Preset | Source |
| Knobs: label, unit, range, starting value, value | Preset | Preset | Source |
| Knobs: lock | Off | Off | Source |
| Pitched flag, scale, notes, `bars`, `steps` | Preset | Source, or the test pattern | Preset |
| Mutes, shifts, retrigs, conditions | Preset | Source | Preset |
| Step values | Preset | Source, if the label, the unit and the range of the knob are equal | None |
| Notes of the model for "Reset notes" (`modelNotes`, F6) | None | Source | None |
| Gain | From the check | From the check | From the check |
| Prompt, provider, model | Preset | Preset | Source |
| `adaptedFrom` (F4) | None | None | Source |
| Backend; origin | Session; `preset` | Session; `preset` | Session; `preset` |

If there is no source or its part has no note, a patch gets the test pattern: 1 bar, 16 steps, the scale of the session,
no mutes, no step settings and no `modelNotes`, also if the source has them. The numbers are start / duration / note /
velocity, and R is 48 + the root of the scale.

- Pitched: 0 / 0.9 / R / 0.9, 1 / 0.45 / R / 0.8, 2 / 0.9 / R + 12 / 0.9, 3 / 0.45 / R / 0.8.
- Drums, all with the duration 0.25: kick 36 at 0 and 2 (0.9), snare 38 at 1 (0.8), clap 39 at 3 (0.8), closed hat 42
  at 0, 0.5, 1, 1.5, 2, 2.5 and 3 (0.5), open hat 46 at 3.5 (0.6). Many drum patches have a knob for the clap or the
  open hat.

### The controller

`void SessionController::loadPreset(std::uint64_t id, Preset)` follows `importPart` in
[SessionController.cpp](../../core/src/SessionController.cpp). It does nothing if `backendProblem` is not empty.

1. It refuses a composition without a sound of the session backend, and a patch of a different backend, with `fail`.
2. It calls `joinPreset` and fills a `Change`: `isNew = true`, `keepsLocks = false`, `importNote` = the note, and
   `newPrompt` = the prompt of the patch if it is not empty. `Change` gets the members
   `std::optional<Preset> preset` and `int sourceVersion` (0 for none). `versionsInUse` returns `sourceVersion`, so the
   source stays in the list.
3. It starts the stage `check`. The next stages are the ones of today.

The user and the host can change the source during the check and the load: a note, a mute, a knob or a lock. If the
preset has only one half and there is a source, `finishCheck` and `finishChange` thus call `joinPreset` again with the
source of this moment. They keep the measured gain and use the new note for the user. If the composition changed,
`finishChange` uses the new notes with the loaded instrument, as in F4. A new load and a new check are not necessary,
because an edit has none either (F6). `finishCheck` does this only after a check that passed.

If the new version does not load, it stays in the list, as today (G7).

### The origin `preset`

`VersionOrigin` gets the value `preset`. These places must know it:

| Place | Change |
|---|---|
| `name(VersionOrigin)` in `Model.cpp` | "preset", for the file, the state text and the version list |
| `readOrigin` in `SessionCodec.cpp` | Add it to the list. If not, an opened session shows "imported" |
| `hasExaminedText` in `Model.h` (F2) | False. `describeOtherTracks` and `needsNameCheck` use it, and F4 uses it for the title, the prompt and the comments (G2). Before the start, make sure that no place compares with `imported` directly |
| `switchVersion` (F4) | The origin is not `example`, so a preset counts as first sound without a change |
| Comment of `TrackVersion::provider` in `Model.h` | A preset can have a provider |

An Octet without F3 reads the origin as `imported`. This is safe (G2), so the version of the session format stays.

### The app

New class `PresetStore` in `app/src/plugin/PresetStore.h` and `.cpp`. It works on the message thread, as the session
files:

```cpp
explicit PresetStore(juce::File folder);
static juce::File defaultFolder();
struct Entry { juce::String name; std::optional<Preset> preset; juce::String problem; };
std::vector<Entry> list() const;                         // in the order of the menu (compareNatural)
static juce::String legalName(const juce::String& name); // empty if nothing is left
juce::String freeName(const juce::String& title) const;
bool exists(const juce::String& name) const;
bool save(const juce::String& name, const std::string& text) const;
void showInFinder() const;
```

- `legalName` uses `File::createLegalFileName`, and removes spaces, "." and "~" at the start and spaces at the end.
  `getChildFile` reads a name with "~" at the start as an absolute path. `freeName` gives "Track" if nothing is left.
- The file is `getChildFile(name + ".octetpreset")`. `withFileExtension` would cut a name such as "Bass 2.0".
- `save` uses `replaceWithData`, so no program sees half a file. Then it compares the size of the file with the text,
  because `replaceWithData` does not report a short write.
- `list` looks at the size before it reads a file. It uses the first 500 files. If there are more, the menu has the
  disabled item "Octet shows only the first 500 presets."

`PluginProcessor` owns the store. Its constructor gets the second argument
`juce::File presetFolder = PresetStore::defaultFolder()`. `makeProcessor` in `ShellTestSupport.h` and `Stage` in
`UiSnapshot.cpp` give a temporary folder, so that no test uses the folder of the user.

| File in `app/src/ui` | Change |
|---|---|
| `TrackActions` | `makePresetMenu` (public, for the tests), `showPresetMenu`, `loadPreset`, and the callback `onPresetSave(Preset, juce::String proposal, juce::String description)`. `showExampleMenu` goes away |
| `PresetNameWindow` (new) | The name window. It covers the editor, takes the focus and calls the store |
| `PluginEditor` | Owns the window and connects `onPresetSave`. `keyPressed` and `setContentAccessible` treat it as `setup_` |
| `TrackPad` | `PresetButton` with a drawn icon (a bookmark), as `GenerateButton`. The row has six cells of `min(24, (width - 5 * spaceXs) / 6)`, about 15 px in the smallest window |
| `SidePanel` | The button "Presets", and the tooltip of Generate |

A save copies the version in `SessionGate::edit` and writes the file after the lock is free. It does not use
`editSession`, so the host hears of no change. A load uses `TrackActions::edit` (H6). A menu item keeps the preset that
the menu read, so the file can disappear in the meantime. The audio thread has no new work.

## Limits and errors

The menu shows these texts after the file name, for example "Fat bass: This is not an Octet preset."

| Case | Result |
|---|---|
| Octet cannot read the file; it has more than 2,000,000 bytes | "Octet could not read the file."; "The preset is too large." |
| No JSON | The text of `parseJson`: "The JSON text has an error near line 3." |
| `format` is different, or `version` is not a number | "This is not an Octet preset." |
| `version` is higher than 1 | "A newer version of Octet made this preset. Update Octet to load it." |
| `version` is lower than 1 or not a whole number | "This preset has an unknown format version." |
| No half | "The preset has no patch and no composition." |
| Bad patch | "The patch has no code.", "The patch has no backend.", or the texts of the pasted part for `pitched` and the knobs |
| Bad composition | The text of the pasted part for `pitched`, `The member "key" is not a scale.`, "The composition has no usable length.", "The composition has no usable notes.", "The composition has more than 400 notes." |
| The folder does not exist, or Octet cannot read it | The same as an empty folder |
| Two programs save the same new name at the same moment | The last file stays. This is a known limit |
| "fat bass" and "Fat bass" | The file system decides. On a usual Mac disk, this is the same name |
| The user stores a drum patch that plays pitched notes | Its member `pitched` is true. This is a known limit |
| The user removes the track or opens a session during the load | The load stops, as for a pasted part |
| A generation runs on the track | It continues, and its result comes later, as today (G9) |
| The editor closes while the name window is open | Octet saves nothing |
| The host has a sandbox | The folder is in the container of this host, as `model.json`. Octet does not see the other presets there. "Show presets in Finder" shows the folder of this host |

## Changes of requirements

- [status.md](../status.md) has no id for presets. Add the section "Presets":
  - P1: The user saves the patch, the composition or both of a track as a file.
  - P2: A load makes a new version and changes only what the preset contains. The check examines each preset.
  - P3: The app and the plugins use the same folder. A bad file does not stop the use of the others.
- [status.md](../status.md), G2: name presets in the note. No other requirement changes.
- [architecture.md](../architecture.md): a section "Presets" with the folder, the two halves and the repeated join. Add
  presets to the changes of the user in "Generation".
- [features.md](../features.md): the tick, and remove the last paragraph of F3 about the format of a copied track.
- Tooltip of Generate without a model: "Opens the model settings. Paste track and Presets work without a model."
- Tooltip of "..." on the pad: "Duplicate, remove, move, copy or paste this track, or use its presets".

## Tests

| File | Tests |
|---|---|
| `tests/core/preset_test.cpp` (new) | A round trip for each content loses only the locks, the gain and the step values of a half. The first two examples of this spec. Each text of `parsePreset`. Deep lists, bad UTF-8, `1e999` and wrong types never throw. Each column of the join table, with a different value in each member of the two sides. Step values stay only with an equal knob. The test pattern: pitched, drums, root 0 and 11, no source, a source without a note. The two messages for a mix |
| `tests/core/session_controller_test.cpp` | Each kind makes a new version, and the old one plays until then. A failed check and Cancel keep the old version. A locked knob does not replace a knob of a patch, but it stays with a composition. Changes of a note, a mute, a knob and a lock during the check and during the load are in the new version (`checkGate`, `loadGate`). The source stays in a full list. The two refused cases. The prompt field after each kind, with typed text and with an empty prompt |
| `tests/core/model_test.cpp`, `session_codec_test.cpp` | `hasExaminedText` is false. The origin stays after a save and a load |
| `tests/core/generation_prompt_test.cpp`, `generation_test.cpp` | The title and the prompt of a preset are not in the request for a different track. Its prompt goes through the name step (G2) |
| `tests/csound/examples_test.cpp` | The patch of each example passes the check with the test pattern |
| `app/tests/PresetStoreTests.cpp` (new) | Order, free name, legal names for "../x", "~x", ".x", "Bass 2.0" and "???". A bad file next to a good one, hidden files, no folder, a folder without write permission. A second store sees the new file |
| `app/tests/PresetViewTests.cpp` (new) | The items for each state of the track. A save with Return. "Replace" only with the second press. Escape, and the focus after it. No "project changed" after a save, one after a load. The keyboard and the names of the controls (U6) |
| `app/tests/GenerateViewTests.cpp` | "Presets" replaces "Examples". The test of the pad buttons passes with six cells |
| `octet_ui_snapshot` | The scenes "preset-name", "preset-name-exists" and "preset-loaded" |

Add the two new files of `app/tests` to `app/CMakeLists.txt`. The other folders use a file pattern.

## Work steps

1. Add the origin `preset` at all places, with the tests for the codec and the prompts.
2. Move the shared readers to `json_io.h`. The behaviour does not change, so all present tests must pass.
3. Add `makePreset`, `writePreset` and `parsePreset`.
4. Add `joinPreset`. It uses the test pattern `makeTestPattern` of F4.
5. Add `SessionController::loadPreset` with the repeated join.
6. Add `PresetStore` and the folder argument of `PluginProcessor`.
7. Add the menu with the load, in the side panel and in the menu "..." of the pad.
8. Add `PresetNameWindow` with the save.
9. Add the button on the pad, and look at the snapshots of all window sizes.
10. Correct the documents.

## Not in this version

- A browser with search, preview or delete. The user deletes and renames in the Finder.
- A load of one half of a complete preset, and "Paste track" for the text of a preset.
- A setting for the folder, subfolders, and a double-click or a drop of a preset file.
- Undo of a load with Command+Z. The user selects the version before.

## To examine first

| Fact | How to examine it |
|---|---|
| Which hosts run Octet in a sandbox | Save a preset in Logic Pro, GarageBand and one VST3 host. Look at the folder with "Show presets in Finder". If a main host has its own folder, tell the owner, because "one folder" is then not true there |
| The time of `list` on the message thread | Measure it with 500 files of 20 KB. If it is more than 50 ms, keep the parsed files with their date and size |
| The keyboard in the name window in a DAW | Type a name with a space. The transport of the host must not start |
| The test pattern with slow patches | 79 stored parts of two models and 4 examples passed the check at 120 BPM, 9 of them with a silent knob. Nobody listened to them. Listen to some pads with a long attack |
