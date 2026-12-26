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
| Save as preset | Submenu: "Patch and composition...", "Only the patch...", "Only the composition..." | The track has no version. The two items with a composition also need a note before the end of the track (`countNotes`) |
| Patch and composition | Submenu with the presets of this kind | The backend of the session is not available |
| Patches | The same | The same |
| Compositions | The same. Without a sound on the track, the first line is "Load a patch first" and all items are disabled | The same |
| Examples | The examples of the backend, as today | Never |
| Not usable (2) | One disabled item for each file that GrooveLM cannot read, with the reason. It shows only if there is such a file | Never |
| Show presets in Finder | Opens the folder, and makes it first if it does not exist | Never |

- An item shows the file name without the extension. The order is alphabetical, with "Bass 2" before "Bass 10".
- If a preset has drum notes or a patch for drums, its item has the addition "(drums)". With F7, a preset with an old
  sound also shows "(4 knobs)" or "(drums, 4 knobs)".
- A patch of a different backend is disabled: `Fat bass (needs the backend "other")`.
- An empty submenu has the disabled item "No presets".
- GrooveLM reads the folder each time the menu opens, so the presets of a different program with GrooveLM are also
  there.

### Save

1. The user selects a save item. GrooveLM copies the version that plays at this moment.
2. A small window opens in the middle of the editor. The rest of the editor is darker and not active.
3. The user presses Return or "Save". GrooveLM writes the file, and the window closes. The session does not change.

| Part of the window | Text |
|---|---|
| Heading | "Save a preset" |
| Line below it | "Patch and composition of track 3", "Patch of track 3", or "Composition of track 3, without step values" |
| Field "Name of the preset" | The proposed name, all selected. 60 characters at most |
| Message | Empty at the start. The window has space for two lines, and gets higher for a longer message |
| Buttons | "Cancel", "Save" |

- The proposal is the title of the part. If this name exists, the proposal has the next free number: "Fat bass 2".
- If the user types a name that exists, "Save" writes nothing. The message is `A preset with the name "Fat bass"
  exists.`, and the button becomes "Replace". A second press replaces the file. A change of the name brings "Save" back.
- The second press does not count in the first 0.5 seconds after the message or after the press before it. If the user
  still holds the Return key of the first press, this time is 2.5 seconds. A double-click or a key that repeats thus
  cannot replace a file.
- If a folder has the name of the file, "Save" writes nothing. The message is `A folder has the name "Fat bass". Type a
  different name.`, and there is no "Replace".
- If no usable character is in the name, "Save" is disabled and the message is "Type a name."
- If the write fails, the window stays open with the message "GrooveLM could not write the preset. Examine the free
  space and the permissions of the folder."
- Escape, "Cancel" and a click outside close the window. The focus goes back to the control that had it.

### Load

A click on a preset starts the load. The track shows "checking" and "loading", as for a pasted part. The old version
plays until the new one is ready, and Cancel stops the load. After it, the state is, for example, "preset v4".

| Preset | Track with a version | Empty track |
|---|---|---|
| Patch and composition | The sound, the notes and the step values are the ones of the preset | The same |
| Only a patch | The sound changes, the notes stay | GrooveLM adds a test pattern |
| Only a composition | The notes change. The sound stays, with its knobs and locks | Refused |

- The prompt follows the patch: a preset with a patch puts its prompt in the prompt field. If its prompt is empty, the
  field becomes empty, but text that the user typed stays. A composition does not change the field.
- The tempo, the scale and the global length of the session do not change. The notes move to the scale of the session at
  play time (T5). If a composition is longer than the global length, its last steps are hidden.
- Volume, pan, mute, solo, the checkboxes of F2 and F4, and the audio file of F5 are not in a preset. A load does not
  change them, but a preset counts as first sound (F4).

| Case | Message on the track |
|---|---|
| Test pattern | "The track had no notes, so GrooveLM added a test pattern." |
| Drum patch with pitched notes | "The patch is for drums, but the notes are pitched." |
| Pitched patch with drum notes | "The patch is for pitched notes, but the notes are drums." |
| A knob does nothing (K7) | As today: "Knob 2 (Open hat) does not change the sound." The part plays, without a repair |
| The check fails (G7) | As today: "The new part did not pass the check. Reason: ... Version 3 continues." |
| Only a composition, no sound | "GrooveLM cannot load the preset. Reason: The track has no sound. Load a patch first. The track stays empty." |
| Different backend | `GrooveLM cannot load the preset. Reason: The patch needs the backend "other". Version 3 continues.` |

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

