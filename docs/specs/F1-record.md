# F1: Record to a WAV file

The [common rules of the specs](README.md) apply. The decisions of the owner are in [Planned features](../features.md).

## Goal

The user records what the standalone app plays, and gets a WAV file that contains only full bars. The recording is live:
it has each change that the user makes while the tracks play. The plugins do not get this function.

## Behaviour

1. The user presses the record button in the header, or selects "Record" in the Session menu (Command+R).
2. If the transport is stopped, GrooveLM starts playback, and the recording starts at bar 1. If the transport plays, the
   recording starts at the next bar line.
3. The button shows the number of the bar that GrooveLM records now. The user can change everything except the tempo.
4. The user presses the button again. The recording ends at the end of the current bar. Playback continues.
5. A message shows the name and the folder of the file.

The user can also press Stop. The sound then stops at once, and the file ends at the last full bar.

### The button

The button is directly after Start. It shows a shape and a text, so colour is not the only signal. "Title" is the name
for a screen reader and also the tooltip.

| State | Shape | Text | Title | A press |
|---|---|---|---|---|
| Ready | Filled circle | `Record` | "Record full bars to a WAV file" | Starts |
| Waiting | Circle without fill | `Waits` | "The recording starts at the next bar. Press to cancel." | Cancels: no file, no message |
| Recording | Filled square | `Bar 4` | "GrooveLM records. Press to end at the next bar." | Ends at the next bar line |
| Ending | Square without fill | `Ends` | "The recording ends at the next bar." | Does nothing |
| Saving | Square without fill | `Saves` | "GrooveLM completes the file." | Does nothing |

"Saving" also covers one more case. If the user cancels before the file exists, for example while macOS asks for the
access to the folder, the state is "Saving" until the system returns from the file call. GrooveLM then keeps no file and
shows no message.

In a narrow header, the button shows only the shape, and in the state "Recording" also the number, for example `4`. In
all states except "Ready", the tempo control is disabled, with the tooltip "The tempo is locked during a recording."

### The Session menu

Two items come before "Audio settings...". The File menu of macOS shows them also.

| Item | Function |
|---|---|
| "Record", "Cancel recording" (Waiting) or "Stop recording" | The same as the button. Disabled in the states "Ending" and "Saving" |
| "Folder for recordings..." | A dialog to select a folder. It opens at the present folder. A new folder applies to the next recording |

### Messages

The notice bar of the editor shows the messages (`PluginProcessor::setNotice`). It gets as many lines as the text needs,
so a narrow window does not cut a message. A new recording removes the last message of the recorder.

| Case | Text |
|---|---|
| File complete | `Recorded 8 bars: "My session 120bpm 2026-12-25 14.30.05.wav". Folder: /Users/me/Downloads` (or `Recorded 1 bar`) |
| No full bar | `The recording has no full bar, so GrooveLM kept no file.` |
| No access | `GrooveLM cannot write in the folder <folder>. Allow it in System Settings, Privacy & Security, Files and Folders, or select a different folder in the Session menu.` |
| Folder missing | `The folder for recordings does not exist: <folder>. Select a different folder in the Session menu.` |
| Other error at the start | `GrooveLM could not make the file for the recording. Reason: <text of the system>.` |
| No audio at the start | `No audio device runs, so there is no recording. Open Session, then Audio settings.` |

If the user did not end the recording, one of these sentences comes before "File complete" or "No full bar":

| Cause | Sentence |
|---|---|
| `audioChanged`: the audio device or its settings change | `The audio device changed, so the recording ended.` |
| `noAudio`: no more audio blocks | `The audio device gave no more audio, so the recording ended.` |
| `sessionChanged`: a different session opens | `The session changed, so the recording ended.` |
| `jumped`: the position or the tempo jumps | `The position or the tempo changed, so the recording ended.` |
| `tooSlow`: the ring buffer is full | `The disk was too slow, so the recording ended.` |
| `writeFailed` | `GrooveLM could not write to the disk, so the recording ended. Look at the free space.` |
| `tooLong` | `A WAV file cannot have more than 4 GB, so the recording ended.` |

### What a bar is

A bar is always 4 beats. Bar lines are at the beats 0, 4, 8 and so on from the start of playback. The length of a track
and the global length do not change this. A recording is thus not always a loop without a break:

- With F6, a track with 12 steps and a track with 16 steps start together again only after 3 bars. A condition or a
  probability can make the period longer.
