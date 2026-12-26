# F10: More sound modules

The [common rules](README.md) apply. This brief is for a coding agent. It adds 12 opcodes to the modules of
[F8](F8-sound-modules.md). [F10: The text for the model](F10-model-text.md) has the finished text for
[F9](F9-module-instructions.md).

## Goal

The model can use the sounds that the owner heard in the test of 2026-12-26: grains, tape echo, wave folder, frequency
shifter, ring modulator, vocoder, tape, mixer drive and three long reverbs. The owner said that they sound very good.

**State:** nothing is built. The numbers on this page are measured with a small test program. It shows how to call each
original: `quality/results/dsp-candidates/test-program/main.cpp`.

## Decisions

| Decision | Source |
|---|---|
| Add the sounds of the test | owner |
| `fx_plate` uses the preset "Dark Plate" without a change. In the listening test, it got 4 of 5 points, and a longer setting without the low cut got 2 | owner |
| One opcode for each musical task, with seconds and Hz. The numbers of the originals stay inside | spec |
| No opcode for Dubly3. `ToTape8` contains the same stage. `fx_tape` with `kwobble` 0 replaces it | spec |
| All present opcodes stay. Old sounds need them | spec |
| The limit of the reference text goes from 56,000 to 62,500 bytes. Today, 29 bytes are free | spec |
| No name of an original in any text for the model (G2) | F9 |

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
| `fx_texture aL, aR, krate, ksize, kposition, kspread, kpitch, kfeedback, kreverb, kfreeze` | `beads::Processor`, medium 3. *position* = seconds / 3.876. *shape* 0.6, *dry_wet* 1 | 2.9, 0.27, 0.46, 0.35, 0, 0, 0.45, 0 |
| `fx_echo aL, aR, ktime, kfeedback, kreverb, itape` | The same class in delay mode: *size* 1, *time* 0, *shape* 0. `itape` 1 is medium 0, and 0 is medium 3 | 0.75 beat, 0.6, 0.45, 1 |
| `fx_fold aL, aR, kfold, kdrive` | `warps::Modulator`, *algorithm* 0.125, *carrier_shape* 0. The same signal goes to both inputs. *parameter* = `kfold` | 0.2 to 0.8 slowly, 0.6 |
| `fx_ring aL, aR, kfreq, kcolor, kdrive` | *algorithm* 0.27, *carrier_shape* 2. *note* = 69 + 12 log2(f / 440). *parameter* = `kcolor` | 165 Hz, 0.55, 0.7 |
| `fx_vocoder aModL, aModR, aCarL, aCarR, kformant, krelease, kdrive` | *algorithm* = 0.75 + 0.25 `krelease`, *carrier_shape* 0. Carrier = `l`, modulator = `r` | 0.5, 0.44, 0.8 |
| `fx_shift aL, aR, kleft, kright, kfeedback` | Easter egg mode, *carrier_shape* 1, *parameter* 1, *drive 1* = 1 (only wet), *drive 0* = feedback | 2, -2, 0.45 |
| `fx_tape aL, aR, kdrive, kwobble, kbass` | `ToTape8`: A = 0.5 + 0.5 `kdrive`, D = `kwobble`, G = `kbass`, E 0.4, all others 0.5 | 0.4, 0.6, 0.6 |
| `fx_drive aL, aR, kdrive` | `Mackity`: A = 0.1 + 0.4 `kdrive`, B 1 | 0.25 |
| `fx_drift aL, aR, ktime, ktone, kdetune` | `Galactic`: A = min(1, 3.9 / `ktime`), B = 0.15 + 0.85 `ktone` (at B 0 it is silent), C = `kdetune`, D 1, E 1 | 11, 0.35, 0.4 |
| `fx_hall aL, aR, ktime, ktone` | `Verbity2`: A 0.6, B from `ktime`, C = 1 - `ktone`, D 1. Interpolate B in this table of measured seconds: 0 is 0.3, 0.1 is 0.6, 0.2 is 1, 0.3 is 1.7, 0.4 is 2.8, 0.5 is 4.9, 0.6 is 9.2, 0.7 is 20 | 13, 0.55 |
| `fx_plate aL, aR, ktime, ktone` | CloudSeed, preset "Dark Plate" without a change, only with *DryOut* 0. So *LowCutEnabled* is 1, *LateOut* 0.6614 and *LateLineSize* 0.4694. Interpolate *LateLineDecay* in the table below. *EqCutoff* = 0.25 + 0.75 `ktone`, with *EqLowpassEnabled* 1 | 10, 1 |

Formulas for the first three opcodes (measured, correct to 8 ms and to 10 percent for a regular rate):

- Grains at random times: *density* = 1 + log2(rate / 65.4) / 16. Useful range: 0.4 to 50 grains each second.
- Length of a grain: *size* = 1/3 + (1 - log2(4 / seconds) / 9.225) / 1.5. Range: 0.01 to 3 s. *size* must stay below
  0.98, or the module changes to the delay mode.
- Echo without a clock: *density* = 0.5 - log2(maximum / seconds) / 18. The maximum is 15.52 s for medium 0 and 3.876 s
  for medium 3. Permit 0.02 to 3.8 s.

Decay of `fx_plate`, measured with these settings. Interpolate between the values:

| *LateLineDecay* in seconds | 0.3 | 0.6 | 1 | 2 | 3 | 4.8 | 8 | 12 | 20 |
|---|---|---|---|---|---|---|---|---|---|
| `ktime` in seconds | 1.0 | 1.6 | 2.6 | 4.8 | 6.8 | 10.1 | 15.5 | 22 | 34.6 |

