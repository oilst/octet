# Status of the requirements

This page shows the state of each requirement during phase 2. The words in the column "State" have these
meanings:

| State | Meaning |
|---|---|
| Tested | An automatic test covers the behaviour. The note names a part that no test covers |
| Built | The code exists, but no automatic test covers it |
| Partial | A part of the requirement is missing. The note tells which part |
| Open | There is no code yet |

## Scope

| ID | State | Note |
|---|---|---|
| D1 | Partial | A test host loads the VST3. No test in a DAW, and no test on an Intel Mac |
| D2 | Partial | A test loads the Audio Unit. Validation with `auval` and a test in Logic Pro are open |
| D3 | Built | `--self-test` starts the app and plays the session |
| D4 | Tested | The tests give the state of the standalone processor to the plugin processor and back. Sessions of the versions 1 and 2 play the same samples as before (F7) |
| D5, D6 | Open | Windows; signed and notarized releases with an installer. Builds have an ad-hoc signature |
| D7 | Partial | The licence file and the source are in the public repository. There is no release yet |

## Session and tracks

| ID | State | Note |
|---|---|---|
| T1, T2 | Tested | |
| T3 | Tested | The control of the standalone app is locked during a recording |
| T4 to T7 | Tested | |
| T8 | Tested | The muted steps also stay in an adapted sound, if the notes stay (F4) |
| T9 | Tested | Also for a slot that gets a new track |
| T10 | Partial | The meter shows the peak, and the engine tests cover its value. It was not compared with the meter of a host |

## Generation

| ID | State | Note |
|---|---|---|
| G1 | Tested | With test providers. No request went to a real model |
| G2 | Tested | As G1. Only the first writing request can have an audio clip, and its repair has none (F5). The title, the prompt and the code comments of a pasted part or of a preset do not go to the model, because nobody looked for names in them. The request for an explanation has the same rule (F12) |
| G3 | Tested | As G1. The request also has the notes of the other pitched tracks that the user hears (F2). With Adapt, it has the current sound of the track (F4). With an audio file, it has the measured values of the clip (F5) |
| G4 | Tested | An answer without the pitched flag or without 16 complete knobs on four pages is refused, and the model gets the reason. A pasted part has 4 or 16 knobs (F7). With Adapt, an empty list of notes is correct (F4) |
| G5 | Tested | The check also refuses a part that needs more than 25 percent of one core, or that has several late blocks. It stops after 60 seconds (F7) |
| G6 | Tested | The repair of a part has no audio clip (F5) |
| G7, G8, G9 | Tested | The interface has no A and B switch. The user selects a version in the list |
| G10, G11 | Tested | The upload of a clip is in the limit of 150 seconds. The question and the measurement are not in it (F5) |
| G12 | Tested | |

## Sound knobs

| ID | State | Note |
|---|---|---|
| K1 | Tested | A new sound has 16 knobs on four knob pages. A sound from before F7 has 4 |
| K2, K3, K6 | Tested | |
| K4 | Tested | Also for a knob that the user touches while a new part is in its check, and for an adapted sound (F4). A lock goes into the new version only if both have the same number of knobs (F7) |
| K5 | Partial | The parameters have fixed identities. A step value does not change them (F6). Recorded automation was not tested in a host |
| K7 | Tested | The part plays while the model repairs the knob. A knob that only a locked knob hides starts no repair (F7) |

## Backends

| ID | State | Note |
|---|---|---|
| B1 to B10 | Tested | |
| S1 | Built | |
| S2, S5 | Tested | |
| S3 | Tested | Each backend has its own limit of 10 versions. A track in a file can have 8 backends. The confirmation dialog has no test |
| S4 | Tested | Also after a save and a load. All tests use test backends, because Csound is the only real one |
| S6, S7 | Built | |
| C1 | Tested | Each track version has its own Csound instance. See [ADR 0001](adr/0001-one-csound-instance-per-version.md) |
| C2, C3, C5, C6, C8, C9 | Tested | |
| C4 | Tested | With one instance for each version, as in ADR 0001 |
| C7 | Built | Samples are off. The code guard refuses file access |