- Folder: `~/Library/Application Support/GrooveLM/Presets`, next to `model.json`. Subfolders and hidden files do not
  count. The temporary files of a save are hidden and have the same extension.
- Name: `<name>.groovelmpreset`. Content: one JSON object in UTF-8, 2,000,000 bytes at most.
- `format` is `"octet-preset"`, and `version` is 1. It is independent of the version of the session. With F7, a preset
  with 16 knobs has the version 2, and all others keep the version 1. See [F7](F7-knob-pages.md#file-formats).
- The members `patch` and `composition` give the kind. One of them must exist. Unknown members are ignored. A change
  that an older GrooveLM would read incorrectly needs a new version.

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
`pitched`, `key`, `bars` (1 to 4, or 8), `steps` and `notes` are necessary, because a wrong guess changes the music. For
the same reason, a root that is not a whole number from 0 to 11 refuses the preset. A session limits such a root.
`off` and `stepSettings` are optional, with the limits of a session.

| Member of `patch` | Meaning | Missing or bad |
|---|---|---|
| `title` | `Part::title`, 18 characters at most | "Track" |
| `pitched` | `Part::isSoundPitched()` of the stored track. It selects only the test pattern and the messages | Refused |
| `backend` | `TrackVersion::backendId` | Refused |
| `provider`, `model` | The writer of the sound (M6). Empty for an example or a pasted part | Empty |
| `prompt` | `TrackVersion::prompt`, not the text in the prompt field. For an adapted version (F4), it is the last request | Empty |
| `knobs` | Four knobs (4 or 16 in the version 2, F7) with the limits of `readKnob`. A member `locked` has no effect | Refused |
| `code` | The list of sections, as in a session. One section must have text | Refused |

### The core

New files `core/include/octet/core/Preset.h` and `core/src/Preset.cpp`, without JUCE and without file access:

```cpp
inline constexpr std::size_t kMaxPresetBytes = 2'000'000; // parsePreset and PresetStore::list use it
struct Patch { std::string title, backendId, provider, model, prompt; bool pitched; TrackCode code;
               KnobList knobs; }; // 4 or 16 knobs (F7)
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
part and a preset have the same limits. `json_io.h` gets functions for the knobs, the code list and the lists of the
composition. The check of the pitched flag and the check of the knobs become two functions of their own. `parseJson`
needs linear time, also for a list with very many objects. `Json::parse` with a callback does not, and one such file
would stop the message thread for minutes.

`joinPreset` makes a complete version. The copy of a source composition is `copyComposition` from F4:

| Member | Patch and composition | Only a patch | Only a composition |
|---|---|---|---|
| Title, code | Preset | Preset | Source |
| Knobs: label, unit, range, starting value, value | Preset | Preset | Source |
| Knobs: lock | Off | Off | Source |
| Kind of the sound: pitched or drums (`Part::isSoundPitched()`) | Preset | Preset | Source |
| Pitched flag, scale, notes, `bars`, `steps` | Preset | Source, or the test pattern | Preset |
| Mutes, shifts, retrigs, conditions | Preset | Source | Preset |
| Step values | Preset | Source, if the label, the unit and the range of the knob are equal | None |
| Notes of the model for "Reset notes" (`modelNotes`, F6) | None | Source | None |
| Gain | From the check | From the check | From the check |
| Prompt, provider, model | Preset | Preset | Source |
| `adaptedFrom` (F4) | None | None | Source |
| Backend; origin | Session; `preset` | Session; `preset` | Session; `preset` |

`Part::pitched` is the kind of the notes, because it decides if they follow the scale (T5). The sound can be for the
other kind. `Part::mixed` is then true, so the next preset gives the correct message, and a save has the correct kind of
the patch. `mixed` is an optional member of a part in the session file and in the text of "Copy track". A model does not
get it. An adapted sound (F4) keeps it if the notes stay. A GrooveLM without F3 ignores it.

If there is no source, or if its part has no note before its end (`countNotes` is 0), a patch gets the test pattern of
`makeTestPattern`: 1 bar, 16 steps, the scale of the session, no mutes, no step settings and no `modelNotes`, also if
the source has them. Notes after the end do not count, because the check cannot hear them. The numbers are start /
duration / note / velocity, and R is 48 + the root of the scale.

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
   `std::optional<Preset> preset` and `int sourceVersion`. This number is 0 if there is no source, or if the preset has
   both halves and thus does not need it. `versionsInUse` returns `sourceVersion`, so the source stays in the list.
3. It starts the stage `check`. The next stages are the ones of today.

The user and the host can change the source during the check and the load: a note, a mute, a knob or a lock. If the
preset has only one half and there is a source, `copyEdits` thus calls `joinPreset` again with the source of this moment
(`joinAgain`). It keeps the measured gain and uses the new note for the user. F4 uses the same places for its copy:
`finishCheck` after a check that passed, `switchVersion` directly before the version plays, and `finishChange` if the
version did not load. The new notes play with the loaded instrument. A new load and a new check are not necessary,
because an edit has none either (F6). If the composition changed, the known load gets the mark "old", so GrooveLM
measures the load again, as in F4. A knob or a lock does not need this.

If the new version does not load, it stays in the list, as today (G7). It has the last changes of the user.

### The origin `preset`

`VersionOrigin` gets the value `preset`. These places must know it:

| Place | Change |
|---|---|
| `name(VersionOrigin)` in `Model.cpp` | "preset", for the file, the state text and the version list |
| `readOrigin` in `SessionCodec.cpp` | Add it to the list. If not, an opened session shows "imported" |
| `hasExaminedText` in `Model.h` (F2) | False. `describeOtherTracks` and `needsNameCheck` use it, and F4 uses it for the title, the prompt and the comments (G2). Before the start, make sure that no place compares with `imported` directly |
| `switchVersion` (F4) | The origin is not `example`, so a preset counts as first sound without a change |
| Comment of `TrackVersion::provider` in `Model.h` | A preset can have a provider |

A GrooveLM without F3 reads the origin as `imported`. This is safe (G2), so the version of the session format stays.

### The app

New class `PresetStore` in `app/src/plugin/PresetStore.h` and `.cpp`. It works on the message thread, as the session
files:

```cpp
explicit PresetStore(juce::File folder);
static juce::File defaultFolder();
struct Entry { juce::String name; std::shared_ptr<const Preset> preset; juce::String problem; };
struct Listing { std::vector<Entry> entries; bool isComplete; }; // false if there are more than 500 files
Listing list() const;                                    // in the order of the menu (compareNatural)
static juce::String legalName(const juce::String& name); // empty if nothing is left
juce::String freeName(const juce::String& title) const;
bool exists(const juce::String& name) const;            // also for a folder and for a link without its file
bool isFolder(const juce::String& name) const;          // the user cannot use this name
bool save(const juce::String& name, const std::string& text) const;
void showInFinder() const;
```

- `legalName` uses `File::createLegalFileName`, and removes spaces, "." and "~" at the start and spaces at the end. A
  control character becomes a space. `getChildFile` reads a name with "~" at the start as an absolute path. `freeName`
  gives "Track" if nothing is left.
- The file is `getChildFile(name + ".groovelmpreset")`. `withFileExtension` would cut a name such as "Bass 2.0".
- `save` writes a hidden temporary file, compares its size with the text, and then moves it to the name of the preset.
  No program thus sees half a file, and the old file stays if the disk is full. `File::replaceWithData` is not good
  enough: it does not report a short write, and it replaces the old file before GrooveLM can compare the size.
- If the preset is a symbolic link, `save` writes the file at the end of the link, and the link stays.
- `list` looks at the size before it reads a file, and it never reads more than the limit. It reads only regular files:
  a pipe or a device could stop the message thread. It ignores each name with "." at the start, because JUCE does not
  find that a temporary file is hidden if a different program removes it at the same moment. It uses the first 500 files. If there are more, the menu has the
  disabled item "GrooveLM shows only the first 500 presets."
- The store keeps each parsed file with its date and size, and reads a file again only after a change of them. A menu
  thus shares the presets with the store. The store does not keep a file that it could not open, because a change of the
  permissions does not change the date.

The reason for this is a measurement with 500 files of 20 KB on an Apple M5 Max (`RelWithDebInfo`). The first `list`
takes about 90 ms, and almost all of this time is for `parsePreset`. This is more than the limit of 50 ms. With the
kept files, each later `list` takes about 10 ms. The first menu after the start still needs the full time.

`PluginProcessor` owns the store. Its constructor gets the second argument
`juce::File presetFolder = PresetStore::defaultFolder()`. `makeProcessor` in `ShellTestSupport.h` and `Stage` in
`UiSnapshot.cpp` give a temporary folder, so that no test uses the folder of the user.

| File in `app/src/ui` | Change |
|---|---|
| `TrackActions` | `showPresetMenu`, `loadPreset`, and the callback `onPresetSave(Preset, juce::String proposal, juce::String description)`. The tests replace `onShowMenu`, because a menu is a window of the system. They thus examine the menus of all three places. `showExampleMenu` goes away |
| `PresetNameWindow` (new) | The name window. It covers the editor, takes the focus and calls the store |
| `PluginEditor` | Owns the window and connects `onPresetSave`. `keyPressed` and `setContentAccessible` treat it as `setup_`. `actions()` is for the tests |
| `TrackPad` | `PresetButton` with a drawn icon (a bookmark), as `GenerateButton`. The row has six cells of `min(24, (width - 5 * spaceXs) / 6)`, about 15 px in the smallest window. The circle with the number gets smaller there, so it does not touch the next button |
| `SidePanel` | The button "Presets", and the tooltip of Generate |

A save copies the version in `SessionGate::edit` and writes the file after the lock is free. It does not use
`editSession`, so the host hears of no change. A load uses `TrackActions::edit` (H6). A menu item keeps the preset that
the menu read, so the file can disappear in the meantime. The audio thread has no new work.

### The factory library

The program contains presets that each user can load. The menu "Presets" has the submenu "Factory library" for them, with
one more submenu for each group: Bass, Chords, Drums, Melody, Percussion and Texture.

- The files are in [app/factory](../../app/factory). They use the format of this spec and have both halves. The name of a
  file is `<group> - <title>.groovelmpreset`.
- The build puts all files into the program, so the user cannot change or lose them. GrooveLM writes nothing into the folder
  of the user. A user who wants to change a factory preset loads it, changes the track and saves a preset.
- [FactoryPresets.h](../../app/src/plugin/FactoryPresets.h) reads the files at the first menu and keeps them. A load is the
  same as for a preset of the user, with the check.
- A preset does not contain the tempo. The user sets it.
- The first 18 presets are the tracks of the [test with 50 prompts](../../quality/results/modules-claude-code-opus-5.6/SUMMARY.md)
  to which the owner gave 4 or 5 points. Their prompts are shorter, and they have no names of artists (G2).

To add a preset, put a file into `app/factory`. A user makes the file with "Save as preset". This command makes it from a
part in the JSON answer format:

```bash
build/core/tools/octet_render --make-preset part.json -o "app/factory/Bass - Name.groovelmpreset" --prompt "a warm bass" --tempo 90
```

Tests: `app/tests/FactoryPresetTests.cpp` examines the names and the groups, `app/tests/PresetViewTests.cpp` loads a preset
with the menu, and `tests/integration/factory_presets_test.cpp` sends each preset through the check. Correct the number
of presets in the tests after each new preset.

## Limits and errors

The menu shows these texts after the file name, for example "Fat bass: This is not a GrooveLM preset."

| Case | Result |
|---|---|
| GrooveLM cannot read the file, or it is a pipe, a device or a link without a file; the file has more than 2,000,000 bytes | "GrooveLM could not read the file."; "The preset is too large." |
| A fault during the read, for example no memory | "The preset could not be read." |
| No JSON | The text of `parseJson`: "The JSON text has an error near line 3." |
| `format` is different, or `version` is not a number | "This is not a GrooveLM preset." |
| `version` is higher than 1 (2 with F7) | "A newer version of GrooveLM made this preset. Update GrooveLM to load it." |
| `version` is lower than 1 or not a whole number | "This preset has an unknown format version." |
| No half | "The preset has no patch and no composition." |
| Bad patch | "The patch has no code.", "The patch has no backend.", or the texts of the pasted part for `pitched` and the knobs |
| Bad composition | The text of the pasted part for `pitched`, `The member "key" is not a scale.`, "The composition has no usable length.", "The composition has no usable notes.", "The composition has more than 400 notes." |
| The folder does not exist, or GrooveLM cannot read it | The same as an empty folder |
| Two programs save the same new name at the same moment | The last file stays. This is a known limit |
| "fat bass" and "Fat bass" | The file system decides. On a usual Mac disk, this is the same name |
| The user stores a drum patch that plays pitched notes | The patch has `pitched` false, and the composition has `pitched` true. A load shows the message about the mix again |
| The user removes the track or opens a session during the load | The load stops, as for a pasted part |
| A generation runs on the track | It continues, and its result comes later, as today (G9) |
| The editor closes while the name window is open | GrooveLM saves nothing |
| The host has a sandbox | The folder is in the container of this host, as `model.json`. GrooveLM does not see the other presets there. "Show presets in Finder" shows the folder of this host |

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
| `tests/core/preset_test.cpp` (new) | A round trip for each content loses only the locks, the gain and the step values of a half. The first two examples of this spec. Each text of `parsePreset`. Deep lists, bad UTF-8, `1e999` and wrong types never throw. Each column of the join table, with a different value in each member of the two sides. Step values stay only with an equal knob. The test pattern: pitched, drums, root 0 and 11, no source, a source without a note. The two messages for a mix, also after two compositions. A long list of small objects needs less than 5 seconds |
| `tests/core/session_controller_test.cpp` | Each kind makes a new version, and the old one plays until then. A failed check and Cancel keep the old version. A locked knob does not replace a knob of a patch, but it stays with a composition. Changes of a note, a mute, a knob and a lock during the check and during the load are in the new version (`checkGate`, `loadGate`). The two refused cases. The prompt field after each kind, with typed text and with an empty prompt |
| `tests/core/model_test.cpp`, `session_codec_test.cpp` | `hasExaminedText` is false. The origin stays after a save and a load |
| `tests/core/generation_prompt_test.cpp`, `generation_test.cpp` | The title and the prompt of a preset are not in the request for a different track. Its prompt goes through the name step (G2). The source stays in a full list while a generation adds versions |
| `tests/csound/examples_test.cpp` | The patch of each example passes the check with the test pattern |
| `app/tests/PresetStoreTests.cpp` (new) | Order, free name, legal names for "../x", "~x", ".x", "Bass 2.0" and "???". A bad file next to a good one, hidden files, no folder, a folder without write permission, a full disk. A second program saves at the same time. A pipe, a device, a link, and a folder with the name of a preset. The second list does not read a file again that did not change |
| `app/tests/PresetViewTests.cpp` (new) | The items for each state of the track. A save with Return. "Replace" only with the second press, and not with a double-click or a key that repeats. A plugin loads a preset of the standalone app. Escape, and the focus after it. No "project changed" after a save, one after a load. The keyboard and the names of the controls (U6) |
| `app/tests/GenerateViewTests.cpp` | "Presets" replaces "Examples". The test of the pad buttons passes with six cells |
| `octet_ui_snapshot` | The scenes "preset-name", "preset-name-exists" and "preset-loaded" in all sizes, and "preset-name-empty" and "preset-name-failed" in the smallest size |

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

The facts without a result are open. They need a DAW or a person who listens. See
[Status](../status.md#presets-f3).

| Fact | How to examine it |
|---|---|
| Which hosts run GrooveLM in a sandbox | Save a preset in Logic Pro, GarageBand and one VST3 host. Look at the folder with "Show presets in Finder". If a main host has its own folder, tell the owner, because "one folder" is then not true there |
| The time of `list` on the message thread | Measured: 90 ms for 500 files of 20 KB, so the store keeps the parsed files. See [The app](#the-app) |
| The keyboard in the name window in a DAW | Type a name with a space. The transport of the host must not start |
| The test pattern with slow patches | 79 stored parts of two models and 4 examples passed the check at 120 BPM, 9 of them with a silent knob. Nobody listened to them. Listen to some pads with a long attack |
