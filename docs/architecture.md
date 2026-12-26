# GrooveLM architecture

```
app/                JUCE shell: VST3, Audio Unit, standalone; interface
core/               session data, sequencer, mixer, engine, controller, WAV files (no JUCE)
analysis/           measures the audio clip of a prompt and writes it as a WAV file (no JUCE, no other library)
backends/csound/    the Csound backend
providers/http/     the common part of the providers with an API: the key, the status, the HTTPS contract (no JUCE)
providers/claude/   the Claude API as a model provider (no JUCE)
providers/openrouter/  OpenRouter as a model provider (no JUCE)
providers/agent/    the connection to an agent tool, the server that starts it, and the tools (no JUCE)
providers/macos/    the keychain and the network of macOS
tools/              octet_render, an offline renderer, octet_generate, which measures a model provider,
                    octet_modules_map, which measures the sound modules, and listening_page.py, which makes a page
                    to hear and rate tracks
tests/              Catch2 tests for core, the backend, the providers and all together (integration)
app/tests/          tests of the shell, without a window or an audio device: see "Tests of the shell"
app/tools/          octet_ui_snapshot, which writes pictures of the interface
```

Dependencies go in one direction: `app` and `tools` use `core` and the backends. A backend uses only the contract
in [Backend.h](../core/include/octet/core/Backend.h). `core` does not know a specific backend and does not use JUCE.
A model provider uses only the contract in [ModelProvider.h](../core/include/octet/core/ModelProvider.h) and headers of
`core` without a source file, for example `Base64.h` and `JsonReader.h`.
`analysis` uses only the data of `core`. `app` and `tools` use it.

## Threads

| Thread | Work | Rules |
|---|---|---|
| Audio | `Engine::process`, `Instrument::render` | No allocation, lock, file access or compile (H7) |
| Message | `SessionController`, interface, `Engine::setProgram`, `Engine::collectGarbage` | Waits for the load threads in `prepare`, and for the worker when a state opens during an offline render |
| Worker (one) | `Backend::check`, `Backend::load` | Results go to the message thread in `update()` |
| Load threads (temporary) | `Backend::load` in `prepare` | One for each processor core at most. `prepare` waits for them and takes the results directly |
| Request threads (temporary) | `ModelProvider::send`, `RequestLog` | One for each generation and one for each explanation (F12), so two for each track at most. Results go to the message thread in `update()`. A bounce does not wait for them |
| Recording writer (temporary) | All file calls of a recording | Reads the ring buffer each 50 ms. The audio thread never waits for it or wakes it |
| Audio loader (one for each processor, from the first file) | Reads the audio file of a prompt, measures the clip and makes its WAV data (F5) | One job at a time, and one for each track. The timer of the processor takes the results. It never takes a lock that the audio thread needs |
| Connection (one for each program) | `ModelProvider::refresh`, the keychain, the settings file | Looks at the provider only while an editor is open |

`Backend::load` can thus run on several threads at the same time, also at the same time as the worker.

The message thread gives a `Program` (instrument, notes, gain, knob ranges) to the audio thread through an atomic
pointer. The audio thread gives old programs back through a queue. Only the message thread destroys them.

Some hosts call `prepareToPlay` or the state functions from a different thread. `SessionGate` puts a lock around the
controller for this. Two rules prevent a deadlock: no code calls the host while it holds the lock, and the holder never
waits for the message thread. The audio thread does not use this lock.

A `TrackParameter` holds its value and the mark "the host changed it" in one atomic word. A host change and an update
of the session at the same moment thus cannot remove each other. The host change wins. Before a new program goes to the
engine, the controller writes the knob values of the new version into the parameters.

The host has 320 parameters: 20 for each track, with 16 knobs (F7). A sound can have 4 or 16 knobs. `KnobList` holds
them and always has memory for 16, so all loops on the audio thread have a fixed size. A parameter without a knob has a
neutral name, for example `T2 Knob 5`, and no effect.

Rule for K5: never remove a parameter, never change its id, and never insert a parameter before an old one. Each new set
gets the next version hint and its own groups at the end. An Audio Unit sorts its list by the version hint, and a VST3
uses the order of the groups. The tests compare the first 128 parameters with a stored list.

## Recording

The standalone app records its output to a WAV file with full bars (A4). [F1](specs/F1-record.md) has all rules.

```
processBlock ── OutputTap ── BarCapture ── ring buffer ── RecordingWriter ── WavFile
```

- `PluginProcessor` gives each block to an `OutputTap`. The pointer is empty in a plugin.
- `BarCapture` runs on the audio thread. It finds the bar lines and copies the samples to a ring buffer of 12 seconds.
  It counts samples from the first block of the playback, so the length of a recording is exact.
