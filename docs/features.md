# Planned features

This page lists the features that GrooveLM should get. Each feature has a fixed number. A new feature gets the next
number. Do not use a number again.

Tick the checkbox when the feature is built and an automatic test covers it. This is the state "Tested" in
[Status of the requirements](status.md).

Each feature has a spec. The [common rules of the specs](specs/README.md) apply to all of them.

- [x] **F1** [Record to a WAV file](#f1-record-to-a-wav-file)
- [x] **F2** [Match the harmony of the other tracks](#f2-match-the-harmony-of-the-other-tracks)
- [x] **F3** [Store a track as a preset](#f3-store-a-track-as-a-preset)
- [x] **F4** [Adapt the current sound](#f4-adapt-the-current-sound)
- [ ] **F5** [Use an audio file in the prompt](#f5-use-an-audio-file-in-the-prompt)
- [x] **F6** [Step sequencer for the active track](#f6-step-sequencer-for-the-active-track)
- [ ] **F7** [Four pages of sound knobs](#f7-four-pages-of-sound-knobs)
- [ ] **F8** [Sound modules as opcodes](#f8-sound-modules-as-opcodes)
- [ ] **F9** [Teach the model to use the sound modules](#f9-teach-the-model-to-use-the-sound-modules)
- [ ] **F10** [More sound modules](#f10-more-sound-modules)
- [x] **F11** [Remove the companion app](#f11-remove-the-companion-app)
- [x] **F12** [Explain sound design and composition](#f12-explain-sound-design-and-composition)
- [x] **F13** [Debug panel](#f13-debug-panel)
- [x] **F14** [Track description only on hover](#f14-track-description-only-on-hover)

## F1: Record to a WAV file

Spec: [F1](specs/F1-record.md)

- The standalone app has a record button.
- A recording contains only full bars. It is the live stereo mix with all changes that the user makes.
- If the transport is stopped, the button starts playback and records from bar 1. If the transport plays, the recording
  starts at the next bar line.
- A second press stops the recording at the end of the current bar. The file ends exactly at the bar line, without the
  tail of the effects.
- If the user presses Stop in the middle of a bar, the sound stops at once, and the file ends at the last full bar. If
  there is no full bar, GrooveLM keeps no file and tells the user.
- The user cannot change the tempo during a recording.
- GrooveLM stores the recording as a WAV file with 24 bits. The default folder is the Downloads folder.
  The user can change the folder in the settings.
- GrooveLM makes the file name from the session, the tempo in BPM, the date and the time. For example:
  `My session 120bpm 2026-12-25 14.30.05.wav`.

Related: requirement A4 (export) is still open for an offline export and for MIDI. A separate file for each track is not
a part of this feature.

## F2: Match the harmony of the other tracks

Spec: [F2](specs/F2-match-harmony.md)

- The prompt section has the checkbox "Match harmony to existing tracks".
- The checkbox is on by default.
- If it is on, GrooveLM adds the exact notes of the other harmonic tracks to the prompt.
- GrooveLM does not add drum tracks. It does not add tracks that the user cannot hear because of mute or solo.

Each other track also has a summary in the request: the title, the prompt, the number of notes, the lowest note and the
highest note. The field `pitched` of a part separates harmonic tracks from drums and sounds without a pitch. A test with
a real model is still open. See [Status](status.md#match-the-harmony-of-the-other-tracks-f2).

## F3: Store a track as a preset

Spec: [F3](specs/F3-presets.md)

- Each track has a "Presets" button with the commands to save and to load a preset.
- The user selects what the preset contains: the patch and the composition, only the patch, or only the composition. The
  patch is the sound with its knobs. The composition is the notes.
- A patch keeps the notes of the track. A composition keeps the sound of the track.
- Each load makes a new version of the track.
- When the user saves a preset, a small window shows the title of the track as a proposal for the name.
- If the user loads only a patch into an empty track, GrooveLM adds a short test pattern. GrooveLM refuses to load only
  a composition into an empty track.
- Each preset is one file. The standalone app and the plugins use the same folder.
- The menu also has a factory library with 18 presets. They have 4 knobs.

## F4: Adapt the current sound

Spec: [F4](specs/F4-adapt.md)

- The prompt section has a check button for this function.
- If it is on, the model changes the current sound of the track as the new prompt tells.
- If it is off, the model writes a new sound, as today.
- It is off for the first sound of a track. After that, it is on by default. An example track does not count as the
  first sound. A pasted track and a preset count.
- The source is always the sound that plays now. A second click with the same prompt changes it again.
- The checkbox "Keep composition" is off by default. If it is on, the notes stay the same. If it is off, the model can
  also change the notes.

The request must then contain the code, the notes and the knobs of the current version.

## F5: Use an audio file in the prompt

Spec: [F5](specs/F5-audio-prompt.md)

- The prompt section has a button that loads an audio file.
- GrooveLM sends the audio file to the model together with the prompt. The model analyses the file.
- The user selects one of two modes:
  - **Match:** the model writes a new part that fits with the audio file in key, rhythm and character. This is the
    default.
  - **Imitate:** the model copies the sound and the notes of the audio file as closely as it can.

- GrooveLM measures the file on the computer (for example key, tempo, rhythm and spectrum) and sends the values as text
  to each model. A model that accepts audio also gets the audio, also through Antigravity.
- GrooveLM uses 30 seconds of the file at most. The user selects the start.
- Before the first upload, GrooveLM asks the user one time. After that, a line at the file always shows where the audio
  goes.
- The file stays with the track until the user removes it or closes the session. The saved session does not contain it.

All parts are built, and automatic tests cover them. The checkbox has no tick, because the tests with real models are
still open: no clip went to a real model yet. Only the owner can start them, with
[Test a request with audio](../quality/test-audio.md). They must show that:

- all tools of Antigravity stay off, and GrooveLM can delete its copy of the audio
- the Gemini models hear the clip, through Antigravity and on OpenRouter
- the answers are usable tracks
- a slow upload does not reach a time limit.

[Status](status.md#use-an-audio-file-in-the-prompt-f5) has all open facts.

## F6: Step sequencer for the active track

Spec: [F6](specs/F6-sequencer.md)

- A step sequencer is below the tracks. Its style is the Elektron Analog Rytm.
- The sequencer always shows the active track.
- A click selects a step and shows its trig page. If the step is empty, the click also adds a note. A click on the
  selected step mutes it. The Delete key removes its notes.
- On the trig page, the user can:
  - enable and disable the note
  - set one or more notes with a small keyboard or a drum list, each with its own velocity and length
  - shift the notes by up to half a step. The user can also drag a step to a different step.
  - add and reset the automation of the knobs
  - set a retrig: rate, length and velocity fade
  - set a condition: probability, A:B or 1ST, also inverted
- The trig page is in the side panel, in the place of the track page. The four large knobs stay in the same place.
- While a step is selected, the knobs change only this step. The value acts until the next step that has a note or a
  knob value.
- The sequencer has undo and redo. In a small window, the sequencer gets lower, and a button hides it.
- The session has a global length of 1 to 4 bars.
- Each track has its own length in steps, as on Elektron devices. For example, 12 of 16 steps or 24 of 32 steps. The
  length of a track is not longer than the global length.
- Each track repeats its own length freely. The tracks do not start again together at the end of the global length.
- An old session with 8 bars opens and plays all 8 bars. If the user changes the length, the choice is 1 to 4 bars.
- Command+C copies a step, and Command+V pastes it on a different step.
- An edit changes the current version. GrooveLM keeps the notes of the model, and "Reset notes" brings them back.

In the interface, the trig page has the name "Step". The tests in a DAW and with a screen reader are still open. See
[Status](status.md#step-sequencer-f6).

## F7: Four pages of sound knobs

Spec: [F7](specs/F7-knob-pages.md)

- Each new sound has 16 knobs on four knob pages, in place of four knobs. Each knob page has four knobs.
- The knob pages are:
  - **Texture:** the color and the structure of the sound
  - **Shape:** the envelopes
  - **Effects:** the effects
  - **Filter:** the filter
- Every new sound has all four knob pages. The four knobs of each knob page are useful for this sound.
- The model selects the knobs of a knob page freely, in a usual order. For example, Filter starts with Cutoff and
  Resonance, and Shape starts with Attack. A drum kit can have Kick decay and Snare decay.
- Each track has its own selected knob page.
- Sounds that exist already keep their four knobs on one page and sound the same. This applies to saved sessions, pasted
  tracks and presets. If the user generates or adapts such a sound, the new version has the four knob pages. There is no
  button that converts a sound.
- The built-in examples get 16 knobs. They are rewritten by hand.
- This feature comes at the end, after F5.

All parts are built, and automatic tests cover them. The checkbox has no tick, because the tests with real models are
still open: no model wrote a sound with 16 knobs yet. Only the owner can start them, with
[Test the knob pages](../quality/test-knob-pages.md). They must show that:

- each provider accepts the new format of the answer
- the models write 16 useful knobs, and enough tracks pass the check
- Adapt puts the four knobs of an old sound on the correct knob pages.

[Status](status.md#four-pages-of-sound-knobs-f7) has all open facts.

## F8: Sound modules as opcodes

Spec: [F8](specs/F8-sound-modules.md)

- The code of a track can use the open source sound code of Plaits, Elements, Rings and Clouds.
- All engines of Plaits are available, and also Elements, Rings and Clouds.
- Each module is an opcode, so it works together with all other opcodes.

All parts are built, and automatic tests cover them. The checkbox has no tick, because these facts are still open:

- the owner did not listen to the 32 FM patches one by one
- nobody examined the rights of the waves in the third wave bank.

[Status](status.md#sound-modules-f8-f9) has all open facts.

## F9: Teach the model to use the sound modules

Spec: [F9](specs/F9-module-instructions.md)

- The model gets very good instructions for the modules of F8.
- The model uses a module if it makes sense for the prompt.

The instructions are built, and automatic tests cover them. The checkbox has no tick, because these parts are still open:

- the comparison of the text with and without the modules, with a real model
- the three listening sessions of the owner
- the table of `octet_generate` that counts the modules.

[Status](status.md#sound-modules-f8-f9) has all open facts.

## F10: More sound modules

Spec: [F10](specs/F10-more-modules.md), with [the text for the model](specs/F10-model-text.md)

- The code of a track can use 12 more modules: a grain source, grains, tape echo, wave folder, ring modulator, vocoder,
  frequency shifter, tape, mixer drive and three long reverbs.
- The model gets instructions for them, as for the modules of F8.

All parts are built, and automatic tests cover them. The checkbox has no tick, because the owner must first compare the
renders of the modules with the sounds of the listening test.

[Status](status.md#more-sound-modules-f10) has all open facts.

## F11: Remove the companion app

Spec: [F11](specs/F11-remove-companion.md)

- The app GrooveLM Companion goes away. The standalone app starts the agent tool.
- In a DAW, a plugin can use the agent tool only while the GrooveLM app is open.

All parts are built, and automatic tests cover them. The tests use a test tool, not the real `agy`.

## F12: Explain sound design and composition

Spec: [F12](specs/F12-explain.md)

- The side panel has two registers in the place of the code: "Explanation" and "Code".
- A button asks the model to explain the sound design first, and then the composition.
- GrooveLM names the sound modules in the code, for example Plaits.
- Each version keeps its explanation in the session.

All parts are built, and automatic tests cover them with test providers. No request went to a real model yet, so nobody
knows how good the explanations are. [Status](status.md#explanation-f12) has the open facts.

## F13: Debug panel

Spec: [F13](specs/F13-debug-panel.md)

- The Session menu of the standalone app opens a window with the last 50 requests to the model.
- The window shows the complete prompts and the complete answers. Nothing goes to the disk.

All parts are built, and automatic tests cover the log, the panel and its window. The menu entry and the shortcut have
no test, and nobody opened the window in the running app yet.

## F14: Track description only on hover

Spec: [F14](specs/F14-description-on-hover.md)

- The pads do not show the prompt. A tooltip at the title shows it.

All parts are built, and automatic tests cover them.
