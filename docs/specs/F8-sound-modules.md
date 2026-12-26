# F8: Sound modules as opcodes

The [common rules](README.md) apply. The owner decisions are in [Planned features](../features.md).
[F9](F9-module-instructions.md) tells how the model learns to use the modules.

## Goal

The code of a track can use the sound modules of four open synthesizer modules: Plaits, Elements, Rings and Clouds.
Each module is an opcode of the Csound backend. The model can combine it with all other opcodes, for example a chord
module with a Csound filter, a delay and a grain module.

There is no new backend. Old sessions, presets, knobs, the check and "Adapt current sound" work as today.

**State:** all [work steps](#work-steps) are built. The names and the ranges in the tables below are those of the code.
The owner has not yet listened to the 32 FM patches.

In this spec, "module" is one of the new opcodes, and "original" is the source code that it uses.

## Decisions

| Decision | Source |
|---|---|
| All engines of Plaits, and Elements, Rings and Clouds | owner |
| Opcodes in the Csound backend, not a new backend. Reason: a session has one backend, so a second one could not play together with the present tracks. The opcodes also use the present check, guard, knobs and presets | owner |
| One opcode for each type of sound, not one opcode with a number for the engine. Reason: "harmonics 0.4" has a different meaning in each engine, and a name such as `kdecay` tells the model what the argument does | spec |
| Arguments in musical units where a unit exists: a chord number, octaves, a ratio. The other arguments go from 0 to 1. Reason: in a test, a chord value of 0.28 gave a minor triad, but the prompt needed a minor 9 chord | spec |
| Own names with the prefixes `syn_`, `res_` and `fx_`. Reason: the author asks that nobody uses "Mutable Instruments" for other products, and does not recommend the names of the modules. The names of the originals are only in the README, in the licence texts and in these specs. Since [F12](F12-explain.md), the register "Explanation" and its request also have them, by decision of the owner | spec |
| The originals run at their own sample rate, and the opcode converts it. Reason: filters, envelopes and tables are made for this rate. Other rates change the sound | spec |
| The state of the random numbers belongs to each opcode, not to the program (H3) | spec |
| The FM patches and the spoken words of the originals are not in GrooveLM. Reason: the source says that they come from DX7 files and from "various TI ROMs". The engines stay. See [Data that GrooveLM does not use](#data-that-groovelm-does-not-use) | spec |
| The effect modules are only in "fx", and the resonators are in both sections | spec |

## The modules

`kamp` is the peak level, as in `vco2`: `kamp` 1 gives a peak of about 1. `kfreq` is in Hz. An argument without a
range goes from 0 to 1. The names of the arguments are fixed after the measurement of step 4, because a name must tell
what the user hears. The complete text for the model is in [OpcodeGuide.cpp](../../backends/csound/src/OpcodeGuide.cpp).

### Sources, from Plaits

These opcodes give one audio signal and go in "voice". `syn_strings` gives `aL, aR`. The last argument `imodel` is
optional. It selects the second output of the original.

| Opcode | Arguments after `kamp, kfreq` | Original |
|---|---|---|
| `syn_analog` | `kinterval` (-24 to 24 semitones), `ksquare`, `ksaw` [, `imodel` 0 two oscillators, 1 sync lead with `kinterval` 0 to 48] | virtual_analog |
| `syn_vcf` | `kcutoff` (-2 to 8 octaves above the note), `kres`, `kshape` [, `imodel` 0 low-pass 24 dB, 1 low-pass 12 dB, 2 high-pass] | virtual_analog_vcf |
| `syn_phase` | `kratio` (0.5 to 8), `kindex`, `kskew` [, `imodel`] | phase_distortion |
| `syn_fold` | `kfold`, `kshape`, `kskew` [, `imodel`] | waveshaping |
| `syn_fm` | `kratio` (0.5 to 8), `kindex`, `kfeedback` (-1 to 1) [, `imodel` 0 normal, 1 sub-octave] | fm |
| `syn_sixfm` | `ipatch` (0 to 31), `kbright`, `kdecay` | six_op, with 32 own patches |
| `syn_formant` | `kformant` (Hz), `kinterval` (-24 to 24 semitones), `kshape` [, `imodel`] | grain |
| `syn_additive` | `kcenter`, `kbumps`, `knarrow` [, `imodel` 0 harmonics, 1 organ] | additive |
| `syn_wave` | `kbank` (0 soft, 1 rich), `kx`, `ky` [, `imodel` 0 clean, 1 low resolution] | wavetable |
| `syn_terrain` | `kterrain` (0 to 7), `kradius`, `koffset` [, `imodel`] | wave_terrain |
| `syn_chord` | `ichord` (0 to 10), `kinversion`, `kwave` | chord |
| `syn_strings` | `ichord` (0 to 10), `ktone`, `kwave` | string_machine |
| `syn_chip` | `ichord` (0 to 10), `karp` (0 to 30 notes in one second), `kshape`. With `ichord` 0, `karp` jumps between two octaves | chiptune |
| `syn_vowel` | `kvowel`, `kvoice`, `krobot` | speech, only two of its three models |
| `syn_swarm` | `kdensity`, `kspread`, `klength` [, `imodel` 0 saws, 1 sines] | swarm |
| `syn_noise` | `kclock`, `kmode`, `kres` [, `imodel`] | noise |
| `syn_dust` | `kdensity`, `kspread`, `ktexture` [, `imodel`] | particle |
| `syn_pluck` | `kstiff`, `kbright`, `kdecay` | the string voice of string |
| `syn_bar` | `kstructure`, `kbright`, `kdecay` | the modal voice of modal |
| `syn_kick` | `kdrive`, `ktone`, `kdecay` [, `imodel` 0 analog, 1 synthetic] | the drums of bass_drum |
| `syn_snare` | `ksnap`, `ktone`, `kdecay` [, `imodel` 0 analog, 1 synthetic] | the drums of snare_drum |
| `syn_hat` | `knoise`, `ktone`, `kdecay` [, `imodel` 0 analog, 1 metallic] | the drums of hi_hat |
| `lpgate` | `asig, kdecay` (0.05 to 4 s), `kcolor`: the low-pass gate, which makes a soft, plucked envelope | envelope, low_pass_gate |

The numbers of `ichord` are 0 octave, 1 fifth, 2 sus4, 3 minor, 4 m7, 5 m9, 6 m11, 7 69, 8 maj9, 9 maj7, 10 major. The
opcode gives the original the middle of the range of a chord: `(ichord + 0.5) / 11 / 1.02`. A value at the border could
give the chord beside it.

`syn_kick`, `syn_snare`, `syn_hat`, `syn_pluck`, `syn_bar` and `syn_sixfm` start with the note and have their own
envelope. All others sound all the time, and the voice gives them an envelope.

### Sources, from Elements

They give `aL, aR` and go in "voice". They have the resonator of Elements. A reverb is not in them: use `fx_space`.

| Opcode | Arguments after `kamp, kfreq` |
|---|---|
| `syn_struck` | `kmallet` (0 to 0.4 recorded strikes, 0.4 to 0.7 mallet and plectrum, above that particles), `khard`, `kgeometry`, `kbright`, `kdecay`, `kposition` |
| `syn_blown` | `kreed`, `kgrain`, `kair`, `kgeometry`, `kbright`, `kdecay`, `kposition` |
| `syn_bowed` | `kbow`, `kgeometry`, `kbright`, `kdecay`, `kposition` |

The bow of the original needs up to 2 seconds until the object is loud. `syn_bowed` thus starts the object with a soft
stroke and a little air, and it is loud almost at once.

The envelope of the exciter follows the note: it starts with the note and ends at the release. The code sets the
release with `linsegr`, as for other sounds.

### Resonators, from Rings

They get an audio input and give `aL, aR`. In "voice", they follow the note. In "fx", they are tuned objects that ring
with the full track, for example `res_strings` on a drum loop.

| Opcode | Arguments after `asig, kfreq` | Original |
|---|---|---|
| `res_modal` | `kstructure`, `kbright`, `kdecay`, `kposition` | modal resonator with 64 modes |
| `res_string` | `kstiff`, `kbright`, `kdecay`, `kposition` | one string |
| `res_strings` | `ichord` (0 to 10), `kbright`, `kdecay`, `kposition` | sympathetic strings, only with chords |
| `res_fm` | `kratio`, `kbright`, `kdecay`, `kfeedback` | FM voice that follows the level of the input |

The chord list of Rings is different from the list of Plaits. The opcode uses the numbers of `syn_chord` and gives the
strings the notes from its own table. One number thus has one meaning in all modules.

### Effects, from Clouds, and the reverb

They go only in "fx". They get `aL, aR` and give only the wet signal. The memory for the sound has a length of about one
second in stereo.

| Opcode | Arguments after `aL, aR` | Original |
|---|---|---|
| `fx_grains` | `kposition`, `ksize`, `kpitch` (-24 to 24 semitones), `kdensity` (-1 regular, 0 silent, 1 random), `ktexture`, `kspread`, `kfeedback`, `kfreeze` | granular mode |
| `fx_stretch` | `kposition`, `ksize`, `kpitch`, `kdiffusion`, `ktone` (-1 dark, 0 neutral, 1 thin), `kfeedback`, `kfreeze` | stretch mode |
| `fx_looper` | `kposition`, `ksize`, `kpitch`, `kdiffusion`, `ktone`, `kfeedback`, `kfreeze` | looping delay mode |
| `fx_spectral` | `kposition`, `kwarp` (-1 to 1), `kpitch`, `kblur` (0 clear, 1 smeared), `kquantize` (-1 only the strongest partials, 0 neutral, 1 lifts the weak ones), `kfreeze` | spectral mode |
| `fx_space` | `ktime`, `kdiffusion`, `ktone` | the reverb of Rings |

## Measurements

These numbers come from a test program outside the repository, on this Mac at 48 kHz, with the originals of the
commit below.

| Module | Load of one core for one voice | Memory of one voice |
|---|---|---|
| Plaits, all engines | 0.03 to 0.29 % | 0.1 to 17 KB |
| Elements | 0.27 %, with its reverb | 110 KB |
| Rings, all six models | 0.08 to 0.56 % | 12 KB for one string, 1.3 KB for the modal resonator |
| Clouds | 0.12 to 0.61 % | 193 KB for one effect |
| Reverb | not measured alone | 64 KB |

- The most expensive block of the spectral mode needed 0.2 ms of the 1 ms that it lasts. The present limits for blocks
  thus fit.
- The start of a Plaits engine needs 0.1 to 25 microseconds. The start on the audio thread is thus possible.
- The level of the engines changes by up to 53 dB with their arguments. See [Level](#level).
- Six of the 24 engines gave different samples in a second pass, because all originals share one random generator.
- Elements reads a member of its tube model before it sets a value. With memory that is not zero, the program stopped.
- Plaits calculates its pitch for a rate of 47,872 Hz. At 48,000 Hz, each note is 4.6 cents too high.

## Design

### Source code

- `cmake/Modules.cmake` gets the originals with `FetchContent`, as [Dependencies.cmake](../../cmake/Dependencies.cmake).
  The pins are `pichenettes/eurorack` at `f4cfa7697095a28d292bff758beb51deb49b5a86` and `pichenettes/stmlib` at
  `d18def816c51d1da0c108236928b2bbd25c17481`. The measurements used these two versions. The submodule pin of `eurorack`
  names a different version of `stmlib`, so get `stmlib` separately. GrooveLM does not need the other submodules.
- The library `octet_modules` has only the necessary files: the `dsp` folders of the four modules, their
  `resources.cc`, and `stmlib`. It has the definition `TEST`, which selects the C++ code in place of the code for the
  processor of the hardware. Its warnings are off.
- `cmake/PatchModules.cmake` changes these things, with the same method as `PatchCsound.cmake`:
  1. `stmlib::Random` takes its state from a pointer of the current thread, not from one global variable.
  2. The tables of FM patches and of spoken words are removed.
  3. `Window::Start` of Clouds sets `done_` to false again. The original lost this line in 2023, and the stretch mode
     was silent.
  4. `Interpolate` of `stmlib` does not read the value after the end of a table. The address sanitizer found this read
     at the peak of a grain. The result is the same, because the original multiplied the value by zero.
  5. The table with LPC sounds is zero. See [Data that GrooveLM does not use](#data-that-groovelm-does-not-use).
  6. The path of `syn_terrain` cannot go outside its tables, also after a jump of the pitch.
  7. The echo of `fx_looper` has its correct time from the first note. The original moves slowly to this time.
- [F10](F10-more-modules.md) added the changes 7 to 16 of the script. The start of the script has the complete list. The
  numbers there are different from the numbers on this page.
- The code is under the MIT licence. The licence text and the copyright lines go into `docs/licenses/`, and the README
  names the author. The MIT licence permits the use in a program under the AGPL.

### Opcodes

`backends/csound/src/Modules.cpp` registers the opcodes, as `registerHostOpcodes` in
[Host.cpp](../../backends/csound/src/Host.cpp). `ModuleRunner.h` has the common part:

1. **Memory.** The init function takes one zeroed block with `AuxAlloc` and makes the object in it. The present opcode
   `octstart` releases these blocks before a new note, so a note never sees the state of an old note. The objects have
   no destructor with work, so the error exit of Csound leaves nothing open.
2. **Random numbers.** The init function takes a start value from `Rand31` of the instance, which the opcode `seed`
   sets. Before each call of an original, the runner puts the pointer to the state of this opcode into a thread key.
   After the call, it removes the pointer. Do not use `thread_local`: on macOS, its first use on a thread takes memory
   from the system (H7).
3. **Start.** The soft waves of Plaits start with a pulse that is ten times too loud, and its arguments start at zero.
   Before the first sample, the runner thus renders 384 samples and does not use them. This needs 7 microseconds.
4. **Blocks.** Plaits always gets 12 samples, Elements 16, Rings 24 and Clouds 32, because some smoothing filters of
   the originals count blocks. A ring buffer connects these blocks with the 32 samples of Csound.
5. **Sample rate.** Plaits and Rings run at 48 kHz, Elements and Clouds at 32 kHz. A filter converts to and from the
   rate of the instance. At 48 kHz, Plaits and Rings have no conversion. The note starts at its exact sample
   (`ksmps_offset`), because a source calculates its first blocks in advance. The wet signal of an effect can be up to
   3 ms late, always by the same time.
6. **Pitch.** The runner corrects the 4.6 cents of Plaits.
7. **Numbers.** A NaN or a value outside the range never goes into an original. The guard limits the arguments, and the
   runner tests the audio input.

### Level

`tools/octet_modules_map --levels` renders each source over a grid of its arguments. It writes
[ModuleLevelData.cpp](../../backends/csound/src/ModuleLevelData.cpp), a small table for each module. The runner uses it
with linear interpolation, so that the peak is within 6 dB of `kamp`. A sound that must be quiet, for example a closed
filter, stays quiet: the table raises a level only up to a limit. **Run the tool again after each change of a source.**

`syn_struck`, `syn_blown` and `syn_bowed` smooth their arguments. After a fast change, the loud sound of the old
arguments continues for some time. So the gain of the table falls at once, but it rises with a half time of 80 ms.
Without this, a fast fall of `kair` gave a burst of noise.

`octet_modules_map --facts` writes the facts for [F9](F9-module-instructions.md#facts-before-words).

The effects give a wet signal with about the level of the input. `fx_grains` becomes quieter with a small density, and
it is silent near `kdensity` 0. The level of a resonator depends on its input.

### Guard, table and guide

- [OpcodeTable.h](../../backends/csound/src/OpcodeTable.h): `OpcodeFamily` gets `module`, `resonator` and
  `moduleEffect`. `OpcodeRule` gets the member `sections` with the values both, voice and fx. The guard refuses an
  opcode in the wrong section: `line 3: 'fx_grains' works only in fx`.
- New letters for the ranges: a chord number, an octave from -2 to 8, and semitones from -24 to 24. The other arguments
  use the present letters `A`, `P`, `U` and `S`.
- An `ichord`, `iarp`, `imodel` or `ipatch` that is not a whole number goes to the nearest one.
- "fx" has a limit for each group of modules, because of the memory and the load.
  [F10](F10-more-modules.md#limits-in-the-guard) has the present limits.
- `CsoundBackend` gets an option `modules`, which is on by default. If it is off, the reference text does not have the
  modules. The guard always permits them, so a session always plays. Only `octet_generate --without-modules` uses it,
  for the comparison in F9.

### Chords and the other tracks

`syn_chord`, `syn_strings`, `syn_chip` and `res_strings` play a chord for each note. The list of notes then has only the
root. Two features need the chord:

- **F2:** `Backend` gets `virtual std::string harmonyNote(const TrackCode&) const`. `describeOtherTracks` in
  [GenerationPrompt.cpp](../../core/src/GenerationPrompt.cpp) has no backend today, so it gets the sentences as an
  argument. For a chord number that is a plain
  number, the line of the track gets the sentence `Each note is the root of a minor 9 chord: 0, 3, 10 and 14 semitones.`
  If the code calculates the number, the sentence is `Each note is the root of a chord.` The guard already reads the
  statements, so the function uses its parser.
- **T5:** a change of the scale moves the root, but not the type of the chord. This is a known limit. The instructions
  tell the model to select chords that have only notes of the scale, or to write the notes one by one.

### Data that GrooveLM does not use

| Data | In place of it |
|---|---|
| 96 FM patches from DX7 files | 32 own patches in [SixFmPatches.cpp](../../backends/csound/src/SixFmPatches.cpp). A model wrote them as numbers, and measurements examined their pitch and decay. The owner has not selected them by ear |
| Spoken words from "various TI ROMs" | Nothing. `syn_vowel` has the vowels and the consonants, which the code calculates from small tables |
| Table with LPC sounds, whose origin the source does not tell | Nothing. The build script sets this table to zero, and `syn_vowel` uses only the two other speech models |
| Banks of `syn_wave` with waves of other instruments | `kbank` moves only between the banks that the author calculated. Exception: `syn_chord` with `kwave` above 0.53 and `syn_terrain` with `kterrain` 7 still use some waves of the third bank. The source names these waves after other synthesizers. The owner decided that they stay |

This is a careful choice and not a legal opinion. If the owner wants to use the original data, somebody must examine the
rights first.

## Edge cases

| Case | Behaviour |
|---|---|
| Sample rate of 44.1, 88.2, 96 or 192 kHz | The same pitch, the same envelope times and the same level. Above 16 kHz, Elements and Clouds have no sound, as the originals |
| A note of 1 ms | No error. A drum plays to its end if the code sets `p3` |
| 64 notes at the same time | At most 64 x 110 KB for Elements, which fits in the 64 MB of an instance |
| The instance has no memory | The present way: the instrument stops and shows the reason (Q9) |
| `kfreeze` is on before there was a sound | The effect first records sound until its memory is full: about one second, and 4 seconds for `fx_texture` of [F10](F10-more-modules.md). Then it holds this sound |
| An older GrooveLM opens a session with a module | The track does not load. The message names the opcode. The other tracks play |
| Intel Mac | The code must compile and pass the tests. Samples can differ from the samples of an Apple silicon Mac in the last bits |

## Tests

| File | Tests |
|---|---|
| `tests/csound/modules_test.cpp` | `syn_chord` gives the same samples as a direct call of the original, and `fx_space` the same samples after a constant delay. The other modules have no such comparison |
| | Each pitched source is in tune at 44.1, 48 and 96 kHz. Bars and stiff strings are in tune for each structure. Each `ichord` gives the frequencies of its chord |
| | Each module makes a sound, and a reset gives the same samples as a new load (H2, H3) |
| | The level of each source is between 0.22 and 2.2 times `kamp` for typical settings. Equal plucks have almost the same level. An effect has the level of its input |
| | 40 random sets of extreme arguments for each module: no NaN and no peak above 8. The sanitizer build runs the same test |
| | 16 notes at the same time of each expensive source stay below the limit of the check |
| | A note on a step with its own value is equal to a note with a constant knob, for each argument from 0 to 1 of the modules in "voice" |
| | A fast change of these arguments gives no loud click. `ktexture` of `syn_dust` and `kvowel` of `syn_vowel` have higher limits, because their sound itself jumps. A fast fall of `kair` gives no burst |
| | One test for each fault that a review found: the release of the bow and the breath, the arpeggio, the FM drums, the chord inversion, the gate, the terrain, the time of the looper, and freeze |
| `tests/csound/realtime_test.cpp` | Playback of each module and its first sound do not allocate and do not lock (H7) |
| `tests/csound/code_guard_test.cpp` | A module in the wrong section, a chord number of 11, and one module more than each limit |
| `tests/csound/opcode_guide_test.cpp` | Each new entry compiles |
| `tests/core/generation_prompt_test.cpp` | The sentence of `harmonyNote` for a fixed chord and for a calculated chord |

## Work steps

All steps are built. Each step ended with passing tests.

1. **Examine first.** Build the originals in the repository with the patch for the random numbers. Examine the points of
   [To examine first](#to-examine-first).
2. **First module.** `ModuleRunner`, `syn_chord` and `fx_space`, with all tests. Render the dub chord recipe of F9 and
   let the owner compare it with the file that the owner liked.
3. **All sources of Plaits** except `syn_sixfm`, and `lpgate`.
4. **`octet_modules_map`** with the level tables and the facts for F9. Fix the names of the arguments.
5. **Elements and Rings.**
6. **Clouds.**
7. **`harmonyNote`** for F2.
8. **`syn_sixfm`** with its own patches.
9. Correct architecture.md, status.md, README.md and features.md.

After step 2, F9 can start with a small text. The complete text of F9 needs step 6.

## Not in this version

- Beads and Warps. [F10](F10-more-modules.md) added them later, with four effects of Airwindows and a reverb of
  CloudSeed.
- Braids, Tides, Marbles and the other modules.
- A choice of modules in the interface. The model selects them.
- FM patches that the model writes in the code of a track.

## To examine first

| Question | Answer |
|---|---|
| Does the thread key work without an allocation and without a visible cost on the audio thread? | Yes. There is no allocation, and one random number needs 1 ns |
| Do the originals build for x86_64? | Yes, all files. No test ran on an Intel Mac |
| Which modules use `static` data that changes? | None. The patch removed the random state, and the other data are tables |
| Does the conversion from 32 kHz need more than 0.1 % for each voice of Elements? | Not measured alone. The tests of the load pass with all modules |