- The writer sees only full bars. After each bar, it writes the samples and the header, so the file is correct at any
  time, also after a crash.
- `Recorder` belongs to the message thread. It opens the file before the playback starts, because macOS can ask the user
  for the access to a folder. It also looks for the ends that the audio thread does not see, for example a device that
  gives no more audio.

`WavFile` in `core` writes the files of the recorder (24 bits) and of `octet_render` (32-bit float).

## Time

The position in beats comes from the host, or from the transport of the standalone app. The sequencer calculates the
notes of a block from that position (H2). Csound works in blocks of 32 samples, so the backend delays its output by a
constant 32 samples. The plugin reports this delay to the host. Because of the constant delay, the output does not
depend on the block size of the host (C9, H3).

Each track repeats its own length from beat 0 of the song (T6). The length is a number of steps, and a bar has 16
steps. The length of the session in bars is only the maximum. Tracks with different lengths thus move against each
other, and there is no common restart. The notes after the end of a track stay in the data.

`buildPattern` prepares one cycle of a track on the message thread. It has the shifts of the steps and all repeats of
the retrigs, but not the muted steps. A shift can move a note across the start of the track. The note then still belongs
to its own cycle, and a note of the first cycle never sounds before beat 0. If the host loops over full cycles of such a
track, its notes do not stop at the end of the loop, because this would remove the early note. `makeNoteCycle` gives the
notes of one cycle for the text about the other tracks in a request. It uses the same function as the playback, but each
note comes only one time.

A step can have a condition. The sequencer calculates it for each cycle of the track, from the number of the cycle since
beat 0. A probability is not a random generator: it is a fixed function of the track, the step and the cycle. Two
renders are thus equal, and a jump gives the same notes as continuous playback (H2, H3). All repeats of a step share its
condition.

A step can also have its own value for each knob. The value acts until the next step that is active. A step is active if
it is not muted, if it has a note or a value, and if its condition is true. The engine has no history of these values.
`stepValuesAt` finds the last active step from the position, and goes back through 8 lengths of the track at most.
Before that, the normal values act. The backend gets the step values in `RenderBlock`, beside the normal values of the
knobs: the values at the start of the block, and an event for each change. A step value covers the parameter of the host
only while it acts, and does not change it. In Csound, a new note starts with the exact values of its step, also in
`kK1` to `kK16`: a struck or plucked sound takes its colour from the first values. The sounds that play already follow
with a half time of 2 ms, in place of 20 ms for a knob that the user moves.

In the plugin, the session has the tempo of the host. Until the host gives a tempo, the session keeps its own tempo. A
host can give a position without a tempo. The tempo of the session then applies.

`Engine::reset` sets a flag. The next block then starts from silence: no tails, no delay lines, and the same random
numbers as after a load. Hosts call it between two passes, so each pass gives the same samples (H3).

## Edits, undo and redo

The user can change the notes and the steps of the current version (F6).
[PatternEdit.h](../core/include/octet/core/PatternEdit.h) has these edits as pure functions.
`SessionController::editPattern` calls them with a copy of the data. If the edit works, the controller sends a new
pattern with the same instrument, so the sound continues. An edit does not make a new version. Before the first change
of a note, the version stores its notes, its scale and its length for "Reset notes".

The history has the last 100 changes of the session: the edits, the global length and the removal of tracks. An entry
has the other state, and undo and redo exchange it with the session. An entry of a version that is not current stays in
the list until the user selects this version. The history is not in the file, and a different session clears it. If a
drag comes back to its start, its entry goes away.

An edit has no check, and the instrument plays on. But more notes and repeats need more processor time. For this reason,
the controller measures the load of the version again, 2 seconds after its last edit. It loads a second instrument on
the worker, measures it and drops it. If the load is too high or the test fails, the track shows a message and plays
on. A reload before this time measures the load itself, with the same result.

`StepSequencer` in the app shows one page of the selected track below the pads. Its data is `SessionView::sequencer`, a
copy as the rest of the view. `TrackActions` has the selected step and all edits. An edit reads the data of the version
and not the view, because the view can be one update older. A click on an empty step removes an old mute and adds a note
in one edit, so one undo takes back both. A drag or one movement of the wheel gives the same gesture number to all its
edits, and they are one entry in the history. The wheel has no end event, so its movement ends after a pause of 500 ms,
or with a key, a click or a loss of the focus. The host hears only of an edit that changes something, not of a selection
(H6).

A different session can have tracks and versions with the same numbers. For this reason,
`SessionController::sessionNumber` is a part of the view. With a new number, the selection of the step, all open drags
and all open value fields end. An edit of a step, a movement of a knob, a fader or the tempo, a choice in a list of the
header, and a new text of the prompt do nothing if they come from an older view. The same applies to the answer to the
question about a different backend. A knob also compares the number of the version, because the same place can have a
different knob in a new version (F7).

