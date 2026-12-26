# F10: More sound modules

The [common rules](README.md) apply. This brief is for a coding agent. It adds 12 opcodes to the modules of
[F8](F8-sound-modules.md). [F10: The text for the model](F10-model-text.md) has the finished text for
[F9](F9-module-instructions.md).

## Goal

The model can use the sounds that the owner heard in the test of 2026-12-26: grains, tape echo, wave folder, frequency
shifter, ring modulator, vocoder, tape, mixer drive and three long reverbs. The owner said that they sound very good.

**State:** all opcodes, their tests and the text for the model are built. The owner must accept the
[renders](#the-renders). The numbers on this page are measured. This small test program shows how to call each original:
`quality/results/dsp-candidates/test-program/main.cpp`.

## Decisions

| Decision | Source |
|---|---|
| Add the sounds of the test | owner |
| `fx_plate` uses the preset "Dark Plate" without a change. In the listening test, it got 4 of 5 points, and a longer setting without the low cut got 2 | owner |
| One opcode for each musical task, with seconds and Hz. The numbers of the originals stay inside | spec |
| No opcode for Dubly3. `ToTape8` contains the same stage. `fx_tape` with `kwobble` 0 replaces it | spec |
| All present opcodes stay. Old sounds need them | spec |
| The limit of the reference text goes from 56,000 to 62,500 bytes. The text now has 61,699 | spec |
| No name of an original in any text for the model that writes a sound (G2). Only the request for an explanation has these names ([F12](F12-explain.md)) | F9, F12 |

## Sources

| Code | Version | Licence | How |
|---|---|---|---|
| `beads`, `warps` | In the present `eurorack` pin | MIT | Add `dsp/*.cc` and `resources.cc` to [Modules.cmake](../../cmake/Modules.cmake) |
| [CloudSeedCore](https://github.com/GhostNoteAudio/CloudSeedCore) | `deb21ded9eb7dad9b3ff94ce1ba96a963716594e` | MIT, Ghost Note Engineering | `FetchContent` |
| [airwindows](https://github.com/airwindows/airwindows): `ToTape8`, `Mackity`, `Galactic`, `Verbity2` | `2b01569fde968f0ff7cd6c8caa0cbb5bea7eff89` | MIT, Chris Johnson | Copy `<Name>.h`, `<Name>.cpp` and `<Name>Proc.cpp` from `plugins/LinuxVST/src/<Name>/` to `third_party/airwindows/`. The repository is too large for `FetchContent` |

Add the licences to [modules.txt](../licenses/modules.txt) and to the README. Put each change of an original into
[PatchModules.cmake](../../cmake/PatchModules.cmake).

## Opcodes

All opcodes have two outputs. The effects work only in `fx`. The arguments of the originals are in *italics*. "Start" is
the setting that the owner heard.

| Opcode and arguments | Original and mapping | Start |
|---|---|---|
| `syn_grains kamp, kfreq, krate, ksize, kwave, kspread, ibank` (voice) | `beads::Synth`. *pitch* = semitones above 130.81 Hz. *feedback* selects the bank. Use only the banks 0 to 5 and 8 to 11: the waves of 6 and 7 have the open question of rights of F8. *mix* 1, *reverb* 0, *shape* 0.65 | rate 4.1, size 0.59, wave 0.15, spread 0.25, bank 3 |
| `fx_texture aL, aR, krate, ksize, kposition, kspread, kpitch, kfeedback, kreverb, kfreeze` | `beads::Processor`, medium 3. *position* = seconds / 3.989. *shape* 0.6, *dry_wet* 1 | 2.9, 0.27, 0.46, 0.35, 0, 0, 0.45, 0 |
| `fx_echo aL, aR, ktime, kfeedback, kreverb, itape` | The same class in delay mode: *size* 1, *time* 0, *shape* 0. `itape` 1 is medium 0, and 0 is medium 3 | 0.75 beat, 0.6, 0.45, 1 |
| `fx_fold aL, aR, kfold, kdrive` | `warps::Modulator`, *algorithm* 0.125, *carrier_shape* 0. The same signal goes to both inputs. *parameter* = `kfold` | 0.2 to 0.8 slowly, 0.6 |
| `fx_ring aL, aR, kfreq, kcolor, kdrive` | *algorithm* 0.27, *carrier_shape* 2. *note* = 69 + 12 log2(f / 440). *parameter* = `kcolor` | 165 Hz, 0.55, 0.7 |
| `fx_vocoder aModL, aModR, aCarL, aCarR, kformant, krelease, kdrive` | *algorithm* = 0.75 + 0.25 `krelease`, *carrier_shape* 0. Carrier = `l`, modulator = `r`. `krelease` stops at 0.92 inside, because the original then holds its levels for ever | 0.5, 0.44, 0.8 |
| `fx_shift aL, aR, kleft, kright, kfeedback` | Easter egg mode, *carrier_shape* 1, *parameter* 1, *drive 1* = 1 (only wet), *drive 0* = feedback | 2, -2, 0.45 |
| `fx_tape aL, aR, kdrive, kwobble, kbass` | `ToTape8`: A = 0.5 + 0.5 `kdrive`, D = `kwobble`, G = `kbass`, E 0.4, all others 0.5 | 0.4, 0.6, 0.6 |
| `fx_drive aL, aR, kdrive` | `Mackity`: A = 0.1 + 0.4 `kdrive`, B 1 | 0.25 |
| `fx_drift aL, aR, ktime, ktone, kdetune` | `Galactic`: A = 2 (1 - exp(-2.36 / `ktime`)), B = 0.15 + 0.85 `ktone` (at B 0 it is silent), C = `kdetune`, D 1, E 1 | 11, 0.35, 0.4 |
| `fx_hall aL, aR, ktime, ktone` | `Verbity2`: A 0.6, B from `ktime`, C = 1 - `ktone`, D 1. Interpolate B in this table of measured seconds: 0 is 0.3, 0.1 is 0.6, 0.2 is 1, 0.3 is 1.7, 0.4 is 2.8, 0.5 is 4.9, 0.6 is 9.2, 0.7 is 20. The input is 8 times quieter or more: with a loud tone, the original grows without limit | 7, 0.55 |
| `fx_plate aL, aR, ktime, ktone` | CloudSeed, preset "Dark Plate" without a change, only with *DryOut* 0. So *LowCutEnabled* is 1, *LateOut* 0.6614 and *LateLineSize* 0.4694. Interpolate *LateLineDecay* in the table below. *EqCutoff* = 0.25 + 0.75 `ktone`. At `ktone` 1, *EqLowpassEnabled* is 0, as in the preset | 10, 1 |

Formulas for the first three opcodes (measured, correct to 8 ms and to 10 percent for a regular rate):

- Grains at random times: *density* = 1 + log2(rate / 65.4) / 16. Useful range: 0.4 to 50 grains each second.
- Length of a grain: *size* = 1/3 + (1 - log2(4 / seconds) / 9.225) / 1.5. Range: 0.01 to 3 s. *size* must stay below
  0.98, or the module changes to the delay mode.
- Echo without a clock: *density* = 0.5 - log2(maximum / seconds) / 18. The maximum is 16 s for medium 0 and 4 s for
  medium 3. Permit 0.02 to 3.8 s.

Decay of `fx_plate`, measured with these settings as the time for a fall of 60 dB, from a fall of 30 dB. Interpolate
between the values:

| *LateLineDecay* from 0 to 1 | 0.088 | 0.238 | 0.336 | 0.409 | 0.508 | 0.567 | 0.635 | 0.709 | 0.767 | 0.841 |
|---|---|---|---|---|---|---|---|---|---|---|
| `ktime` in seconds | 1.0 | 1.4 | 2.3 | 3.4 | 5.4 | 7 | 10 | 15.4 | 21.5 | 31 |

Frequency shift: with x = 2 |pot - 0.5|, the shift is 62.5 x³ Hz up to x = 0.4, and then 4 · 2^(15 (x - 0.4)) Hz.

## Traps

1. **Sample rates.** `ModuleRates` has only 48 and 32 kHz. Warps needs 96 kHz with blocks of 60 samples: add that rate.
   Remove `#define ENABLE_HARDWARE_24K` from `beads/dsp/processor.h`. The tape then runs at 48 kHz, and its spectrum
   changes by less than 0.5 dB below 4 kHz. The four Airwindows effects use `kInstrumentRate`.
   The filter for the sample rate lifts the peak of a loud noise by up to 40 percent. So the last limit is after this
   filter.
2. **Start of the echo.** Beads needs 1.5 s to change to the delay mode. Set `delay_mode_transition_` to its end in
   `start()`. Do not calculate 1.5 s of silence on the audio thread.
3. **Random numbers (H3).** Airwindows and CloudSeed call `rand()` in their constructors. Use `octet_random_state()`.
4. **Allocation (H7).** `UpdateLines()` of CloudSeed makes a `std::vector` for each change of the decay. Calculate the
   seeds one time and keep them in arrays.
5. **Memory.** CloudSeed needs 65.6 MB, and the limit of a track is 64 MB. It always runs at 48 kHz with one
   room size, so shorter buffers give the same samples: 7,168 for the delay lines, 1,600 for the all-pass filters and 1
   for the taps that the preset does not use. It then needs 2.7 MB. The buffers have no check: *LateLineSize* 1 writes
   out of range. So the size is fixed. Measure `reset()`, because it clears this memory.
6. **Fixed block for CloudSeed.** Its sound changes with the block size. Use 128 samples.
7. **Build of the originals.** Airwindows needs a small `audioeffectx.h` with `getSampleRate()`, and a different name for
   each `createEffectInstance`. CloudSeed needs `BUFFER_SIZE`, `MAX_STR_SIZE` and a replacement for `strcpy_s`.
8. **Silence.** The folder gives a constant 0.005 without input: remove the DC. It also lifts quiet sounds: an input of
   0.03 has the output 0.49. An internal carrier of the folder never stops, so do not use it. An echo with a feedback of
   exactly 1 also never stops, so `kfeedback` stops at 0.93 inside. A frozen memory that is empty stays silent for ever,
   so `fx_texture` freezes only after 4 s of sound.
9. **Level.** Drive, tape, folder and ring must be about as loud as their input for all arguments. If not, a drive knob
   is only a volume knob. Without a correction, `Mackity` is 10 to 18 dB louder. `Galactic` is very quiet. In an
   `fx_hall` of 0.3 s or of 4 s and more, a held chord got 5 dB louder than its input, but drums got quieter. So these
   halls have a quieter input. A held chord of four tones then has 1 to 4 dB more, and drums have 2 to 9 dB less.
10. **Clicks.** Smooth each `k` argument with 10 ms, as `fx_space` does. The room size of `Verbity2` makes noise when it
    moves, so it is fixed. These arguments are different, because 10 ms gives a click or has no use:
    - `kwobble` of `fx_tape` has 100 ms. It is a delay that moves, so a fast change bends the pitch.
    - `ktime` of `fx_plate` has 50 ms. A fast change of the feedback gives a click.
    - `ktime` of `fx_echo` also moves by one second in each second at most. The pitch then bends by one octave at most.
    - The first five arguments of `fx_texture` have none. A grain takes them at its start and keeps them.

## Limits in the guard

- `fx_plate`: one. All reverbs together (`fx_space`, `fx_drift`, `fx_hall`, `fx_plate`): three.
- `fx_fold`, `fx_ring`, `fx_shift` and `fx_vocoder` together: two.
- `fx_texture` and `fx_echo` count with `fx_grains`, `fx_stretch`, `fx_looper` and `fx_spectral`: three together.
- A plain `ktime` must be from 4 to 30 s for `fx_drift`, from 0.3 to 20 s for `fx_hall` and from 1 to 30 s for
  `fx_plate`.

Load on one core of the test computer at 48 kHz, stereo: `fx_texture` 0.3 to 1.4 percent, `fx_echo` 0.6 to 1.0,
`syn_grains` 0.2 to 0.3 for each note (0.8 for the densest cloud), the Warps group 0.9 to 1.6, Airwindows 0.2 to 0.3,
`fx_plate` 1.6 to 1.8.

## The renders

`octet_render` played each opcode with its start values and with the chord or the drums of the listening test. This
table compares the renders with the files that the owner heard, after a level match. The bands go from 88 Hz to 11 kHz.

| Opcode | Render minus file, bands of one octave | Typical difference of the level in 20 ms | Note |
|---|---|---|---|
| `fx_texture` | -1.7 to +0.2 dB | random | |
| `fx_texture`, one octave higher | -3.2 to +1.3 dB | random | feedback 0.6, reverb 0.6 |
| `fx_echo` | -2.3 to +0.7 dB | 1.9 dB | |
| `syn_grains` | -3.8 to +1.7 dB | 1.5 dB | |
| `fx_fold` | -1.2 to +1.6 dB | 5.5 dB | only the wet sound |
| `fx_shift` | -2.1 to +4.5 dB | 2.3 dB | with 2.05 Hz: -2.2 to +1.5 dB and 0.9 dB |
| `fx_ring` | -0.3 to +1.1 dB | 0.5 dB | only the wet sound |
| `fx_vocoder` | -3.6 to +5.3 dB | 5.1 dB | a different second sound |
| `fx_drive` | -0.6 to -0.0 dB | 0.2 dB | only the wet sound |
| `fx_tape` | +0.5 to +0.9 dB | 0.4 dB | input 2.5 times louder. Without this: -1.6 to -0.5 dB and 0.8 dB |
| `fx_drift` | -0.8 to +0.2 dB | 1.8 dB | |
| `fx_hall` | -5.3 to +0.2 dB | 1.8 dB | with `ktime` 7: -5.5 to +0.1 dB and 1.1 dB |
| `fx_plate` | -0.7 to +0.2 dB | 1.3 dB | |

- The settings come from `quality/results/dsp-candidates/test-program/drive.py`. Two things are fitted to the
  files, so they prove nothing: the balance of dry and wet for the effects that are not "only the wet sound", and the
  input level of `fx_tape`. The level of the original input is not known.
- `fx_hall` was tested with 13 s, the first start value of this page. It is longer than the file, because the loud input
  of the test made the original shorter. The start value is now 7.
- `fx_shift` has moving notches. The file has a shift of 2.05 Hz, and 2 Hz puts them at different places.
- `fx_fold` follows the level of its input. The original keeps the ends of the chords loud.
- `fx_vocoder` has a different string chord, because the chord of the test is not in the repository.
- `syn_grains` has no reverb in its render. The file has the reverb of Beads.
- `fx_texture` and `syn_grains` have random grains, so only the spectrum and the level can be equal.
- These sounds of the test have no opcode: grains with the tape quality, regular grains, Dubly3 and the long plate.

## Work steps

All steps are built, but step 6 also needs the owner.

1. Read F8, F9 and [CloudModules.cpp](../../backends/csound/src/CloudModules.cpp), which is the pattern for the effects.
2. Add the sources, the patches and the licences.
3. Add the rate of 96 kHz. Then add the opcodes in this order: Beads, Airwindows, Warps, CloudSeed. Register each opcode
   in `Modules.cpp`, `OpcodeTable.cpp` and `CodeGuard.cpp`, and test it before the next one.
4. Extend `octet_modules_map --facts` with `syn_grains`. This source has almost the same peak for all arguments, so it
   has no level map, and the level data did not change.
5. Add the [text for the model](F10-model-text.md). Correct each number that a measurement does not confirm.
6. Render each opcode with its start values. Give the files to the owner for a comparison with
   `quality/results/dsp-candidates/listen.html`. The WAV files of this page are only on the computer of the owner.
7. Update [status.md](../status.md), [architecture.md](../architecture.md), [features.md](../features.md), the size table
   of [F7](F7-knob-pages.md#the-size-of-a-request) and the list "Not in this version" of F8.

## Tests

Extend the present tests for modules in `tests/csound`. For each new opcode:

- The level is correct, and no output is NaN or above 1 with the arguments at both ends, or with a loud noise at 44.1,
  88.2 and 192 kHz.
- `reset()` gives the same samples as a new load (H2). Two tracks do not change each other (H3).
- Playback does not allocate and does not lock (H7).
- A fast change of each argument gives no click.
- The sound works at 44.1, 48 and 96 kHz. The memory of a track with `fx_plate` stays below 64 MB at 48 kHz.
- The guard rejects one module more than the limit, and a module in the wrong section.

For single opcodes: the echo is correct to 10 ms at 0.1, 0.369 and 1.5 s, and it ends with `kfeedback` 1. `fx_shift`
moves 1000 Hz by the given Hz. `fx_ring` moves it by two times `kfreq`. `fx_texture` holds a sound at each `kposition`.
`syn_grains` is in tune at 32.7, 130.8 and 2093 Hz. The decay times are correct to 25 percent.

For the text: `opcode_guide_test.cpp` expects 47 modules, 62,500 bytes at most, and none of the names "Beads", "Warps",
"Airwindows", "ToTape", "Mackity", "Galactic", "Verbity", "CloudSeed" or "Ghost Note".

The feature is ready when all tests pass, also with the sanitizers, and the owner accepts the renders.