Frequency shift: with x = 2 |pot - 0.5|, the shift is 62.5 x³ Hz up to x = 0.4, and then 4 · 2^(15 (x - 0.4)) Hz.

## Traps

1. **Sample rates.** `ModuleRates` has only 48 and 32 kHz. Warps needs 96 kHz with blocks of 60 samples: add that rate.
   Remove `#define ENABLE_HARDWARE_24K` from `beads/dsp/processor.h`. The tape then runs at 48 kHz, and its spectrum
   changes by less than 0.5 dB below 4 kHz. The four Airwindows effects use `kInstrumentRate`.
2. **Start of the echo.** Beads needs 1.5 s to change to the delay mode. Set `delay_mode_transition_` to its end in
   `start()`. Do not calculate 1.5 s of silence on the audio thread.
3. **Random numbers (H3).** Airwindows and CloudSeed call `rand()` in their constructors. Use `octet_random_state()`.
4. **Allocation (H7).** `UpdateLines()` of CloudSeed makes a `std::vector` for each change of the decay. Calculate the
   seeds one time and keep them in arrays.
5. **Memory.** CloudSeed needs 65.6 MB, and the limit of a track is 64 MB. With `DelayBufferSize` 56,000 in
   `ModulatedDelay` and `MultitapDelay` and 5,200 in `ModulatedAllpass`, it needs 12.7 MB at 48 kHz, and all samples
   are the same. The buffers have no check: *LateLineSize* 1 writes out of range and gives a peak of 2,510. So the size
   is fixed. Measure `reset()`, because it clears this memory.
6. **Fixed block for CloudSeed.** Its sound changes with the block size. Use 128 samples.
7. **Build of the originals.** Airwindows needs a small `audioeffectx.h` with `getSampleRate()`, and a different name for
   each `createEffectInstance`. CloudSeed needs `BUFFER_SIZE`, `MAX_STR_SIZE` and a replacement for `strcpy_s`.
8. **Silence.** The folder gives a constant 0.005 without input: remove the DC. It also lifts quiet sounds: an input of
   0.03 has the output 0.49. An internal carrier of the folder never stops, so do not use it.
9. **Level.** Drive, tape, folder and ring must be about as loud as their input for all arguments. If not, a drive knob
   is only a volume knob. Without a correction, `Mackity` is 10 to 18 dB louder. `Galactic` is very quiet.
10. **Clicks.** Smooth each `k` argument with 10 ms, as `fx_space` does. The room size of `Verbity2` makes noise when it
    moves, so it is fixed.

## Limits in the guard

- `fx_plate`: one. All reverbs together (`fx_space`, `fx_drift`, `fx_hall`, `fx_plate`): three.
- `fx_fold`, `fx_ring`, `fx_shift` and `fx_vocoder` together: two.
- `fx_texture` and `fx_echo` count with `fx_grains`, `fx_stretch`, `fx_looper` and `fx_spectral`: three together.

Load on one core of the test computer, stereo: grains and echo 0.2 to 0.45 percent, `syn_grains` 0.15 for each note, the
Warps group 0.8 to 1.5, Airwindows 0.14 to 0.37, `fx_plate` 1.8.

## Work steps

1. Start from the present `main`. Read F8, F9 and [CloudModules.cpp](../../backends/csound/src/CloudModules.cpp), which is
   the pattern for the effects.
2. Add the sources, the patches and the licences.
3. Add the rate of 96 kHz. Then add the opcodes in this order: Beads, Airwindows, Warps, CloudSeed. Register each opcode
   in `Modules.cpp`, `OpcodeTable.cpp` and `CodeGuard.cpp`, and test it before the next one.
4. Extend `octet_modules_map` and make the level data again.
5. Add the [text for the model](F10-model-text.md). Correct each number that a measurement does not confirm.
6. Render each opcode with its start values. Give the files to the owner for a comparison with
   `quality/results/dsp-candidates/listen.html`. The WAV files of this page are only on the computer of the owner.
7. Update [status.md](../status.md), [architecture.md](../architecture.md), [features.md](../features.md), the size table
   of [F7](F7-knob-pages.md#the-size-of-a-request) and the list "Not in this version" of F8.

## Tests

Extend the present tests for modules in `tests/csound`. For each new opcode:

- The level is correct, and no output is NaN or above 1 with the arguments at both ends.
- `reset()` gives the same samples as a new load (H2). Two tracks do not change each other (H3).
- Playback does not allocate and does not lock (H7).
- A fast change of each argument gives no click.
- The sound works at 44.1, 48 and 96 kHz. The memory of a track with `fx_plate` stays below 64 MB at 48 kHz.
- The guard rejects one module more than the limit, and a module in the wrong section.

For single opcodes: the echo is correct to 10 ms at 0.1, 0.369 and 1.5 s. `fx_shift` moves 1000 Hz by the given Hz.
`syn_grains` is in tune at 32.7, 130.8 and 2093 Hz. The decay times are correct to 25 percent.

For the text: `opcode_guide_test.cpp` expects 47 modules, 62,500 bytes at most, and none of the names "Beads", "Warps",
"Airwindows", "ToTape", "Mackity", "Galactic", "Verbity", "CloudSeed" or "Ghost Note".

The feature is ready when all tests pass, also with the sanitizers, and the owner accepts the renders.