- A recording that starts at bar 1 from a stop does not have the tail of a bar before it.

GrooveLM does not show a warning for this.

## Decisions

| Decision | Source |
|---|---|
| Standalone app only. Live stereo mix as heard. No separate files for the tracks | owner |
| Start at bar 1 (stopped transport) or at the next bar line. End at the end of the current bar, without a tail | owner |
| Stop: the sound stops at once, and the file ends at the last full bar. Without a full bar: no file, and a message | owner |
| 24-bit WAV, sample rate of the device. Downloads folder as the default, with a setting | owner |
| Name from the session, the tempo, the date and the time. Tempo locked during a recording | owner |
| Playback continues after the second press | spec: the press ends the recording. Stop is a different button |
| A press before the first bar line cancels | spec: the user needs a way back |
| A press exactly on a bar line ends there. A later press records one more bar | spec: one rule without a tolerance |
| The tempo in the name has one decimal, only if it is not whole (`97.3bpm`) | spec: the header shows the same number |
| The name has the local time of the first press | spec: the name must exist before the file |
| Equal name: ` (2)`, ` (3)` and so on. GrooveLM never overwrites a file | spec: two copies of the app can run |
| The file has its final name from the start and always contains only full bars | spec: the file is usable after a crash |
| The file is open before playback starts | spec: a question of macOS must not remove the first bars |
| Our own WAV writer in `core`, not the writer of JUCE | spec: see "The WAV writer" |
| Round to the nearest 24-bit value, without dither | spec: the error is below -138 dB, and a test can compare each sample |
| 4 GB at most, no RF64 | spec: this is 4.1 hours at 48 kHz, and not all programs read RF64 |
| A quit does not ask because of a recording | spec: GrooveLM keeps the full bars, and a stop signal cannot ask |

## Design

```
processBlock ── OutputTap ── BarCapture ── ring buffer ── RecordingWriter (thread) ── WavFile
Recorder (message thread): states, folder, name, messages
```

| File | Contents or change |
|---|---|
| `core/include/octet/core/WavFile.h`, `core/src/WavFile.cpp` | Moved from `tools/`. `octet_render` and the recorder use it |
| `app/src/plugin/OutputTap.h` (new) | The contract between the processor and the recorder. The plugins contain only an empty pointer to it |
| `app/src/plugin/TempoText.h` (new) | `tempoNumber(double)`: the number that `tempoText` in `HeaderBar.cpp` makes now |
| `app/src/standalone/BarCapture.h`, `.cpp` (new) | Bar lines and ring buffer. No thread, no file |
| `app/src/standalone/RecordingWriter.h`, `.cpp` (new) | The writer thread and the file. It has its own files, so a test can use it with a small limit |
| `app/src/standalone/Recorder.h`, `.cpp` (new) | The states, the folder, the names and the messages |
| `app/src/ui/RecordButton.h`, `.cpp` (new) | The drawing of the button, a `juce::Button` |
| [PluginProcessor](../../app/src/plugin/PluginProcessor.h) | `setOutputTap`, and calls of the tap |
| [StandaloneShell.h](../../app/src/plugin/StandaloneShell.h), [HeaderBar](../../app/src/ui/HeaderBar.cpp) | The state of the recording, the button and the lock of the tempo |
| [PluginEditor](../../app/src/ui/PluginEditor.cpp) | The height of the notice bar |
| [SessionDocument](../../app/src/standalone/SessionDocument.h) | A callback before the session changes |
| [StandaloneApp.cpp](../../app/src/standalone/StandaloneApp.cpp) | Makes the `Recorder`, the commands and the menu items |
| [app/CMakeLists.txt](../../app/CMakeLists.txt) | The usage texts for macOS and the new tests |

### Processor

```cpp
class OutputTap {
public:
    virtual ~OutputTap() = default;
    /// Audio thread, after the engine. It must not allocate, lock or use files (H7).
    virtual void takeOutput(const Transport& start, StereoBuffer main, int numSamples) noexcept = 0;
    /// The audio stops or its settings change. Never at the same time as takeOutput.
    virtual void audioInterrupted() noexcept = 0;
};
```

