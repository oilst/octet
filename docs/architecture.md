# Octet architecture

```
app/                JUCE shell: VST3, Audio Unit, standalone; interface
core/               session data, sequencer, mixer, engine, controller (no JUCE)
backends/csound/    the Csound backend
tools/              octet_render, an offline renderer
tests/              Catch2 tests for core, backends/csound and both together (integration)
app/tests/          tests of the shell, without a window or an audio device: see "Tests of the shell"
app/tools/          octet_ui_snapshot, which writes pictures of the interface
```

Dependencies go in one direction: `app` and `tools` use `core` and the backends. A backend uses only the contract
in [Backend.h](../core/include/octet/core/Backend.h). `core` does not know a specific backend and does not use JUCE.

## Threads

| Thread | Work | Rules |
|---|---|---|
| Audio | `Engine::process`, `Instrument::render` | No allocation, lock, file access or compile (H7) |
| Message | `SessionController`, interface, `Engine::setProgram`, `Engine::collectGarbage` | Waits for the load threads in `prepare`, and for the worker when a state opens during an offline render |
| Worker (one) | `Backend::check`, `Backend::load` | Results go to the message thread in `update()` |
| Load threads (temporary) | `Backend::load` in `prepare` | One for each processor core at most. `prepare` waits for them and takes the results directly |

`Backend::load` can thus run on several threads at the same time, also at the same time as the worker.

The message thread gives a `Program` (instrument, notes, gain, knob ranges) to the audio thread through an atomic
pointer. The audio thread gives old programs back through a queue. Only the message thread destroys them.

Some hosts call `prepareToPlay` or the state functions from a different thread. `SessionGate` puts a lock around the
controller for this. Two rules prevent a deadlock: no code calls the host while it holds the lock, and the holder never
waits for the message thread. The audio thread does not use this lock.

A `TrackParameter` holds its value and the mark "the host changed it" in one atomic word. A host change and an update
of the session at the same moment thus cannot remove each other. The host change wins. Before a new program goes to the
engine, the controller writes the knob values of the new version into the parameters.

## Time

The position in beats comes from the host, or from the transport of the standalone app. The sequencer calculates the
notes of a block from that position (H2). Csound works in blocks of 32 samples, so the backend delays its output by a
constant 32 samples. The plugin reports this delay to the host. Because of the constant delay, the output does not
depend on the block size of the host (C9, H3).

In the plugin, the session has the tempo of the host. Until the host gives a tempo, the session keeps its own tempo. A
host can give a position without a tempo. The tempo of the session then applies.

`Engine::reset` sets a flag. The next block then starts from silence: no tails, no delay lines, and the same random
numbers as after a load. Hosts call it between two passes, so each pass gives the same samples (H3).

## Checks before a part plays

1. The part is parsed and limited (`parsePart`).
2. The code is scanned. Only opcodes on the allow list pass (Q6). One statement can have 200 operators and functions at
   most. The constant delay times can be 30 seconds in total in the effect and 4 seconds in the voice.
3. The code compiles on a stack of 8 MB, because the compiler of Csound calls itself for each part of an expression.
4. The backend renders up to two bars offline and measures the result (G5, G8, K7). It also renders the two bars with
   the most notes and measures the processor load, as an average and for each block of 512 samples.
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
| 60 % of one core for all tracks together | Controller | Each track that plays shows a message with the name of the most expensive track |
| 100 % during playback | Overload protection of the engine | The engine stops the most expensive track |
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

The memory limit is 64 MB for sample rates up to 48 kHz. Above that, it increases with the sample rate, to 512 MB at
most. The arena keeps 1 MB in reserve, because Csound needs memory to unload an instance. A version that did not load is
not loaded again for the same sample rate, also if the host changes between sample rates. The user can select it to try
again.

## Errors during playback

An opcode can have a runtime error after the check, for example when the user moves a knob. The track then stops and is
silent. Its state shows a message. The other tracks continue (Q9). A reset of the host makes the track ready again.

## Levels

The check proposes a gain for each part (G8). It measures at most two bars, so a later bar can be louder. For this
reason each track has a limiter at full scale after its fader. The main output is the sum of the tracks times 0.8,
followed by a second limiter at 0.98 (Q7).

## Session state

A session file, the state of the plugin and the state of the Audio Unit have the same JSON text (D4, H6).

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
| `octet_app_tests` | The processor, the parameters, the editor and the session file of the standalone app. The test calls the processor as a host does and sends events to the components |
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

## Patch for JUCE

`cmake/PatchJuce.cmake` changes one number in JUCE. Without the patch, the plug-in wrappers of JUCE allocate memory in
each audio block if a host uses all 17 outputs. The build applies the patch to the copy that it downloads. If you give
your own copy with `FETCHCONTENT_SOURCE_DIR_JUCE`, run the script on it one time. CMake shows a warning if the patch is
missing.