Command+Z and Shift+Command+Z in the editor use this history. If a text field has the focus, the keys act only on its
text.

Command+C and Command+V copy and paste one step. `copyStep` and `pasteStep` in `PatternEdit.h` have the rules. A
`StepCopy` has only values: the notes with their scale, the mute, the settings and the knobs of the version. A pasted
note thus moves with the scale of the session as its source does. The copy can go to a different track, version or
session. A paste is one edit. It keeps a step value only if both versions have the same knob at this place
(`Knob::hasSameMeaning`, the rule of F3 and F4). `TrackActions` has the copy, so it goes away with the window. The strip
of the steps uses the keys for the step at the cursor. `PluginEditor` uses them for the selected step in all other
places, and gives them to the host if no step is selected.

A pad, the page "Track" and the page "Step" show the four knobs of one knob page (F7). `TrackActions` has the selected
knob page of each track, so it goes away with the window. `selectKnobPage` changes the controls directly and not with
the next update, so the next event of the mouse or a key acts on the knobs that the user sees. Before this, an open drag
of a knob ends on its first parameter. `KnobPageButtons` in the side panel and `KnobPageStrip` on a pad are the controls
for the selection. `KnobPageText.h` has their common texts, keys and marks.

The side panel has the pages "Track" and "Step". `SidePanel` shows `StepPage` while a step is selected, and gives it the
places of the title, the message and the large knobs, so they do not move. `StepPage` reads the same
`SessionView::sequencer` and sends all edits through `TrackActions::editPattern`:

- A large knob on this page is a `KnobControl` in the mode "step". It changes the step value and never the parameter:
  the host gets no gesture, and the knob does not lock (K4, K5). The value stays in the range of the knob.
- `NotePicker` is the common part of the keyboard and the drum list. It shows the pitches that sound. The edit
  calculates the pitch in the data from the scale (T5).
- `NumberField` is a `ValueControl` with stops, for example each percent, or each quarter of a step for a short note.
- A control leads during a drag, and the view does not move it. At the end, the control shows the newest value of the
  view. This is the value of the step if the controller refused the last change, for example a retrig with too many
  notes, or if the user took back the change during the drag.
- `ChoiceBox` is a list. JUCE tells a choice later, and an update of the view before that does not take the choice back.
  The lists of the scale and the bars in `HeaderBar` use it also.
- A drag measures the way on the screen, because a message can move the panel during a drag.

Below the faders, `ExplanationSection` has the registers "Explanation" and "Code" (F12) and the level of the track. Both
registers show their text in one `ReadOnlyText`, so the user can select and copy it with the keys. The function
`explanationParagraphs` gives the text for each state. `PluginProcessor` knows which register is open, so it stays when
the user closes the window and opens it again.

## Generation

`SessionController::generate` starts a generation. The state of the track shows each step (G11):

1. **Reading the prompt.** The model replaces the names of artists, bands, songs and albums with a description of their
   sound (G2). The track then shows the new text. A text that the model already examined does not need this step.
2. **Writing.** The request has the prompt, the tempo, the scale, the length of the session, a summary of the other
   tracks and the locked knobs (G3, K4). If the checkbox "Match harmony to existing tracks" is on, it also has the
   exact notes of the other pitched tracks that the user hears at this moment (F2). The new part gets the length of the
   session, but 4 bars at most. The instructions have the answer format and the reference text of the backend. They are
   the same for each track, so a provider can keep them in a cache. The answer has an object with the four knob pages, so
   the schema forces 16 knobs (F7). `parsePart` refuses an answer with 4. If "Adapt current sound" is on, the request
   also has the code, the notes and the knobs of the version that was current at the click (F4). A sound with 4 knobs
   goes out as a list, and the request tells the model to put them on the knob pages. Its locks do not go out (F7).
3. **Checking.** The part goes through the steps of the next section.
4. **Repairing.** If the answer has a wrong structure or if the check fails, the model gets the reason and its last
   answer one time (G6). The new part goes through the check again.

If a generation fails, the version before continues, and the state of the track has the reason (G7). Cancel and the
limit of 150 seconds stop the request (G10). If the user selects "Work without a model", all generations stop, so no more
text goes to a provider.

If a knob of the first part does nothing, the part plays, and the model repairs it at the same time (K7). A knob that
has no effect only because of a locked knob starts no repair. The repaired part must have fewer silent knobs. The state
of the track is "repairing". `update()` changes to the repaired part in the last 0.1 seconds before the track starts
again, so its first note is complete. If the user changed a knob, a note or a step in the meantime, or selected a
different version, the repaired part goes only into the version list. If it is not better, GrooveLM drops it.