- `processBlock` calls `takeOutput` one time at its end, with the transport of the first sample and all samples.
- `prepareToPlay` and `releaseResources` call `audioInterrupted` first. JUCE does not call them during a block.
- `setOutputTap(OutputTap*)` changes the pointer while it holds `getCallbackLock()`. The player of JUCE holds this lock
  during each block, so no block uses the old tap after the return. The app calls it only at its start and at its end.

### Bar lines

In the first block in which the transport plays, `BarCapture` takes the beat `B` and the tempo. After that, it only
counts samples, so rounding errors do not add up.

```
samplesPerBar = 4 * 60 * sampleRate / tempo
offset        = (4 * b - B) * samplesPerBar / 4     b: the smallest whole number with floor(offset + 0.5) >= 0
start         = floor(offset + 0.5)                 the bar line, in samples after the first sample of this block
line(n)       = floor(offset + n * samplesPerBar + 0.5) - start      bar line n, as a frame of the file
```

The engine rounds in the same way (`BeatGrid::edge`). A note on the bar line thus starts at the first frame. The sound
comes later than the position (32 samples with Csound), so frame `f` is output sample `start + f + latency`. The latency
is the value of `getLatencySamples()` at the start.

- **Second press:** the end is `line(n)` with the smallest `n >= 1` that is not before the position of the block. The
  capture continues for `latency` samples after the position of this line.
- **Stop:** the end is the last bar line at or before the stop. If a part of the last `latency` samples of that bar is
  missing, the capture takes it from the next blocks. The stop can change the last 31 of these samples at
  most, because Csound starts the release at the start of its frame. The number of samples stays exact.
- **Jump:** the tempo is different, or the beat is more than 1 sample away from the calculated beat. For example, the
  user presses Stop and Start between two blocks. The capture acts as for Stop, with the cause `jumped`.

### Capture and ring buffer

`BarCapture` is an `OutputTap` with the phases `idle`, `waiting`, `recording`, `ending` and `done`.

| Function | Thread | Work |
|---|---|---|
| `prepare(double sampleRate)` | Message | Only in `idle`. Allocates the ring, writes zeros to it and removes the result of the last recording, because the writer starts before `arm` |
| `arm(int latency)` | Message | Sets all plain members, then stores the phase `waiting` |
| `requestEnd()` | Message | Sets an atomic flag. The next block ends at the bar line, or cancels before the first one |
| `interrupt(CaptureEnd)` | No block runs | `done` at once, at the last full bar that is complete in the ring |
| `release()` | Message | After the end of the writer: `done` becomes `idle` |
| `phase()`, `bars()`, `end()` | Any | The phase, the number of full bars and the cause |
| `readyFrames()`, `peek(int& count)`, `consume(int count)` | Writer | Read the ring up to the last full bar |

- The ring has 12 seconds of stereo float: 4.6 MB at 48 kHz, 18 MB at 192 kHz. A bar has 4 seconds at most (60 BPM), so
  the disk can stop for 8 seconds.
- One thread writes to the ring and one thread reads from it, with one atomic counter for each. The audio thread never
  wakes the writer.
- The audio thread increases `readyFrames` only at a bar line. An unfinished bar thus never goes to the file.
- If a block does not fit in the ring, the capture ends at the last full bar with the cause `tooSlow`.
- After the audio thread stores `done`, it does not use the plain members in this block, because the message thread can
  call `release`, `prepare` and `arm` at that moment.
- `CaptureEnd` has the causes in "Messages", and also `pressed`, `cancelled`, `stopped` and `closed`.
- `Recorder` holds `getCallbackLock()` while it calls `interrupt`, for some instructions and one time for each
  recording. `audioInterrupted` calls `interrupt` without the lock, because no block runs then.

### Recorder

```cpp
Recorder(PluginProcessor&, juce::PropertiesFile&, std::function<juce::String()> sessionName);
void toggle();                       // the button and the command
void interrupt(CaptureEnd);          // before the session changes
void close();                        // before the app ends
RecordingView view() const;
juce::File folder() const;
void setFolder(const juce::File&);
std::function<void()> onStateChange; // the app calls commandStatusChanged()
juce::String recordingName(const juce::String& session, double tempo, juce::Time); // free function, without ".wav"
```

A start has these steps:

1. `toggle` reads the tempo of the session through the gate and gives it to `InternalTransport::setTempo`. The capture
   and the name then have the same tempo, also if the user changed it a moment before.
2. If the sample rate of the processor is 0, it shows the message "No audio at the start" and ends. If not, it calls
   `prepare` with this sample rate and starts the writer thread. The state is "Waiting".
