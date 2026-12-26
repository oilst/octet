# F10: The text for the model

This page has the finished text for the new opcodes of [F10](F10-more-modules.md). Copy it to the files that each section
names. The rules of [F9](F9-module-instructions.md#the-text) apply: 500 bytes at most for each entry, no name of an
original, and each number comes from a measurement.

## 1. Entries

For [OpcodeGuide.cpp](../../backends/csound/src/OpcodeGuide.cpp). The text after the colon is the `note`.

```text
- syn_grains (kamp, kfreq, krate, ksize, kwave, kspread, ibank) -> aL, aR: a cloud of tiny tones at kfreq: airy pad, glass choir, swarm. krate 1 to 40 grains each second: 4 is sparse, 12 full. ksize is their length in s, 0.05 to 1.5. If krate * ksize is below 1, you hear single drops. kwave 0 to 1 moves through 16 waves: move it slowly. kspread 0.25 mixes near waves. ibank 0 pure harmonics, 1 stacked triangles, 2 organ, 3 soft to bright, 4 nasal, 5 vowels, 6 to 9 FM. Use a slow attack
- fx_texture (aL, aR, krate, ksize, kposition, kspread, kpitch, kfeedback, kreverb, kfreeze) -> aL, aR: clear grains from the last 4 seconds: scattered chords, broken drums, shimmer. krate 0.5 to 40 grains each second. ksize in s: 0.05 dust, 0.3 pieces, 0.6 or more smooth. kposition 0 to 3.8 s ago. kspread 0 to 1 scatters it: 0.35 is good. kpitch -24 to 24 semitones, 12 is shimmer, -12 heavy. kreverb 0.45 joins the grains. kfreeze 1 holds the memory
- fx_echo (aL, aR, ktime, kfeedback, kreverb, itape) -> aL, aR: a warm echo in one line, for dub and ambient. ktime in s, 0.02 to 3.8: 0.75 * kBeat is the dub echo. kfeedback 0.6 is long, 0.9 almost endless. itape 1 is dark tape that wobbles, 0 is clean. Do not write a delay line if this echo is enough
- fx_fold (aL, aR, kfold, kdrive) -> aL, aR: a wave folder: bright, moving overtones for a simple tone, bass or chord. Move kfold slowly from 0.2 to 0.8. kdrive 0.6. It lifts quiet tails and noise, so give it a clean sound
- fx_ring (aL, aR, kfreq, kcolor, kdrive) -> aL, aR: multiplies the sound with a tone of kfreq: metal drums, robot, broken bells. Drums 100 to 400 Hz. For a melody it is out of tune: mix only 0.2 to 0.4 of it. kcolor 0 to 1 is harder. kdrive 0.7
- fx_vocoder (aModL, aModR, aCarL, aCarR, kformant, krelease, kdrive) -> aL, aR: the rhythm and the vowels of the first pair shape the second pair: talking or pulsing chords. The first pair needs a wide spectrum that changes: drums, or noise with a gate. The second pair needs a bright, held sound: saw or strings, not a sine. If one pair is silent, the output is silent. kformant 0.5 is neutral, krelease 0.2 is clear, 0.9 smears. kdrive 0.8
- fx_shift (aL, aR, kleft, kright, kfeedback) -> aL, aR: moves all partials by some Hz, a value for each side, -2000 to 2000. 0.2 to 4 with opposite signs is a wide, endless phaser for chords and pads. 20 to 300 is metal and out of tune: only for drums and noise. kfeedback 0.45. Mix 0.6 of it with 0.4 of the dry sound
- fx_tape (aL, aR, kdrive, kwobble, kbass) -> aL, aR: a tape machine: rounds hits, joins the layers, warm and dusty. kdrive 0.4 is warm, 1 is saturated. kwobble 0 stable, 0.6 old, 0.9 seasick. kbass 0.6 adds weight. It delays the sound a little, so do not mix it with the dry sound
- fx_drive (aL, aR, kdrive) -> aL, aR: an overdriven mixer: punch and grit for drums, bass and techno. kdrive 0.1 warm, 0.25 clear grit, 0.6 or more crushed. For drums it is better than tanh
- fx_drift (aL, aR, ktime, ktone, kdetune) -> aL, aR: a huge reverb that moves in pitch: ambient, drone, slow pads. ktime in s, 4 to 30. kdetune 0.4 is wide, 0.8 is seasick. It hides fast notes and drums. Mix 0.3 to 0.5
- fx_hall (aL, aR, ktime, ktone) -> aL, aR: a dense, dark hall for drums, stabs and strikes. ktime in s, 0.3 to 20: 1 to 2 for drums, 4 to 8 for chords. ktone 0 dark, 1 bright. Mix 0.2 to 0.4
- fx_plate (aL, aR, ktime, ktone) -> aL, aR: the finest and longest reverb, clear and wide, for chords, piano, bells and voices. ktime in s, 1 to 30: 6 is long, 18 is a cathedral. ktone 1 open, 0.5 dark. Use it one time at most: it needs 2 percent of a core
```

Give `ibank` the numbers 0 to 9 without a hole: the opcode changes 6 to 9 into the banks 8 to 11 of the original.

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

In "RULES FOR THE MODULES", replace the rule "The effect modules and the resonators give only the wet signal" with these
two rules:

```text
- fx_drive, fx_tape, fx_fold, fx_ring and fx_vocoder replace the sound. All other effect modules and the resonators give only the wet signal: add the dry signal. Their level is about the level of the input.
- Order in fx: fx_fold or fx_drive, then fx_shift or fx_texture, then fx_echo, then one reverb, then fx_tape. Use two or three of them, not all. One reverb is enough: with a high kreverb you need no other.
```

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
amod butterbp anoise, 900 * octave(kvowel), 900
amod = (amod * 3 + anoise * 0.2) * kgate
aL, aR fx_vocoder amod, amod, aL, aR, 0.5, 0.3, 0.8
```

## Before the text is final

The numbers for the times, the pitch, the frequency shift and the direction of `ktone` are measured. These parts are not
measured or not heard, so confirm them with `octet_modules_map` and with a render:

- the entry of `fx_plate`: "clear and wide" and all its numbers. They describe a longer setting that F10 does not use. The
  preset "Dark Plate" cuts the lows, so it sounds thinner.
- the words about the banks of `syn_grains`. They come from the formulas of the waves.
- the words about the drive and the wobble, and the mix values, because they depend on the final level of each opcode
- the three examples. They must pass the check of the examples in `examples_test.cpp`.