## Host integration and standalone app

| ID | State | Note |
|---|---|---|
| H1, H2 | Tested | The built VST3 in a test host gives the same samples as the engine, with a loop, a jump, a tempo change, a stop and a start at bar 3. No test in a DAW |
| H3 | Tested | Two passes with a reset between them are identical, in the VST3, the Audio Unit and the processor. No test in a DAW |
| H4, H5 | Tested | With test hosts for the VST3 and the Audio Unit |
| H6 | Tested | With a VST3 test host. The plugin gives a state that it cannot read back to the host |
| H7 | Partial | A test plays 10 minutes of audio, with changes by the user, and finds no memory allocation and no mutex lock. A second test does the same during a recording of 5 minutes. They do not see other system calls, and they run faster than real time |
| H8 | Tested | Two instances of the VST3 play different sessions in the test host |
| A1 | Tested | The record button also starts the transport |
| A2 | Built | |
| A3 | Tested | Without the file dialogs |
| A4 | Partial | The standalone app records full bars to a WAV file. The app has no offline export and no MIDI export. `octet_render` writes audio files from the command line. A recording in the running app works. The loss of an audio device during a recording was not tested, and the file was not opened in a DAW. The commands of the Session menu have no test, also "Debug panel" (F13) |
| A5 | Open | |

## Presets