3. The writer thread makes the file. A press or a call of `interrupt` in this step sets a flag. The thread then deletes
   the file and ends, and the capture never gets `arm`.
4. The timer (30 times each second) sees the open file. It calls `arm`, and then `transport().play()` if the transport
   is stopped. If the sample rate changed since step 2, the recording ends with `audioChanged`. If the recording ends
   in "Waiting" with `noAudio`, and this step started the transport, the recorder also stops the transport.

During a recording, the timer also looks for these cases:

- `blockCount()` does not change for 0.5 seconds: `interrupt(noAudio)`. In "Waiting", the message is "No audio at the
  start".
- The phase is `waiting`, and the transport does not play: the user pressed Stop. `interrupt(stopped)`.
- The writer reports an error: `interrupt` with `writeFailed` or `tooLong`.
- The writer thread is at its end: the timer calls `release` and shows the message. `SessionDocument` clears the notice
  when a session opens, so the message must come from the timer and not from `interrupt`.

### Writer thread

`RecordingWriter` is a `juce::Thread` and does all file calls, because macOS can stop a call until the user answers a
question. It does these steps, waits 50 ms, and starts again:

1. Write all frames up to `readyFrames`, in parts of 8192 frames at most.
2. If there were new frames, call `WavFile::saveHeader`. The file is now a correct WAV file with all full bars.
3. If the phase is `done` and no ready frames are left, close the file. If it has no frames, delete it.

If a write fails, the thread calls `cutTo` with the frames of the last good `saveHeader` and ends. If the ready frames
do not fit in `WavFile::maxFrames`, it does not write them and ends with `tooLong`.

### The WAV writer

- **`AudioFormatWriter::ThreadedWriter` of JUCE:** no. Its `write` uses a mutex (H7), and it ignores write errors.
- **`WavAudioFormat` of JUCE on our own thread:** no. `FileOutputStream::setPosition` ignores the result when it writes
  its buffer, so a full disk can stay hidden.
- **`tools/WavFile`:** yes, but the app does not link it, and it writes only 32-bit float. It thus moves to `core`.

```cpp
enum class SampleFormat { float32, pcm24 };
WavFile(const std::filesystem::path&, int sampleRate, SampleFormat = SampleFormat::float32);
bool saveHeader();               // writes the header for all frames until now, then flushes. False after an error
bool cutTo(std::int64_t frames); // makes the file shorter, writes the header and closes the file
static std::int64_t maxFrames(SampleFormat);
```

`write` and `finish` stay. The files of `octet_render` do not change. `pcm24` has a header of 44 bytes with the format 1
(PCM) and 6 bytes for each frame. The value is `round(sample * 8388608)`, limited to 24 bits. The file has no metadata.

### File name and folder

- The name is `<session> <tempo>bpm <YYYY-MM-DD> <HH.MM.SS>`. The session is `SessionDocument::name()`, thus "Untitled"
  before the first save.
- GrooveLM uses `juce::File::createLegalFileName` for the session name, removes spaces and points at its two ends, and
  cuts it to 180 bytes at the border of a character. If nothing is left, it uses "Untitled".
- The writer thread makes the file with `std::fopen(path, "wbx")`, closes it, and opens it with `WavFile`. `EEXIST`
  gives the next number. `EACCES` and `EPERM` give "No access", and `ENOENT` gives "Folder missing".
- The folder is the key `recordingsFolder` in the settings file of the standalone app (`GrooveLM.settings`), as an
  absolute path. Without the key, it is `Downloads` in the home folder. GrooveLM never makes or replaces a missing
  folder.

### Permission of macOS