A track has two places for changes: one for the generation, and one for the changes of the user (a version from the
list, an example, a pasted part, a preset). They do not stop each other. The locked knobs come from the version that was
current when the generation started (K4).

A lock goes into a new version only if both sounds have the same number of knobs (F7). The same is true for the step
values, because the places of 4 and of 16 knobs do not have the same meaning. `noteKnobCount` compares the source with
the new version, and the track tells what is lost (`knobCountNote`). The version before keeps its locks and step values.
In a plugin, the message also tells that the automation of an old sound now moves different knobs.

The version list has 10 versions at most for each backend. If a new version arrives, the oldest one goes, but never the
current one or one that a change still needs. The source of the new version also stays, because the message about the
locks names it (`addNewVersion`).

[GenerationPrompt.cpp](../core/src/GenerationPrompt.cpp) has all texts that go to a model. The texts of the user are in
JSON quotes, and the instructions tell the model to read them as data. The title and the prompt of a pasted part or of a
preset do not go to the model, because nobody looked for names in them (`hasExaminedText`, G2).

The notes of the other tracks come from `makeNoteCycle`, the common source for playback and for the request (see
[Time](#time)). `isAudible` in [Model.h](../core/include/octet/core/Model.h) has the rule of the mixer for mute, solo
and the volume 0, and a test compares it with the engine. All notes together have 12,000 bytes at most. If they need
more, the longest list goes first, and the new version tells the user which tracks are missing. A repair uses the text
of the first request again. The checkbox belongs to the track (`Track::matchHarmony`). It is in the session, but it is
not a host parameter.

With "Adapt current sound" (F4), `describeCurrentSound` adds the section "THE CURRENT SOUND" to the request. It has the
source in the format of the answer. `isAdaptOn` in [Model.h](../core/include/octet/core/Model.h) decides at the click,
and the interface uses the same function. The two checkboxes belong to the track (`Track::adapt` and
`Track::keepComposition`).
`switchVersion` sets `adapt` one time, when the first sound of the track plays that is not an example.

- An empty list of notes in the answer keeps the notes. A list that repeats the sent notes has the same meaning. With
  "Keep composition", GrooveLM ignores the list of the answer (`NotesRule`).
- If the notes stay, `copyComposition` in [composition.h](../core/src/composition.h) copies the notes, the scale, the
  length, the mutes and the step settings from the source. It never uses the text of the request. The controller copies
  them again directly before the version plays, so the edits of the user during the generation do not get lost. Such an
  edit gives a new measurement of the load, as each edit.
- If the notes are new, the version gets the length of the source, but no mutes and no step settings. If the source has
  such settings when the version starts to play, the track tells it (`Generation::lostStepsNote`).
- The answer can have only some units of a knob. The request has "none" for each other unit (`isUnitOfAnswer`), and the
  knob gets its unit again if it is still the same knob.
- The check needs notes. If the source has none, only the check gets a test pattern (`makeTestPattern`).
- Nobody examined the comments in the code of a pasted part or of a preset, so `Backend::withoutComments` removes them
  (G2).
- The version keeps the prompt of the original sound in `TrackVersion::adaptedFrom`. The other tracks get this prompt
  and the last one, because "darker" alone does not describe a sound.

With an audio clip (F5), `describeAudio` adds the section "THE AUDIO CLIP" after the current sound. It has the values of
`measureClip` in [ClipAnalysis.h](../analysis/include/octet/analysis/ClipAnalysis.h).

- `TrackAudio` in [AudioReference.h](../core/include/octet/core/AudioReference.h) has the file, the clip and the values.
  It belongs to the controller and not to the session, so a session file, a preset and the host never get it.
- `AudioLoader` in the app reads and measures the file on its own thread. `startAudio` gives a job number, and
  `finishAudio` ignores the result of an old job. A duplicate and a track that comes back need a new job. The timer of
  `PluginProcessor` starts it, and stops the jobs of tracks and files that are gone. The host hears nothing of this
  (H6).
- `AudioFile` gives the bytes to the decoders. It opens only regular files. After a cancel or an error of the disk, it
  has no more data, so each decoder ends soon. `AudioFileReader` finds the format, the length, the peaks for the picture
  and the clip.
- A generation has its own copy of the values and the mode. Only the first writing request has the clip
  (`ModelRequest::clip`), and only if the caller of `generate` permits it. `PluginProcessor` permits it if three
  conditions are true: the user permitted the upload (`ModelConnection::mayUploadAudio`), the user did not refuse it for
  this file, and the provider offers the model and does not tell that it accepts no audio. If the answer has not
  `usedAudio`, the track tells the user.
- The prompt can be empty. There is then no step 1, and the request has the text of `emptyPromptFor`.

The interface of the audio file:

- `AudioSection` is a part of `PromptSection`. It has the name, the mode, `AudioStrip` for the start, and the state or
  the destination line. `AudioView` has the data for it, but not the path of the file. The functions in
  [AudioText.h](../app/src/ui/AudioText.h) make the destination line from the view of the connection. `PluginEditor`
  thus makes a new view also after a change of the connection.
- `AudioStrip` waits 300 ms after the last movement, because each start needs a new measurement. Until then, it shows
  its own start and not the one of the session. A generation, a different track and the end of the editor send the start
  at once.
- The rows keep their height during a measurement. After "Remove", they keep their place for 500 ms. So no control moves
  below the mouse between the two clicks of a double-click.
- `TrackActions` does all changes with `SessionGate::edit`. An action knows the number of its session. If the session or
  the track is gone when the user selects a file or answers the question, nothing occurs.
- `TrackActions::generate` asks before the first upload, for the side panel and for the pads. `UploadQuestion` covers
  the editor, as `PresetNameWindow` does, because a system window of a plugin can go behind the window of the host.
  `EarlyPress` ignores a press that the user did before the question was visible. The editor closes the question if its
  track or its session goes away.

## Explanation

`SessionController::explain` asks the model to explain the current version (F12). It is not a generation: the track
plays on, its phase does not change, and there is no check and no repair.

```
ExplanationSection ── SessionController::explain ── explanationRequest ── RequestThreads
                                                                             │
TrackVersion::explanation ── parseExplanation ───────────────────────────────┘
```

- `Explanations` in [controller_explanation.h](../core/src/controller_explanation.h) has the requests that run, one for
  each track at most, and the reasons of the last failures. The explained version cannot leave the version list.
- [ExplanationPrompt.cpp](../core/src/ExplanationPrompt.cpp) has the texts. It shares the parts for the notes and the
  other tracks with the generation (`prompt_text.h`). The rule for unexamined names is also the same
  (`hasExaminedText`, G2).
- `Backend::modules` finds the sound modules in the code and gives their original names. `describeModules` makes the
  line for the user from them. The line never comes from the model.
- Only this request has the names of the originals. The writing request stays without them (F9).
- `countEdit` in the controller counts each edit of the user. It also marks the explanation of the version as out of
  date, but not after the lock of a knob. Automation of the host does not go through it.
- The session has the explanation as an optional member of the version. The format version stays 3, because an older
  GrooveLM ignores the member. A preset and a copied track do not have it.

## Presets

A preset has the sound (`Patch`), the notes (`Composition`) or both halves of a version. [F3](specs/F3-presets.md) has
all rules. [Preset.h](../core/include/octet/core/Preset.h) has pure functions for the text of the file and for the join.

```
save:  TrackActions ── PresetNameWindow ── PresetStore ── <name>.groovelmpreset
load:  PresetStore ── menu of TrackActions ── SessionController::loadPreset ── check ── new version
```

- Each preset is one file in `~/Library/Application Support/GrooveLM/Presets`. The standalone app and all plugins use
  this folder. A host with a sandbox has its own folder.
- `PresetStore` in the app does all file work, on the message thread. `PluginProcessor` owns it and gets the folder as
  an argument, so a test never uses the folder of the user.
- The store reads the folder each time that a menu opens. It keeps the parsed files with their date and size, because
  500 files need about 90 ms. A bad file gives an entry with a reason and does not stop the others. The store reads only
  regular files, and `parseJson` needs linear time for each text, so one bad file does not stop the message
  thread.
- A save writes a hidden temporary file, compares its size and then moves it. The old file thus stays if the disk is
  full. A link stays a link: its file gets the preset. `replaceUserFile` in
  [UserFile.h](../app/src/plugin/UserFile.h) does this, also for the session file and for the settings of the model.
- The factory library is part of the program: `app/factory` has the files, and `FactoryPresets` gives them to the menu.
- `TrackActions` makes one menu for the pad, the menu "..." and the side panel. `PresetNameWindow` is a component that
  covers the editor. A save does not change the session, so the host hears of no change (H6).

- `parsePreset` uses the same readers as a session and a pasted part (`json_io.h`), so the limits are the same. It
  refuses a preset without a member that changes the music, and it never guesses such a member.
- A preset has the version 2 only if its sound has 16 knobs. All others keep the version 1, so an older GrooveLM can
  load them (F7).
- `Part::pitched` is the kind of the notes. If a preset brings only one half, the sound can be for the other kind.
  `Part::mixed` tells this, so the next preset gives the correct message.
- `joinPreset` makes a complete version. The half that is not in the preset comes from the version that the track plays.
  A patch for a track without notes gets the test pattern of `makeTestPattern`.
- `SessionController::loadPreset` sends each preset through the check, because the file can come from a different
  person.
- The user can change the other half during the check and the load. For this reason, `copyEdits` joins the preset again
  directly before the version plays, at the same places as the copy of the composition for "Adapt current sound".

## Model access

[ADR 0002](adr/0002-ways-to-a-model.md) has the reasons for this design.

```
SessionController ── ModelProvider ─┬─ ClaudeProvider ── HTTPS ── Claude API
                                    ├─ OpenRouterProvider ── HTTPS ── OpenRouter ── a company with the model
                                    └─ AgentProvider ── socket ── ToolServer ── agent tool
```

`ModelConnection` in the app has the choice of the user, all providers and the thread that looks at their state. All
instances of the plugin in one host share it. Its settings file is `model.json` in `~/Library/Application
Support/GrooveLM`. The API keys are only in the keychain (M5). The file has a random text for each key, which changes
when the user saves or removes the key. Each other program with GrooveLM then reads the key again. The file also has the
permission to send audio (`isAudioPermitted`, F5). It is for all routes.

A look at the provider does not show each problem. For this reason, the provider keeps a rate limit and a payment problem
that a request found, also if the next look is good. The problem ends after a fixed time or the time that the service
gives, or earlier with the next request, a new key or "Check again".

`ToolServer` runs in the standalone app, never in a plugin. `AgentServer` owns it. The provider of the app asks for a
server before each question, so the server starts only if the user selects the agent tool. In a DAW, a plugin can use
the agent tool only while the GrooveLM app is open. If the user opens two copies of the app, the first one has the
server. The second one uses it, and takes over if the first one ends. A signal, for example from `kill`, also stops the
running tools before the app ends (`StopSignals`).

The socket is `agent-2.sock` in the same folder. The number is the version of the protocol, so an older server that
still runs does not stop a new app. One connection has one request and one answer, each as one line of JSON. The client
closes the connection to cancel. The server accepts only programs of the same user. The protocol has the version 2. If
the versions of the plugin and the server are different, the user reads that the programs do not fit.

A request can have an audio clip (`ModelRequest::clip`, F5):

- `ModelChoice::audio` tells if a model accepts audio. A model without this ability gets the same request without the
  clip. `ModelAnswer::usedAudio` tells what occurred.
- OpenRouter gets the clip as a part of the message. GrooveLM never repeats a request with a clip.
- The headless mode of Antigravity accepts only text. So `runAcp` starts the tool as a server for the Agent Client
  Protocol, in a new folder with an agent without tools and a hook that denies each tool. If a tool runs, GrooveLM stops
  the request. If the tool or the model accepts no audio, the headless mode does the request without the clip.
- After each session with this protocol, GrooveLM deletes the conversation of the tool, because it can contain the clip.
- The clip is never in a log, a message or a file of GrooveLM. `withoutBase64` removes it from the errors of a provider.

The debug panel of the standalone app shows the last requests (F13):

```
RequestThreads ── RequestLog ── DebugPanel in DebugWindow
```

- `RequestLog` in `core` has a lock. Each request thread writes to it before and after `ModelProvider::send`, so a
  cancelled request and an exception of a provider also end their entry. The audio thread never uses it.
- An entry never changes. `finish()` puts a new one in its place, so the interface reads the entries without a copy of
  the texts. Entries with the same instructions or the same schema share one text.
- The log has the last 50 requests and 32 MB of text at most. It is only in memory. It has the length of an audio clip,
  but no samples, and it never has a key, because a request has none.
- `SessionController::setRequestLog` gives the log. Only `StandaloneApp` calls it, so a plugin keeps no requests.
- `indentedJson` does not indent a text that gets longer than 2 MB. A hostile answer thus does not stop the interface.
- `DebugPanel` looks at the number of the last change five times each second. `DebugWindow` exists only while it is
  open, so a closed panel needs no time.

## Checks before a part plays

1. The part is parsed and limited (`parsePart`).
2. The code is scanned. Only opcodes on the allow list pass (Q6). One statement can have 200 operators and functions at
   most. The constant delay times can be 30 seconds in total in the effect and 4 seconds in the voice.
3. The code compiles on a stack of 8 MB, because the compiler of Csound calls itself for each part of an expression.
4. The backend renders two bars offline and measures the result (G5, G8, K7). It also renders the two bars with the most
   notes and measures the processor load, as an average and for each block of 512 samples. The part has its own length:
   a shorter part repeats in the two bars, and the notes after its end do not count. The shifts and the retrigs
   play. The muted steps and the steps with a condition always play, because the user can switch them on at any time.
   The step values act only in the measurement of the load. In the check, they would hide a knob (K7).
   The knobs have their own tests in [PartCheck.cpp](../backends/csound/src/PartCheck.cpp) (F7):
   - Each knob moves alone. It gets one complete render at its minimum and one at its maximum. They also find errors and
     too much load. A different knob at its end could hide an error.
   - A silent knob gets a second test with the other knobs in the middle. The result for each knob is a `KnobEffect`.
   - Four threads at most use their instruments again. If a used instrument fails, a new one repeats the render, so the
     result is always the same (H3). The check stops after 60 seconds or after Cancel.
5. The instrument is loaded on the worker, then switched in.

If one step fails, the previous version continues (G7).

## Limits for processor time and memory

Generated code can be slow or use much memory. These limits protect the host:

| Limit | Where | Result |
|---|---|---|
| 25 % of one core for one part | Check | The part is refused |
| Several blocks of 512 samples that each need more than their audio time | Check | The part is refused |
| The same, and also more than 4 times the average load of the part | Load of a part that was not checked here | The part does not play, and its state has the reason |
| 100 % of one core for one part | Load of a part that was not checked here, for example from a session file | The part does not play, and its state has the reason |
| The two limits above | Measurement after an edit (F6), or a reload before it | The track plays on and shows a message |
| 60 % of one core for all tracks together | Controller | Each track that plays shows a message with the name of the most expensive track |
| 100 % during playback | Overload protection of the engine | The engine stops the most expensive track |
| 4096 events for one cycle of a track, with all repeats | Edit | The edit is refused. For a part from a file, the last repeats are missing |
| 64 MB for each instrument | Arena of the instance | The part does not load, or its track stops |

The overload protection looks at windows of about 0.5 seconds. A window has at least two steps. A step is one block, or
some small blocks that last 10 ms together. An overload is a window in which the instruments need more time than the
audio lasts.

The system can interrupt the audio thread, and the measured time then includes the interruption. For this reason, each
step counts with 4 times the usual load of its track at most. The protection stops the most expensive track in two cases:

- Two windows in sequence have an overload.
- In the last eight parts of 0.5 seconds, at least four parts need more time than their audio. All parts together also
  need more time than their audio, even without the slowest part. This rule has no limit for each step, so it finds a
  track that does all its work in short bursts.

One interruption does not stop a track. If the tail of an old version is the reason, the protection removes only the
tail. The user can load a stopped version again.

Known limit: the protection does not stop a track that has short load peaks but an average load below 100 percent. A
track with bursts and an average load only a little above 100 percent can also continue. The check finds such peaks only
in the bars that it renders. If the peaks start later in a part, the audio can have breaks, and no message tells the
user why.

The processor turns the overload protection on for real-time playback and off when the host renders offline.
`octet_render` keeps it off. Offline, a slow track is correct and must be in the file (H3).

A load makes voices in advance, so that a note does not need new memory. Their number is an estimate from the notes and
the repeats. The voices use three quarters of the memory at most, so a large estimate does not stop the load.

The memory limit is 64 MB for sample rates up to 48 kHz. Above that, it increases with the sample rate, to 512 MB at
most. The arena keeps 1 MB in reserve, because Csound needs memory to unload an instance. A version that did not load is
not loaded again for the same sample rate, also if the host changes between sample rates. The user can select it to try
again.

## Errors during playback

An opcode can have a runtime error after the check, for example when the user moves a knob. The track then stops and is
silent. Its state shows a message. The other tracks continue (Q9). A reset of the host makes the track ready again.

## Levels

The check proposes a gain for each part (G8). It measures two bars, so a later bar can be louder. For this
reason each track has a limiter at full scale after its fader. The main output is the sum of the tracks times 0.8,
followed by a second limiter at 0.98 (Q7).

## Session state

A session file, the state of the plugin and the state of the Audio Unit have the same JSON text (D4, H6).

The format has the version 3. GrooveLM also reads the versions 1 and 2, and an old session sounds the same. An older
GrooveLM refuses a newer version with a message, because it would remove notes or knobs.

| Version | Difference |
|---|---|
| 1 | The tracks do not have their own length. A track gets the length that it had in its session |
| 2 | Each track has its length, the step settings and the notes of the model ([F6](specs/F6-sequencer.md)) |
| 3 | A part has 4 or 16 knobs ([F7](specs/F7-knob-pages.md)). In the versions 1 and 2, it always has 4 |

All step settings of a file change the sound: the shifts, the retrigs, the conditions and the step values.

If the plugin gets a state that it cannot read, it shows an empty session and keeps the bytes. It gives the same bytes
back when the host saves the project. This stops when the user changes the session, when a new version arrives, or when
a correct state arrives. An action that does not change the session, for example a paste that fails, does not stop it.
Automation and the tempo of the host do not stop it.

The host hears of changes by the user in two ways:

- An edit of a parameter (volume, pan, mute, solo, knob) goes to the host as a parameter change.
- Each other edit gives a "project changed" message. The lock of a knob is not a parameter, so a new lock gives this
  message also.

The host gets the "project changed" message again when a new version arrives, because the check of a version ends later
than the action of the user.

## Tests of the shell

| Program | Contents |
|---|---|
| `octet_app_tests` | The processor, the parameters, the editor, and the session file, the recorder and the debug panel of the standalone app. The test calls the processor as a host does and sends events to the components |
| `octet_vst3_tests` | Loads the built VST3 in a JUCE host and compares its samples with an engine that has no plugin |
| `octet_au_tests` | Loads the built Audio Unit through the system interface |

The tests for H7 count the calls of the memory allocator and the mutex locks of the audio thread. They do not see other
system calls, such as file access.

## Patch for Csound

`cmake/PatchCsound.cmake` changes four things in the pinned Csound sources:

1. `csoundPerformKsmps` does not lock the mutex of the instance. Only one thread at a time uses an instance (H7).
2. `seed` also sets the random numbers of `pluck`, `rnd` and `birnd`, so each pass is the same (H3).
3. `grain3` with the seed 0 takes its seed from the same random numbers (H3).
4. `diff`, `integ` and `samphold` with an audio output accept only an audio input. The original reads memory behind a
   control value.

The library contains the text `octet-csound-patch-1`. If you give your own Csound with `OCTET_CSOUND_ROOT` and the text
is missing, CMake shows a warning.

## Sound modules (F8, F10)

Some opcodes of GrooveLM use open source sound code from hardware modules and from effect plug-ins.
`cmake/Modules.cmake` builds this code as the library `octet_modules`. There are 47 opcodes: 26 sources (`syn_`), the
gate `lpgate`, 4 resonators (`res_`) and 16 effects (`fx_`). The code comes from Plaits, Elements, Rings, Clouds, Beads
and Warps, from CloudSeedCore, and from four effects of Airwindows in `third_party/airwindows`.

- `SynthModules.cpp`, `DrumModules.cpp`, `ObjectModules.cpp`, `CloudModules.cpp`, `BeadModules.cpp`, `WarpsModules.cpp`,
  `AirwindowsModules.cpp` and `PlateModule.cpp` have one small class for each opcode. It sets the arguments of the
  original code. `Modules.cpp` registers them.
- `ModuleRunner.h` has the common part: the memory, the blocks, the amplitude and the random numbers. All state is in
  one block of memory of the note, so `octstart` removes it before a new note (H3).
- `RateConverter.h` converts between the rate of the module (96, 48 or 32 kHz) and the rate of the instrument. The load
  makes the filters, so the audio thread only reads them (H7). The effects of Airwindows run at the rate of the
  instrument.
- `LevelMatch` in `ModuleRunner.h` gives an effect with distortion the level of its input. Without it, a knob for the
  drive is only a knob for the volume.
- `kModuleLimits` in `CodeGuard.cpp` has the highest number of effects for each group, because of the load and the
  memory.
- A source starts at the exact sample of its note. The output of an effect is late, always by the same time.
- `ModuleLevelData.cpp` has the measured level of each source, so that `kamp` is the peak. After a change of a source,
  make the file again with `octet_modules_map --levels`. The struck, blown and bowed objects smooth their arguments, so
  their gain falls at once and rises with a half time of 80 ms.
- `OpcodeRule::sections` tells the guard in which section an opcode works.
- `ModuleOrigins.cpp` has the original, the author and the role of each opcode for the explanation (F12). A new opcode
  needs one line there. A test compares the table with the opcode table.
- `Backend::harmonyNote` tells "Match harmony" which chord a module plays, because the notes have only the root.

`cmake/PatchModules.cmake` changes the originals before the build. For example, the random numbers come from the state
of the opcode, not from one variable for the program. The start of the script has the list of all changes. The files of
Airwindows have no change: a small header gives them the random numbers and the memory.

## Patch for JUCE

`cmake/PatchJuce.cmake` changes one number in JUCE. Without the patch, the plug-in wrappers of JUCE allocate memory in
each audio block if a host uses all 17 outputs. The build applies the patch to the copy that it downloads. If you give
your own copy with `FETCHCONTENT_SOURCE_DIR_JUCE`, run the script on it one time. CMake shows a warning if the patch is
missing.