| ID | Requirement | State | Note |
|---|---|---|---|
| P1 | The user saves the patch, the composition or both of a track as a file | Tested | |
| P2 | A load makes a new version and changes only what the preset contains. The check examines each preset | Tested | |
| P3 | The app and the plugins use the same folder. A bad file does not stop the use of the others | Partial | Tested with two programs that use one folder at the same time, and with a plugin that loads a preset of the standalone app. A host with a sandbox has its own folder, see [Presets (F3)](#presets-f3) |
| P4 | The program contains a factory library of presets | Tested | |

## Model access

| ID | State | Note |
|---|---|---|
| M1 | Tested | Three providers use the same contract. A request can have an audio clip (F5) |
| M2 | Partial | The server in the standalone app is tested with a test tool, also with audio through the Agent Client Protocol (F5). In a DAW, a plugin can use the tool only while the GrooveLM app is open. No plugin in a real DAW used this server yet. The real `agy` got requests, but no track came from it yet |
| M3 | Partial | The Claude API and OpenRouter are tested with a test transport and a local server, OpenRouter also with an audio clip (F5). No request went to the real services |
| M4 | Tested | The first run recommends the Claude API, not the installed agent tool. This is a decision of the owner |
| M5 | Built | The keychain code has no test, because a test would change the keychain of the user |
| M6 | Tested | The use of a model with audio needs its own test (F5). Nobody did it yet |
| M7 | Tested | |
| M8 | Tested | "Working" also counts the explanations (F12). The text that finds a quota error of `agy` is a guess |

## Interface

| ID | State | Note |
|---|---|---|
| U1 to U5, U8 | Built | Checked with pictures of the interface. Tests cover Generate, Adapt with its two checkboxes (F4), the audio file (F5), Cancel, the state of the model, the page "Step" (F6), the explanation (F12) and the prompt in the tooltip at the title (F14). Nobody looked at this tooltip in a real window yet |
| U6 | Partial | Tests cover the keys of the pads, their description with the prompt (F14), the knobs, the step sequencer, the page "Step", the audio file, the explanation (F12), the transport and the record button. It was not tested with a screen reader |
| U7 | Tested | Also the wheel: one movement is one gesture for the host and one change for undo |
| U9 | Partial | The first run, the model settings, the view for a missing backend, the question before the first upload, the errors of an audio file (F5) and the standalone transport exist. The other screens are open |

## Quality

| ID | State | Note |
|---|---|---|
| Q1 | Partial | Before F7, eight example tracks at a buffer of 256 samples used about 3 percent of one core on an Apple M5 Max. With 16 knobs, one example track needs 0.2 to 1.8 percent. Not measured on an M1 |
| Q2 | Partial | The checks of the six examples took 0.14 to 1.1 seconds on an Apple M5 Max. Dropouts were not measured with a device |
| Q3, Q4 | Open | The tool for the measurement exists. See [Measurement of a model provider](../quality/measure-provider.md) |
| Q8 | Tested | The first run and the model settings show the text for each route. It also names the knobs, the notes and the audio file (F5). |
| Q5 | Built | Checks run on a worker thread |
| Q6, Q7 | Tested | |
| Q9 | Partial | Tests cover failed checks, compile errors, the memory limit and the overload protection. The backend runs in the process of the host, so a fault in Csound can stop the host |

## Match the harmony of the other tracks (F2)

[F2](specs/F2-match-harmony.md) is complete, and automatic tests cover it. These facts need a real model or a person:

| Fact | State | Note |
|---|---|---|
| A model follows the chords better with the notes | Open | No request went to a real model |
| A new part does not copy a different track, and drums do not get worse | Open | |
| A request with the most notes fits in a context of 80,000 tokens | Open | Only a calculation from the number of bytes. See [F2](specs/F2-match-harmony.md#the-size-of-a-request), and [F7](specs/F7-knob-pages.md#the-size-of-a-request) for the sizes with 16 knobs |
| A screen reader tells the state of the checkbox | Open | |

## Presets (F3)

[F3](specs/F3-presets.md) is complete, and automatic tests cover it. These facts need a DAW or a person:

| Fact | State | Note |
|---|---|---|
| Which hosts run GrooveLM in a sandbox, and thus have their own folder of presets | Open | Save a preset in Logic Pro, GarageBand and one VST3 host, and use "Show presets in Finder" |
| A space in the name of a preset does not start the transport of a DAW | Open | A test covers the transport of the standalone app |
| The test pattern sounds good with slow patches | Open | Nobody listened to it |
| "Show presets in Finder" opens the folder | Open | The tests do not open the Finder |
| The factory library has good sounds | Tested | The owner gave each of the 18 tracks 4 or 5 points. The corrections of F8 then changed the sound of six of them, and the owner accepted these |
| The menu on the screen | Open | The tests examine its items without a window of the system |
| A screen reader reads the window for the name | Open | |

## Adapt the current sound (F4)

[F4](specs/F4-adapt.md) is complete, and automatic tests cover it. No request with a current sound went to a real model.
A test costs money, so the owner starts it. These facts need a real model or a person:

| Fact | State | Note |
|---|---|---|
| A model gives an empty list of notes if the prompt does not ask for different notes | Open | See [To examine first](specs/F4-adapt.md#to-examine-first) |
| A model changes only what the prompt needs, and the user hears the change | Open | |
| A model keeps the page, the position, the label and the range of the knobs | Open | If not, step values and host automation lose their meaning (K5) |
| Adapted parts pass the check as often as new parts | Open | |
| Each provider accepts an empty list of notes with the present schema | Open | |
| A request with a very long sound fits in a context of 80,000 tokens | Open | Only a calculation from the number of bytes. See [F4](specs/F4-adapt.md#the-size-of-a-request), and [F7](specs/F7-knob-pages.md#the-size-of-a-request) for the sizes with 16 knobs |
| A screen reader tells the state of the two checkboxes | Open | |

## Use an audio file in the prompt (F5)

All parts of [F5](specs/F5-audio-prompt.md) are built, and automatic tests cover them. **The tests with real models are
open**, so F5 has no tick in [Planned features](features.md). They use the accounts of the owner, so only the owner
starts them. [Test a request with audio](../quality/test-audio.md) has the commands.

| Part | State | Note |
|---|---|---|
| Read the file and measure the clip | Tested | With signals from code and with clips that GrooveLM rendered |
| Audio rows, destination line and the question before the first upload | Tested | Without a window. The pictures show the three sizes. The dialog for the file is a window of the system and has no test |
| Requests with a clip | Tested | With test providers and a script in the place of `agy` |
| All tools of `agy acp` stay off | Open | If a tool runs, Antigravity must get only the measured values |
| GrooveLM can delete the conversation of `agy` together with the audio | Open | The texts tell the user that a copy can stay on the computer |
| Gemini hears the clip and gives a usable part, through Antigravity and on OpenRouter | Open | |
| "Match" fits with the file, and "Imitate" comes near to it | Open | Nobody listened to a result |
| A slow upload does not reach a time limit | Open | |
| The measured values are good for recorded music, for example a mix with a voice | Open | |
| A host with a sandbox can open the file again after a change of the start | Open | If not, the user reads "GrooveLM cannot open the file. Load it again." |
| A screen reader reads the strip, the mode and the question | Open | Test with VoiceOver |
| The notice about the rights in the question is sufficient | Open | It is not legal advice. The owner decides before a release |

## Step sequencer (F6)

[F6](specs/F6-sequencer.md) is complete, and automatic tests cover it. These facts need a DAW, an audio device or a
person, or have a limit:

| Part | State | Note |
|---|---|---|
| Own length of a track, shifts, retrigs, conditions and step values in playback | Tested | A probability and a jump always give the same notes (H2, H3) |
| Edits, "Reset notes", undo and redo | Tested | In `core` and with the keys of the editor. Not tested in a host, which can keep Command+Z for itself |
| Measurement of the load 2 seconds after an edit | Tested | With test instruments, and one test with Csound. Not in the running app |
| Sequencer below the pads: pages, Follow, click, keys, drag, length, Hide | Tested | Without a window. The pictures show the three sizes. Not tested with a screen reader |
| Page "Step" of the side panel: keyboard, drum list, list of notes, step values, shift, retrig, condition | Tested | Without a window. The pictures show the three sizes |
| Copy and paste of a step with Command+C and Command+V | Tested | Without a window. Not tested in a host, which can keep the keys for itself |
| Command+Z, Shift+Command+Z, Command+C and Command+V in Logic Pro and in a VST3 host | Open | If a host keeps the keys for undo, GrooveLM needs two buttons |
| Drags, menus and value fields in a real window with a mouse | Open | The tests send the events directly to the components |
| A screen reader reads the steps, the keyboard and the drum list | Open | Test with VoiceOver |
| The state "Engine: working" during the measurement after an edit does not disturb | Open | Look at it with "Grain cloud" |
| The examples sound good with fast step values | Open | Nobody listened to them |
| Step values together with recorded automation in a DAW | Open | Not tested in a host |

## Four pages of sound knobs (F7)

All parts of [F7](specs/F7-knob-pages.md) are built, and automatic tests cover them. **No model wrote a sound with 16
knobs yet**, so F7 has no tick in [Planned features](features.md). The runs with a model use the accounts of the owner,
so only the owner starts them. [Test the knob pages](../quality/test-knob-pages.md) has the commands.

| Part | State | Note |
|---|---|---|
| 16 knobs on four knob pages in the data, the engine, the check, the presets and the interface | Tested | Without a window. The pictures show the three sizes |
| Old sessions, presets and pasted tracks keep their 4 knobs and their sound | Tested | The samples of two stored sessions are equal |
| The six examples and the five recipes for the model have 16 audible knobs | Tested | Their level, their spectrum and their clicks were measured. Nobody listened to them |
| The answer of the model, its errors, the repair, Adapt, the locks and the audio clip with 16 knobs | Tested | With test providers |
| Each provider accepts the schema with `$defs` | Open | If not, there is a schema without references in the spec |
| A large model and a small model reach the targets of Q4 with 16 knobs | Open | More knobs give more places for a mistake |
| A model puts the four knobs of an old sound on the correct knob pages | Open | |
| Logic Pro and one VST3 host keep the automation of the old parameters and stay fast with 320 | Open | Not tested in a host |
| Hosts give the keys 1 to 4 to the editor | Open | |
| The load of 16 tracks and the time of the check on an older computer | Open | Measured only on an Apple M5 Max |
| A screen reader reads the strip and the buttons of the knob pages | Open | Test with VoiceOver |

## Sound modules (F8, F9)

All [sound modules](specs/F8-sound-modules.md) and their [instructions for the model](specs/F9-module-instructions.md)
exist. For a first test, agents in Claude Code wrote 50 tracks for 50 prompts. The owner listened to them. See
[the results](../quality/results/modules-claude-code-opus-5.6/SUMMARY.md).

| Fact | State | Note |
|---|---|---|
| The modules are in tune, have the correct level, and a reset gives the same samples | Tested | Only `syn_chord` and `fx_space` have a comparison with the samples of the original |
| Playback does not allocate and does not lock | Tested | |
| "Match harmony" tells the chord to other tracks | Tested | Only the text. No request went to a real model |
| A model uses the modules correctly | Partial | 50 of 50 tracks passed the check, and 45 use a module. These tracks have 4 knobs. No model used the modules in a track with 16 knobs yet, and no request went through GrooveLM to a provider |
| The tracks sound good | Partial | The owner gave 3.3 of 5 points on average. All 18 tracks with 4 or 5 points use a module. The tracks have older versions of some modules |
| The modules are better than the text without them | Open | The comparison A and B of F9. The owner starts it |
| The 32 FM patches sound good | Open | The owner did not listen to them one by one |
| The rights of the waves in the third wave bank | Open | The owner decided that the waves stay. Nobody examined the rights. See [F8](specs/F8-sound-modules.md#data-that-groovelm-does-not-use) |
| The modules run on an Intel Mac | Open | The originals compile. No test ran there |

## More sound modules (F10)

All 12 modules of [F10](specs/F10-more-modules.md) and [their instructions](specs/F10-model-text.md) exist:
`syn_grains`, `fx_texture`, `fx_echo`, `fx_fold`, `fx_ring`, `fx_vocoder`, `fx_shift`, `fx_tape`, `fx_drive`,
`fx_drift`, `fx_hall` and `fx_plate`.

| Fact | State | Note |
|---|---|---|
| The pitch, the echo time, the decay times and the frequency shift are correct, no argument gives a click, and a reset gives the same samples | Tested | |
| Two tracks with the same module do not change each other, and playback does not allocate and does not lock | Tested | |
| The effects have the sound of the originals | Tested | Tests compare the effects of Airwindows, Warps and CloudSeed with the original code. For the modules of Beads, there is only a [comparison of the renders](specs/F10-more-modules.md#the-renders) |
| The modules sound as good as in the listening test | Open | The owner compares the renders |
| A model uses the modules correctly | Open | No model got the new text yet |
| The three new examples for the model sound good | Open | They pass the check. Nobody listened to them |
| The modules run on an Intel Mac | Open | No test ran there |

## Debug panel (F13)

The [debug panel](specs/F13-debug-panel.md) is complete. These facts are not all tested:

| Fact | State | Note |
|---|---|---|
| Each step, a cancelled request and an exception of a provider give a complete entry | Tested | With test providers. No request went to a real model |
| The log keeps 50 requests and 32 MB of text at most, also with many threads | Tested | The tests also passed with the thread sanitizer. This is not a part of the usual test run |
| The list, the registers, Copy, Copy all, Clear, Find, and the size and place of the window | Tested | The test replaces the clipboard |
| The menu entry with its tick, the shortcut Shift+Command+D, and the end of the panel at a quit | Built | Nobody opened the panel in the running app yet |
| A screen reader reads the list and the texts | Open | Test with VoiceOver |

## Explanation (F12)

The [explanation](specs/F12-explain.md) is complete, and automatic tests cover it with test providers. These facts are
open:

| Fact | State | Note |
|---|---|---|
| Each provider accepts the request and its schema | Open | No request went to a real model. The owner starts the first one |
| The text is correct, has about 200 words, and a musician understands it | Open | |
| The text names only the modules in the list, and no artists, code or note numbers | Open | The request has these rules. GrooveLM does not examine the text |
| A screen reader reads the text and tells the end of the work | Open | Tests cover the names and the messages. Test with VoiceOver |

## Known limits

- A step value changes a knob of the effect and of the notes that sound in some milliseconds. A new note starts with the
  exact value. If the knob sets the cutoff or the bandwidth of a `butter` filter, a fast step gives a loud click. The
  examples and the instruments of the reference text use `zdf_2pole` there, and the reference text gives this rule to
  the model. Parts that exist already, or parts that a model writes against the rule, can click. A fast step of the Tone
  of "Grain cloud" still gives a quiet tick with low notes, about 40 to 55 dB below the peak. Nobody listened to the
  examples with fast steps yet. See the measurement in [F6](specs/F6-sequencer.md#the-half-time-of-a-step-value).
- In the VST3, the parameter "Bypass" is always the last one. Its index changed from 128 to 320 with the parameters of
  F7. Its id did not change.
- A host loop that does not have full cycles of a track stops the note that a negative shift moved before the first step
  of the loop. Such a note is then very short.
- The example part "Grain cloud" needs more than 25 percent of one core at 176.4 kHz and above if its Grain size is at
  the maximum, so it does not pass the check there. The user can load it, because examples do not go through the check.
- `fx_texture` with `kspread` 0, very dense grains and a `kfeedback` of 0.4 or more never becomes silent. Its level has
  a limit. The text for the model tells it not to do this (F10).
- `fx_echo` with the tape keeps a very quiet noise after the sound, at -84 to -70 dB (F10).
- `syn_noise` and `syn_pluck` can give very high peaks if their arguments jump far outside their ranges many times in
  each second. The limiter of the track turns them down (F8).
- If the user turns many knobs of one track to the maximum together, the track can be much louder than at the start. The
  limiter of the track then turns it down, and the sound can be compressed (F7).
- Automation of a sound with 4 knobs moves different knobs after the track gets a sound with 16. A plugin tells this in
  the message of the track (F7).
- If the user turns an effect to 0, a second knob of this effect does nothing, for example Room size (F7).
- At 88.2 and 96 kHz, "Grain cloud" can also fail the check if other programs use much memory at the same time.
- A part that does not load because it needs too much memory keeps some memory until the host closes. This occurs again
  each time that the user selects it.
- The overload protection measures time. The track that it stops can thus depend on the computer.
- Short load peaks that start only later in a part are not stopped at run time. See [Architecture](architecture.md).
- If the standalone app stops without its normal quit, for example after Force Quit, a running agent tool continues
  until its own end. This should take 150 seconds at most and uses the plan of the user.
- The standalone app works on 32 requests with the agent tool at the same time: a generation and an explanation for each
  of the 16 tracks. If a plugin and the app, or two plugins, need more together, each further request fails with a
  message. Nobody tested 32 requests with the real tool.
- If the user quits the standalone app during a request of a plugin with the agent tool, the request fails. The next one
  works when the app is open again.
- If the user locks a knob of a pasted track or of a preset and generates this track again, the label of the knob goes
  to the model. GrooveLM does not look for names of artists in it (G2).
- If the user adapts a pasted track or a preset, the labels of its knobs and the names of the variables in its code go
  to the model. GrooveLM does not look for names of artists in them (G2, F4). The same is true for the explanation of
  such a track (F12).
- Nobody examines the speech in an audio clip for names. A name in the speech can thus go to the model (G2, F5).
- The measured values of an audio clip can be wrong, for example the key and the tempo of a mix of many instruments. The
  request gives them to the model together with their confidence (F5).
- GrooveLM measures only bars of four beats. The tempo of a clip with three beats in a bar can be 2/3 or the half of the
  true one, and its accents are wrong (F5).
- The interface cannot take the permission for the upload back. For one track, remove its file (F5).
- If the notes of the other tracks need more than 12,000 bytes, the notes of some tracks do not go to the model. The new
  version then tells which tracks (F2). An explanation does not tell it (F12).
- If the folder has 500 presets of 20 KB, the first menu after the start needs about 0.1 seconds. Later menus are fast (F3).
- If two programs save a preset with the same new name at the same moment, the last file stays (F3).
- Tracks that generate at the same time do not match each other, because each request has only the notes of the current
  versions (F2).
- A recording has full bars, but it is not always a loop without a break: it has no tail after the last bar, and a
  recording from bar 1 has no tail of a bar before it. Tracks with different lengths also do not start again together
  after each full bar.
- The plugin code runs only on an Apple silicon Mac in the tests. The universal build was not tested on an Intel Mac.