Apple says that an app can use a new file that it made in Downloads [without a
question](https://developer.apple.com/documentation/bundleresources/information-property-list/nsdownloadsfolderusagedescription).
GrooveLM thus makes only new files and never lists the folder. A question can still appear, for example for a different
folder. It then appears at the first press, before playback starts, and the state is "Waiting" until the answer. After a
press in this time, it is "Saving".

`juce_add_plugin` gets `PLIST_TO_MERGE` with the text "GrooveLM stores your recordings and opens your sessions and audio
files in this folder." for the keys `NSDownloadsFolderUsageDescription`, `NSDocumentsFolderUsageDescription`,
`NSDesktopFolderUsageDescription`, `NSRemovableVolumesUsageDescription` and `NSNetworkVolumesUsageDescription`. The
audio files come from F5.

### Interface and app

- `StandaloneShell` gets `RecordingView recording() const` and `void toggleRecording()`, both pure virtual.
  `RecordingView` has a `State` (`ready`, `waiting`, `recording`, `ending`, `saving`) and `int bar`, from 1.
- `HeaderBar` shows the button only if there is a shell. `showPlayback` reads `recording()` 30 times each second.
- The button is 84 pixels wide. If the header is less than 860 pixels wide, the button has 44 pixels, and the tempo
  control has 168 pixels and not 202. `kOneRowWidth` changes from 1400 to 1520, because one row needs 1516 pixels.
- During the lock, `onChange` and `onReset` of `tempo_` also do nothing. This covers the time before the next call
  of `showPlayback`. When the lock starts, the header ends a drag and closes an open value editor without a change. If
  the tempo control has the keyboard focus, the record button gets it. A disabled control loses the focus, and without
  a focus the keys do not work (U6).
- `StandaloneApp` gets the commands `record` and `chooseRecordingsFolder`.
- `SessionDocument` gets `std::function<void()> beforeSessionChange`, which the app connects to
  `interrupt(sessionChanged)`. `startUntitled` calls it in its action before `transport().stop()`, and `openNow` calls
  it directly before `loadSessionText`. The recording continues during the question about unsaved changes and after
  Cancel.
- `StandaloneApp::shutdown` calls `Recorder::close` first. `close` interrupts the capture, removes the tap, and waits 5
  seconds at most for the writer thread. After the exit signal, the thread does the steps one last time without a wait.
  If the system still holds the thread in a file call after 5 seconds, the thread keeps its objects until the program
  ends. The `Recorder` goes away after the window and the document.

## Limits and errors

| Case | Result |
|---|---|
| Stop before the first bar line | The message "No full bar" |
| Device or sample rate changes, or the device goes away | The file ends at the last full bar. Playback continues with the new device, as today |
| Different session opens | The file ends at the last full bar, also if the new session file is not correct |
| Save as during a recording | The recording continues. The name stays as it was at the first press |
| Disk is full, or the disk goes away | The file keeps the bars until the last good `saveHeader`, if the disk still exists |
| Quit, `SIGTERM` or Control-C | The file ends at the last full bar. There is no message |
| Crash or Force Quit | The file stays with all bars until the last `saveHeader`, possibly with 0 bars. GrooveLM does not delete it |
| Overload protection stops a track | The recording continues without the track, as the user hears it. The pad shows the state |
| The device misses a block | No gap in the file, because the capture counts samples and not time |
| Record shortly after Stop | Bar 1 contains the tail that the user still hears |

## Changes of requirements

| Place | New state or text |
|---|---|
| [status.md](../status.md), A4 | "Partial": "The standalone app records full bars to a WAV file. The app has no offline export and no MIDI export. `octet_render` writes audio files from the command line" |
| status.md, A1 and T3 | Add to A1: "The record button also starts the transport". Add to T3: "The control is locked during a recording" |
| status.md, H7 and U6 | Add to H7: "A second test does the same during a recording". Add the record button to U6 |
| [architecture.md](../architecture.md) | The thread "Recording writer (temporary)", a section "Recording", and `WavFile` in the text about `core/` |
| [README.md](../../README.md) | One sentence about the record button and the default folder |

## Tests

| File | Tests |
|---|---|
| `tests/core/wav_file_test.cpp` (new) | The bytes of a short `pcm24` and a short `float32` file. Values at -1, 0 and 1. A copy of the open file is correct after `saveHeader`. `cutTo` gives the exact size. With a file limit (`setrlimit`, `RLIMIT_FSIZE`, and `SIGXFSZ` ignored), `saveHeader` returns false, and `cutTo` gives a correct file |
| `app/tests/BarCaptureTests.cpp` (new) | Each input sample has its own value. With 60, 97.3, 120 and 180 BPM, 44.1, 48 and 96 kHz, blocks of 1, 17, 512 and 4096 samples, and a latency of 0 and 32: each frame of the result is exact |
| same | 200 bars at 97.3 BPM and 44.1 kHz have `round(200 * samplesPerBar)` frames |
| same | Start in the middle of a bar, exactly on a line, and with a line that rounds to the first sample of the next block |
| same | End request in the middle of a bar, exactly on a line, and before the first line |
| same | Stop 1 to 31 samples after a bar line: this bar is complete. Stop in bar 1: 0 frames |
| same | Jump, tempo change, `audioInterrupted`, and a ring that nobody reads: the last full bar and the correct cause |
| same | A new recording starts directly after `done`, while the audio thread is still in its block. The thread sanitizer examines this |
| `app/tests/RecorderTests.cpp` (new) | `Host` as the standalone app, with a temporary folder. The file with 2 bars of the example session is equal to the output of `processBlock`, moved by the latency and rounded. A JUCE reader finds 24 bits, 2 channels and the sample rate |
| same | A stopped transport starts at beat 0. Playback continues after the end |
| same | `recordingName`: the example of the owner, 97.3 BPM, forbidden characters, a long name with emoji, an empty name |
| same | An equal name gets ` (2)`, and the first file does not change |
| same | Folder missing, and folder without write access: the exact message, no playback, no file |
| same | The system holds the file call (`FileCallGate`): "Waiting" without playback, "Saving" after a cancel, and `close` waits 5 seconds at most |
| same | No full bar, no audio blocks, `prepareToPlay` and `close` during a recording |
| same | A full disk (`RLIMIT_FSIZE`) and a small limit for the frames: the file keeps the bars before the problem |
| same | A note on a bar line is at the first frame of the file |
| same | The folder goes to the settings and comes back. The default is `Downloads` (only the path, no file) |
| `app/tests/ProcessorTests.cpp` | 5 minutes with an active recording: no allocation and no lock in `processBlock`. The output is equal with and without a tap |
| `app/tests/SessionDocumentTests.cpp` | `beforeSessionChange` comes before the change for New, Example and Open, and not after Cancel |
| `app/tests/EditorTests.cpp` | With a fake shell: Return presses the button, each state has its title, and the tempo is locked. The lock ends a drag, and the keys work after it. Without a shell: no button. A long message is complete in a narrow window |
| `octet_ui_snapshot` | Pictures for "Waiting", "Recording" (bar 128, in all widths where the header changes), "Ending" and two long messages |

`octet_app_tests` has a list of its files, so add the new files of `app/tests` and `app/src/standalone`. The commands in
`StandaloneApp.cpp` have no automatic test, as today.

## Work steps

1. Move `WavFile` to `core`. Add `pcm24`, `saveHeader`, `cutTo` and `maxFrames`. Change `octet_render`.
2. Add `OutputTap` and `setOutputTap`.
3. Add `BarCapture`.
4. Add `TempoText.h`, `Recorder`, `RecordingView` and the H7 test. There is no interface yet.
5. Add `beforeSessionChange`, the functions of the shell, `RecordButton`, the header layout, the tempo lock, the
   commands, the order in `shutdown` and the usage texts. Update `octet_ui_snapshot`.
6. Change the documents, and tick F1 in `features.md`. The examinations below are still open.

## Not in this version

- Separate files for the tracks, an offline export and a MIDI export
- A fixed number of bars, a start at the start of the loop, and a count-in
- The tail of the effects after the last bar
- Other bit depths, formats and sample rates, RF64, and the tempo in the header of the file
- A command that shows the file in the Finder, and playback of a recording

## Not examined yet

These points need a real device, a different macOS or a DAW. The pictures of the header in the widths 800, 880, 1180,
1420, 1540 and 1600 pixels are examined, and no text is cut.

| Not verified | How to examine it |
|---|---|
| macOS shows no question for a new file in Downloads, also with an ad-hoc signature and after a new build | Run a small app on macOS 12 and on the newest macOS. Reset with `tccutil reset SystemPolicyDownloadsFolder <bundle id>` |
| The error code after the user refuses the access (`EPERM` or `EACCES`) | In the same test, use the Desktop folder and refuse |
| JUCE calls `releaseResources` or `prepareToPlay` for each change and loss of the device, and never during a block. A missed block makes no gap | This comes from the code only. Change the sample rate and pull out a USB device during a recording |
| 8 seconds are sufficient for a slow disk | Record for one hour to a USB stick and to a network folder, and log the highest level of the ring |
| A DAW and a sampler open the file, and the loop has the correct length. The readers of JUCE, macOS (`afinfo`) and FFmpeg read it correctly | Load a file into two DAWs and one hardware sampler |
