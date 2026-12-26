# F10: The text for the model

This page has the text for the new opcodes of [F10](F10-more-modules.md). It is in the files that each section names.
[Corrections](#corrections) tells what the measurements changed. The rules of [F9](F9-module-instructions.md#the-text)
apply: 500 bytes at most for each entry, no name of an original, and each number comes from a measurement.

## 1. Entries

For [OpcodeGuide.cpp](../../backends/csound/src/OpcodeGuide.cpp). The text after the colon is the `note`.

```text
- syn_grains (kamp, kfreq, krate, ksize, kwave, kspread, ibank) -> aL, aR: a cloud of tiny tones at kfreq: airy pad, glass choir, swarm. krate 1 to 40 grains each second: 4 is sparse, 12 full. ksize is their length in s, 0.05 to 1.5. If krate * ksize is below 1, you hear single drops. kwave 0 to 1 moves through 16 waves: move it slowly. kspread 0.25 mixes near waves. ibank 0 harmonics 1 to 16, 1 stacked triangles, 2 organ, 3 soft, 4 nasal, 5 vowels, 6 to 9 soft to bright FM. Use a slow attack
- fx_texture (aL, aR, krate, ksize, kposition, kspread, kpitch, kfeedback, kreverb, kfreeze) -> aL, aR: clear grains from the last 4 seconds: scattered chords, broken drums, shimmer. krate 0.5 to 40 grains each second. ksize in s: 0.05 dust, 0.3 pieces, 0.6 or more smooth. kposition 0 to 3.8 s ago. kspread 0 to 1 scatters it: 0.35 is good. kpitch -24 to 24 semitones, 12 is shimmer, -12 heavy. Do not use kfeedback with kspread 0. kreverb 0.45 joins the grains. kfreeze 1 holds the memory
- fx_echo (aL, aR, ktime, kfeedback, kreverb, itape) -> aL, aR: a warm echo in one line, for dub and ambient. ktime in s, 0.02 to 3.8: 0.75 * kBeat is the dub echo. kfeedback 0.6 is long, 0.9 almost endless. itape 1 is dark tape that wobbles, 0 is clean. Do not write a delay line if this echo is enough
- fx_fold (aL, aR, kfold, kdrive) -> aL, aR: a wave folder: bright, moving overtones for a simple tone, bass or chord. Move kfold slowly from 0.2 to 0.8. kdrive 0.6. It lifts quiet tails and noise, so give it a clean sound
- fx_ring (aL, aR, kfreq, kcolor, kdrive) -> aL, aR: adds copies of each partial, 2 * kfreq higher and lower, and keeps a part of the sound: metal drums, robot, broken bells. Drums 100 to 400 Hz. For a melody it is out of tune: mix only 0.2 to 0.4 of it. kcolor 0 to 1 is harder. kdrive 0.7
- fx_vocoder (aModL, aModR, aCarL, aCarR, kformant, krelease, kdrive) -> aL, aR: the rhythm and the vowels of the first pair shape the second pair: talking or pulsing chords. The first pair needs a wide spectrum that changes: drums, or noise with a gate. The second pair needs a bright, held sound: saw or strings, not a sine. If one pair is silent, the output is silent. kformant 0.5 is neutral, krelease 0.2 is clear, 0.9 smears. kdrive 0.8
- fx_shift (aL, aR, kleft, kright, kfeedback) -> aL, aR: moves all partials by some Hz, a value for each side, -2000 to 2000. 0.2 to 4 with opposite signs is a wide, endless phaser for chords and pads. 20 to 300 is metal and out of tune: only for drums and noise. kfeedback 0.45. Mix 0.6 of it with 0.4 of the dry sound
- fx_tape (aL, aR, kdrive, kwobble, kbass) -> aL, aR: a tape machine: rounds hits, joins the layers, warm and dusty. kdrive 0.4 is warm, 1 is saturated. kwobble 0 stable, 0.6 old, 0.9 seasick. kbass 0.6 adds weight. It delays the sound a little, so do not mix it with the dry sound
- fx_drive (aL, aR, kdrive) -> aL, aR: an overdriven mixer: punch and grit for drums, bass and techno. kdrive 0.1 warm, 0.25 clear grit, 0.6 or more crushed. A quiet sound stays clean: give it a peak of 0.4 or more. For drums it is better than tanh
- fx_drift (aL, aR, ktime, ktone, kdetune) -> aL, aR: a huge reverb that moves in pitch: ambient, drone, slow pads. ktime in s, 4 to 30. ktone 0 is only a rumble, 0.35 dark, 1 bright. kdetune 0.4 is gentle, 0.8 is seasick. It hides fast notes and drums. Mix 0.3 to 0.5
- fx_hall (aL, aR, ktime, ktone) -> aL, aR: a dense hall for drums, stabs and strikes. ktime in s, 0.3 to 20: 1 to 2 for drums, 4 to 8 for chords. ktone 0 dark, 1 bright. Mix 0.2 to 0.4
- fx_plate (aL, aR, ktime, ktone) -> aL, aR: the finest reverb, smooth and wide, for chords, piano, bells and voices. It takes almost no lows, so a kick or a bass stays dry and clear. ktime in s, 1 to 30: 6 is long, 18 is a cathedral. ktone 1 open, 0.4 soft, 0 dark. Mix 0.2 to 0.4. Use it one time at most: it needs 2 percent of a core
```

`ibank` has the numbers 0 to 9 without a hole: the opcode changes 6 to 9 into the banks 8 to 11 of the original.

## 2. The choice

For `kSoundSource` in [ReferenceText.cpp](../../backends/csound/src/ReferenceText.cpp). Replace the line "Cloud, shimmer,
frozen or ambient texture" with these lines:

```text
- Airy pad, glass choir, moving cloud: syn_grains. Scattered, broken or shimmering texture from a sound: fx_texture. Smear: fx_spectral
- Echo: fx_echo. Dub: fx_echo with itape 1, then fx_hall
- Room: fx_hall for drums and stabs, fx_plate for chords and melodies, fx_drift for ambient, fx_space for a light room
- Dusty, lo-fi, old, warm: fx_tape at the end of fx. Techno grit, punch: fx_drive
- Slow, wide movement: fx_shift. Talking or pulsing chord: fx_vocoder. Bright, moving overtones: fx_fold. Metal, robot: fx_ring
```

In the first line of the choice, "then an echo and fx_space" becomes "then fx_echo and fx_hall". The example "Dub techno
chord" keeps its own echo, because `fx_echo` cannot change the sides. The title of the example says this.

In "RULES FOR THE MODULES", replace the rule "The effect modules and the resonators give only the wet signal" with these
two rules:

```text
- fx_drive, fx_tape, fx_fold, fx_ring and fx_vocoder replace the sound. All other effect modules and the resonators give only the wet signal: add the dry signal. Their level is about the level of the input.
- Order in fx: fx_fold or fx_drive, then fx_shift or fx_texture, then fx_echo, then one reverb, then fx_tape. Use two or three of them, not all. One reverb is enough: with a high kreverb you need no other.
```

In the first rule, "One or two sources and one or two effects are enough" becomes "One or two sources are enough". The
load of an effect becomes 0.1 to 2 percent, and the rule also gives the load of a dense `syn_grains`. The last rule says
that a constant `kfreeze` holds the first 4 seconds in `fx_texture`.

## 3. Changed rules

For `kSoundRules` in the same file. Change only the text with the modules. The text without them stays.

Add to the paragraph "DRIVE":

```text
For drums and bass fx_drive is better, and for a whole track fx_tape.
```

Replace the first sentence of "GRANULAR TEXTURES":

```text
GRANULAR TEXTURES: use syn_grains, or write a sound in voice and send it into fx_texture, fx_stretch or fx_spectral.
```

## 4. Examples

For [Recipes.cpp](../../backends/csound/src/Recipes.cpp), with `moduleTechnique`. "Grain pad" replaces "Cloud pad".

**Grain pad: syn_grains with a slow wave, scattered again by fx_texture one octave higher, then fx_plate.**
Notes: `{0.0, 3.8, 57, 0.8}, {0.0, 3.8, 64, 0.6}, {4.0, 3.8, 53, 0.7}, {4.0, 3.8, 60, 0.6}`

```text
voice:
aenv linsegr 0, 0.8, 1, 1.5, 0
kmove lfo 0.12, 0.09
aL, aR syn_grains 0.3 * iVel, iFreq, 12, 0.5, 0.3 + kmove, 0.25, 3
aL = aL * aenv
aR = aR * aenv
fx:
aGL, aGR fx_texture aL, aR, 6, 0.5, 0.5, 0.35, 12, 0.3, 0.3, 0
aSL, aSR fx_plate aL * 0.5 + aGL * 0.4, aR * 0.5 + aGR * 0.4, 10, 0.8
aL = aL * 0.7 + aGL * 0.35 + aSL * 0.4
aR = aR * 0.7 + aGR * 0.35 + aSR * 0.4
```

**Dusty dub stab: syn_chord with a short envelope, a tape echo of three sixteenths, fx_hall, and fx_tape at the end.**
Notes: `{0.5, 0.25, 45, 0.9}, {3.25, 0.25, 45, 0.6}, {4.5, 0.25, 45, 0.9}`

```text
voice:
p3 = 0.6
kenv expseg 0.001, 0.004, 1, 0.59, 0.001
aL syn_chord 0.6 * iVel, iFreq * 1.003, 5, 0.4, 0.38
aR syn_chord 0.6 * iVel, iFreq * 0.997, 5, 0.4, 0.38
aL zdf_2pole aL * kenv, 300 + 1800 * iVel * kenv, 0.8
aR zdf_2pole aR * kenv, 300 + 1800 * iVel * kenv, 0.8
fx:
aEL, aER fx_echo aL, aR, 0.75 * kBeat, 0.6, 0.2, 1
aSL, aSR fx_hall aL * 0.4 + aEL * 0.6, aR * 0.4 + aER * 0.6, 4, 0.4
aL, aR fx_tape aL + aEL * 0.6 + aSL * 0.3, aR + aER * 0.6 + aSR * 0.3, 0.4, 0.5, 0.6
```

**Pulsing chord: syn_strings holds the chord, and fx_vocoder gives it the rhythm and the vowels of gated noise.**
Notes: `{0.0, 7.8, 45, 0.8}`

```text
voice:
aenv linsegr 0, 0.05, 1, 0.5, 0
aL, aR syn_strings 0.4 * iVel, iFreq, 5, 0.7, 0.5
aL = aL * aenv
aR = aR * aenv
fx:
kgate loopseg 4 / kBeat, 0, 0, 1, 0.4, 0, 0.6, 0
kvowel lfo 1, 0.5 / kBeat
anoise noise 0.4, 0
amod zdf_2pole anoise, 900 * octave(kvowel), 1, 3
amod = (amod * 3 + anoise * 0.2) * kgate
aL, aR fx_vocoder amod, amod, aL, aR, 0.5, 0.3, 0.8
```

## Corrections

The first version of this text had some words from the formulas of the originals or from a different setting. These are
the changes after the measurements of the opcodes:

| Text | Before | Measurement |
|---|---|---|
| `ibank` 0 | pure harmonics | Each wave is one harmonic, from 1 to 16. So `kwave` 1 is four octaves above `kfreq` |
| `ibank` 3 and 6 to 9 | 3 soft to bright, 6 to 9 FM | With a note of 110 Hz, the spectral centre of bank 3 stays between 113 and 340 Hz. In the FM banks it goes from 110 or 220 Hz to 1390 Hz or more |
| `kfeedback` of `fx_texture` | no text | With `kspread` 0 and 40 long grains each second, the sound never stops from 0.4 on. With `kspread` 0.1, 20 grains and `kfeedback` 0.5 it is silent after 3 s |
| `fx_drive` | no text about the level | With `kdrive` 0.25, a sine of 110 Hz has a distortion of -14 dB at a peak of 0.4, -18 dB at 0.3 and -56 dB at 0.1 |
| `ktone` and `kdetune` of `fx_drift` | `kdetune` 0.4 is wide | At `ktone` 0, noise has its centre at 85 Hz, and at 0.35 at 630 Hz. The left and the right side are different for each `kdetune`. 0.4 moves the pitch by 2 cents, and 0.8 by 41 |
| `fx_hall` | dark | With `ktone` 0.5, noise has its centre at 5,800 Hz with 4 s. `fx_space` has 6,100 Hz, and `fx_plate` with 4 s has 3,100 Hz |
| `fx_ring` | multiplies the sound with a tone of `kfreq` | A sine of 1000 Hz with a peak of 0.4 and `kfreq` 200 gives 1000 Hz at -10 dB, 600 and 1400 Hz at -16 dB, and 800 and 1200 Hz at -25 dB |
| `fx_plate` | the longest, clear, `ktone` 0.5 dark | `fx_space` and `fx_drift` are as long. Below 125 Hz, the reverb is 10 to 17 dB below its input. `ktone` 0.5 is only a little darker than 1 |
| Load of an effect | 0.1 to 0.7 percent | 0.2 to 1.8 percent |
| Load of a note of `syn_grains` | 0.1 to 0.3 percent | 0.8 percent with 40 grains of 1.5 s each second |
| Vowel filter of the pulsing chord | `butterbp` | A `butter` filter clicks if its frequency moves (F6) |

These facts agree with the text: single drops below `krate * ksize` 1, the distortion and the wobble of `fx_tape` (5
cents at 0.6, 55 at 0.9), its bass and its delay of 0.4 to 1.5 ms, the lifted hiss of `fx_fold`, the four sentences
about `fx_vocoder`, and the level of the effects.

The words "finest", "glass choir", "robot" and "better than tanh" and the mix values are a matter of taste. No
measurement can confirm them. In the listening test, the dry sound got about 0.8 of `fx_drift` and `fx_plate` and 1.1 of
`fx_hall`, so the reverbs were louder there than in this text.
