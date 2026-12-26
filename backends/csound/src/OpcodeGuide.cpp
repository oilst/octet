#include "OpcodeGuide.h"
#include <array>

namespace octet::csound {
namespace {

using enum OpcodeFamily;

// The facts come from tests with Csound 7.0.0: levels, pitches, frequency responses and stability.
constexpr std::array kUsages = {
    OpcodeUsage{"syn_chord", module, "kamp, kfreq, ichord, kinversion, kwave",
                "a full chord from one note: dub, house and techno stabs, pads. Write only the root note. "
                "ichord 0 octave, 1 fifth, 2 sus4, 3 minor, 4 m7, 5 m9, 6 m11, 7 69, 8 maj9, 9 maj7, 10 "
                "major. kinversion 0.4 is the root position, more is higher. kwave 0.27 thick saw, 0.4 one "
                "saw, 0.47 square, 0.6 soft and round, 0.7 to 1 hollow, bright organ"},
    OpcodeUsage{"syn_strings", module, "kamp, kfreq, ichord, ktone, kwave",
                "a string machine with chorus: 70s and dusty pads. The ichord numbers are those of "
                "syn_chord. ktone 0 is dark, 0.4 is open. kwave 0 is warm, with a strong low note, 0.3 to "
                "0.4 is two octaves brighter and thin in the bass, 1 is hollow",
                "aL, aR"},
    OpcodeUsage{"syn_analog", module, "kamp, kfreq, kinterval, ksquare, ksaw [, imodel]",
                "two analog oscillators: a pulse at kfreq and a saw at the interval. kinterval -24 to 24 "
                "semitones, 0.1 is a wide detune. ksquare 0 is SILENT, so keep it above 0.2: 0.3 thin, 0.5 "
                "square, 1 hard sync. ksaw 0 triangle, 0.5 saw, 0.9 thin. imodel 1 is a sync lead: keep "
                "kinterval 0 or 0.1 and move ksquare from 0 to 1 for the sweep"},
    OpcodeUsage{"syn_vcf", module, "kamp, kfreq, kcutoff, kres, kshape [, imodel]",
                "an analog voice with its own smooth filter: bass, acid, lead. kcutoff is in octaves above "
                "the note, -2 to 8: 0.5 is dark, 3 is open. kshape 0 or 1 adds a sub-octave, 0.5 saw, 0.75 "
                "thin pulse. imodel 0 is 24 dB, 1 is 12 dB, 2 is high-pass"},
    OpcodeUsage{"syn_fm", module, "kamp, kfreq, kratio, kindex, kfeedback [, imodel]",
                "FM with two sines. kratio 0.5 to 8: whole numbers are in tune, 1.41 or 3.5 is a bell or "
                "metal. kindex 0.3 soft, 0.5 bright, 0.8 harsh. kfeedback -1 noisy to 1 bright. imodel 1 is"
                " one octave lower. Give kindex a falling envelope"},
    OpcodeUsage{"syn_sixfm", module, "kamp, kfreq, ipatch, kbright, kdecay",
                "FM with six sines and its own envelope. ipatch 0 electric piano, 1 soft e-piano, 2 "
                "digital piano, 3 clavinet, 4 harpsichord, 5 tubular bell, 6 glass bell, 7 gong, 8 music "
                "box, 9 marimba, 10 vibraphone, 11 thumb piano, 12 solid bass, 13 rubber bass, 14 growl "
                "bass, 15 sub bass, 16 brass, 17 soft horn, 18 string pad, 19 glass pad, 20 choir, 21 "
                "organ, 22 flute, 23 reed, 24 koto, 25 steel drum, 26 log drum, 27 tribal drum, 28 metal "
                "hit, 29 sitar, 30 wide lead, 31 ice drone. 12, 14 to 23, 30 and 31 hold their tone: do "
                "not set p3 for them. kbright and kdecay 0.5 are normal. Use linsegr for the release"},
    OpcodeUsage{"syn_phase", module, "kamp, kfreq, kratio, kindex, kskew [, imodel]",
                "phase distortion, a digital 80s tone. imodel 0 is in tune, and kratio 0.5 to 8 only moves "
                "its colour. kindex 0.2 hollow, 0.5 clear, 1 sharp, as a resonant sweep. kskew 0 bright to "
                "1 dark. imodel 1 is rough: whole numbers of kratio are in tune, others are metal"},
    OpcodeUsage{"syn_fold", module, "kamp, kfreq, kfold, kshape, kskew [, imodel]",
                "a wave folder: warm to metallic drones and basses. kfold 0 is almost a sine, 0.3 is "
                "bright. kshape 0.5 is a triangle, 0.1 and 0.9 are sharp. kskew adds even harmonics. imodel"
                " 1 is brighter"},
    OpcodeUsage{"syn_formant", module, "kamp, kfreq, kformant, kinterval, kshape [, imodel]",
                "a tone with two resonant peaks: throat singing, reeds, talking leads. kformant is the "
                "first peak in Hz, 200 to 3000. kinterval -24 to 24 semitones to the second peak. kshape "
                "0.5 is smooth, 0.1 sharp. kformant below kfreq is quiet"},
    OpcodeUsage{"syn_additive", module, "kamp, kfreq, kcenter, kbumps, knarrow [, imodel]",
                "a tone from pure partials: glassy, clean, organ. kcenter is the strongest partial: 0 the "
                "first ones, 0.1 mellow, 0.3 bright, 0.5 very high. kbumps adds more groups. knarrow 0 many"
                " partials, 1 one. imodel 1 is an organ, softer"},
    OpcodeUsage{"syn_wave", module, "kamp, kfreq, kbank, kx, ky [, imodel]",
                "wavetables: moving digital pads and basses. Move kx and ky slowly between 0 and 1. kbank 0"
                " is soft, 1 is rich. imodel 1 is an old, rough sampler"},
    OpcodeUsage{"syn_terrain", module, "kamp, kfreq, kterrain, kradius, koffset [, imodel]",
                "a path over a surface: living drones. kterrain 0 to 7, 5 to 7 are bright. kradius 0.1 is "
                "almost a sine, 0.5 rich, 0.8 bright. Move koffset slowly"},
    OpcodeUsage{"syn_chip", module, "kamp, kfreq, ichord, karp, kshape",
                "an 8-bit game console. For a melody use ichord 0 and karp 0. The other ichord numbers are "
                "those of syn_chord: karp 0 holds the chord, 8 to 30 plays its notes one after the other, "
                "that many in one second. ichord 0 then jumps between two octaves. kshape 0 "
                "thin pulse, 0.5 square, 1 sync"},
    OpcodeUsage{"syn_vowel", module, "kamp, kfreq, kvowel, kvoice, krobot",
                "a singing voice or robot. kvowel 0 a, 0.25 e, 0.5 i, 0.75 o, 1 u. Move it slowly. o and u "
                "sound quieter, so give them more kamp. kvoice 0 is a giant, 0.5 an adult, 1 a child. "
                "krobot 0 is smooth, 1 is an old computer"},
    OpcodeUsage{"syn_swarm", module, "kamp, kfreq, kdensity, kspread, klength [, imodel]",
                "a cloud of eight saws: huge pads, drones, clusters. kspread 0.05 wide and in tune, 0.25 "
                "drifting, above 0.4 a cluster. kdensity 0 slow to 1 fast grains. klength 0 separate dots, "
                "0.6 to 1 one mass. imodel 1 has soft sines"},
    OpcodeUsage{"syn_noise", module, "kamp, kfreq, kclock, kmode, kres [, imodel]",
                "noise through a resonant filter at kfreq: wind, breath, hats, risers. kclock 1 is smooth, "
                "0.3 is digital crackle. kmode 0 low-pass, 0.5 band-pass, 1 high-pass. kres above 0.7 "
                "whistles. imodel 1 has two peaks, and kmode is their distance"},
    OpcodeUsage{"syn_dust", module, "kamp, kfreq, kdensity, kspread, ktexture [, imodel]",
                "random particles near kfreq: vinyl crackle, rain, sparks, geiger. kdensity 0.2 a few, 0.6 "
                "rain, 1 a stream. kspread is the range of their pitches. ktexture 0 is smeared, 0.5 dry, "
                "0.8 ringing drops. imodel 1 is very short, dry clicks that sound quiet: use kamp 1 to 2, "
                "and keep hiss below them"},
    OpcodeUsage{"syn_kick", module, "kamp, kfreq, kdrive, ktone, kdecay [, imodel]",
                "kfreq 40 to 60. imodel 0 is an 808: round, deep, long. imodel 1 is a 909: hard and short, "
                "for techno. kdrive 0 pure, 0.3 punch, 1 distorted. ktone 0.2 soft, 0.7 with click. kdecay "
                "0.5 is 0.25 s, 0.75 is 0.7 s, 1 is 2 s"},
    OpcodeUsage{"syn_snare", module, "kamp, kfreq, ksnap, ktone, kdecay [, imodel]",
                "kfreq 150 to 250. ksnap 0 only the drum (a tom), 0.6 a snare, 1 only noise. kdecay 0.5 is "
                "0.15 s, 0.8 is 0.4 s. imodel 0 warm, 1 electronic. For a clap use three short bursts of "
                "noise in 25 ms and a tail, through butterbp at 1200"},
    OpcodeUsage{"syn_hat", module, "kamp, kfreq, knoise, ktone, kdecay [, imodel]",
                "kfreq 300 to 500. ktone 0.7 is dark, 0.9 is bright. kdecay 0.25 closed, 0.5 is 0.2 s, "
                "0.75 open. imodel 0 classic, 1 metal, cymbal. Give it the same kamp as the kick, because "
                "a high sound with the same peak is much quieter"},
    OpcodeUsage{"syn_pluck", module, "kamp, kfreq, kstiff, kbright, kdecay",
                "a plucked string: guitar, harp, oud, koto. kstiff 0.25 is a normal string, above 0.4 is "
                "stiff wire. kbright 0.5 soft, 0.8 a pick. kdecay 0.3 muted, 0.5 is 0.8 s, 0.65 is 2 s. In "
                "a melody on one string keep p3 = iDur and use linsegr, so that the notes do not ring "
                "together. A sitar is patch 29 of syn_sixfm"},
    OpcodeUsage{"syn_bar", module, "kamp, kfreq, kstructure, kbright, kdecay",
                "a struck bar: mallets, bells, small drums. kstructure 0.25 in tune, 0.4 wood or metal bar,"
                " 0.7 bell, plate. kbright 0.2 soft, 0.6 hard. kdecay 0.25 dry wood 0.1 s, 0.5 is 0.6 s, "
                "0.75 is 3 s"},
    OpcodeUsage{"syn_struck", module, "kamp, kfreq, kmallet, khard, kgeometry, kbright, kdecay, kposition",
                "the most real struck object: marimba, frame drum, glass, bowl, gong. kmallet 0 to 0.4 "
                "real strikes, 0.5 a soft mallet, 0.7 a pick, 0.9 rattling grains. khard 0.3 felt, 0.8 "
                "stick. kgeometry 0.25 string, tube, 0.4 bar, 0.6 plate, skin (use a low kfreq and kbright "
                "below 0.3 for a body), 0.8 bell. kdecay 0.3 is 0.1 s, 0.6 is 0.8 s, 0.75 is 2 s, 0.9 "
                "rings on. kposition 0.3. Double kamp for notes below 50",
                "aL, aR"},
    OpcodeUsage{"syn_blown", module,
                "kamp, kfreq, kreed, kgrain, kair, kgeometry, kbright, kdecay, kposition",
                "breath into a tube or object: flute, duduk, pan pipe, organ, wind over glass. kreed 0 only"
                " air, 0.6 to 1 a reed tone. kgrain is the kind of air. kair 0.2 dark, 0.5 airy, 0.8 hiss. "
                "kgeometry 0.25 is a tube in tune. kdecay 0.8 to 0.9 gives a clear pitch, 0.4 mostly breath",
                "aL, aR"},
    OpcodeUsage{"syn_bowed", module, "kamp, kfreq, kbow, kgeometry, kbright, kdecay, kposition",
                "a bow on an object: bowed glass, dark strings, singing bowl, eerie metal. kbow 0.3 is "
                "smooth, 0.9 rough. kgeometry 0.25 string, 0.5 bar, 0.8 bowl. kbright 0.3 is almost a "
                "sine, 0.6 to 0.8 has an edge. It speaks slowly, in about 1 s: write long notes, use an "
                "attack of 0.05 s, and let the notes of a line overlap",
                "aL, aR"},
    OpcodeUsage{"syn_grains", module, "kamp, kfreq, krate, ksize, kwave, kspread, ibank",
                "a cloud of tiny tones at kfreq: airy pad, glass choir, swarm. krate 1 to 40 grains each "
                "second: 4 is sparse, 12 full. ksize is their length in s, 0.05 to 1.5. If krate * ksize "
                "is below 1, you hear single drops. kwave 0 to 1 moves through 16 waves: move it slowly. "
                "kspread 0.25 mixes near waves. ibank 0 harmonics 1 to 16, 1 stacked triangles, 2 organ, "
                "3 soft, 4 nasal, 5 vowels, 6 to 9 soft to bright FM. Use a slow attack",
                "aL, aR"},
    OpcodeUsage{"lpgate", module, "asig, kdecay, kcolor",
                "a soft plucked envelope with a filter, for any tone that sounds all the time: bongo, west "
                "coast pluck, bubble. It starts with the note. kdecay is the time in s, 0.05 to 4. kcolor 0"
                " round, 0.5 natural, 1 bright. Set p3 to 2 * kdecay"},
    OpcodeUsage{"res_modal", resonator, "asig, kfreq, kstructure, kbright, kdecay, kposition",
                "asig makes a bell, plate or bar ring at kfreq. kstructure 0.25 in tune, 0.4 bar, 0.7 bell."
                " kdecay 0.3 short, 0.6 long. A click or noise of 5 ms is enough",
                "aL, aR"},
    OpcodeUsage{"res_string", resonator, "asig, kfreq, kstiff, kbright, kdecay, kposition",
                "asig plays a string at kfreq. kstiff and kbright as in syn_pluck. kdecay 0.5 is 0.6 s, "
                "0.65 is 0.9 s, 0.8 is 1.3 s. A slow noise gives a bowed or blown string",
                "aL, aR"},
    OpcodeUsage{"res_strings", resonator, "asig, kfreq, ichord, kbright, kdecay, kposition",
                "eight strings of a chord ring with asig: sitar halo, harp cloud, drums into a chord. "
                "ichord as in syn_chord. In fx use a fixed kfreq, the root of the track. A sustained input "
                "makes it loud: use 0.1 to 0.2 of the input",
                "aL, aR"},
    OpcodeUsage{"res_fm", resonator, "asig, kfreq, kratio, kbright, kdecay, kfeedback",
                "an FM tone that follows the level of asig. kratio 0.5 to 8, kfeedback -1 to 1, both as in "
                "syn_fm. kdecay 1 sounds all the time",
                "aL, aR"},
    OpcodeUsage{"fx_grains", moduleEffect,
                "aL, aR, kposition, ksize, kpitch, kdensity, ktexture, kspread, kfeedback, kfreeze",
                "a cloud of grains from the last second: ambient, shimmer. kposition 0 now to 1 a second "
                "ago. ksize 0.2 dust, 0.7 smooth. kpitch -24 to 24 semitones, 12 is shimmer. kdensity "
                "-0.15 to 0.15 is SILENT, 0.3 single grains, 0.6 a cloud, 1 dense, -0.6 a regular pulse. "
                "ktexture 0 hard, 0.5 soft, 1 blurred. kfreeze 1 holds the sound",
                "aL, aR"},
    OpcodeUsage{"fx_stretch", moduleEffect,
                "aL, aR, kposition, ksize, kpitch, kdiffusion, ktone, kfeedback, kfreeze",
                "time stretch and pitch shift: tape-like pads, octave layers. ksize 0.3 to 0.8. kpitch -24 "
                "to 24 semitones. kdiffusion blurs. ktone -1 dark, 0 neutral, 1 thin. kfreeze 1 holds the "
                "sound",
                "aL, aR"},
    OpcodeUsage{"fx_looper", moduleEffect,
                "aL, aR, kposition, ksize, kpitch, kdiffusion, ktone, kfeedback, kfreeze",
                "a delay of kposition seconds, 0 to 1, for example 0.75 * kBeat, with a pitch shift in the "
                "feedback: rising or falling echoes. kpitch -24 to 24 semitones. A change of kposition "
                "bends the pitch, as on tape. kfreeze 1 repeats a loop. ktone as in fx_stretch",
                "aL, aR"},
    OpcodeUsage{"fx_spectral", moduleEffect, "aL, aR, kposition, kwarp, kpitch, kblur, kquantize, kfreeze",
                "a spectrum smear: ghostly, underwater, glassy. kblur 0 is clear, 0.4 to 0.9 smears. kwarp "
                "-1 to 1, 0 is neutral. kpitch -24 to 24 semitones. kquantize -1 keeps only the strongest "
                "partials, 0 is neutral, 1 lifts the weak ones. kfreeze 1 is an endless drone. Write 0 for "
                "kposition: it works only with kfreeze",
                "aL, aR"},
    OpcodeUsage{"fx_space", moduleEffect, "aL, aR, ktime, kdiffusion, ktone",
                "a long, smooth reverb. ktime 0 is 1.5 s, 0.5 is 3 s, 0.75 is 6 s, 1 is 40 s. kdiffusion "
                "0.8 is smooth. ktone 0 dark, 1 bright",
                "aL, aR"},
    OpcodeUsage{"fx_texture", moduleEffect,
                "aL, aR, krate, ksize, kposition, kspread, kpitch, kfeedback, kreverb, kfreeze",
                "clear grains from the last 4 seconds: scattered chords, broken drums, shimmer. krate 0.5 "
                "to 40 grains each second. ksize in s: 0.05 dust, 0.3 pieces, 0.6 or more smooth. "
                "kposition 0 to 3.8 s ago. kspread 0 to 1 scatters it: 0.35 is good. kpitch -24 to 24 "
                "semitones, 12 is shimmer, -12 heavy. Do not use kfeedback with kspread 0. kreverb 0.45 "
                "joins the grains. kfreeze 1 holds the memory",
                "aL, aR"},
    OpcodeUsage{"fx_echo", moduleEffect, "aL, aR, ktime, kfeedback, kreverb, itape",
                "a warm echo in one line, for dub and ambient. ktime in s, 0.02 to 3.8: 0.75 * kBeat is "
                "the dub echo. kfeedback 0.6 is long, 0.9 almost endless. itape 1 is dark tape that "
                "wobbles, 0 is clean. Do not write a delay line if this echo is enough",
                "aL, aR"},
    OpcodeUsage{"fx_tape", moduleEffect, "aL, aR, kdrive, kwobble, kbass",
                "a tape machine: rounds hits, joins the layers, warm and dusty. kdrive 0.4 is warm, 1 is "
                "saturated. kwobble 0 stable, 0.6 old, 0.9 seasick. kbass 0.6 adds weight. It delays the "
                "sound a little, so do not mix it with the dry sound",
                "aL, aR"},
    OpcodeUsage{"fx_drive", moduleEffect, "aL, aR, kdrive",
                "an overdriven mixer: punch and grit for drums, bass and techno. kdrive 0.1 warm, 0.25 "
                "clear grit, 0.6 or more crushed. A quiet sound stays clean: give it a peak of 0.4 or "
                "more. For drums it is better than tanh",
                "aL, aR"},
    OpcodeUsage{"fx_drift", moduleEffect, "aL, aR, ktime, ktone, kdetune",
                "a huge reverb that moves in pitch: ambient, drone, slow pads. ktime in s, 4 to 30. ktone "
                "0 is only a rumble, 0.35 dark, 1 bright. kdetune 0.4 is gentle, 0.8 is seasick. It hides "
                "fast notes and drums. Mix 0.3 to 0.5",
                "aL, aR"},
    OpcodeUsage{"fx_hall", moduleEffect, "aL, aR, ktime, ktone",
                "a dense hall for drums, stabs and strikes. ktime in s, 0.3 to 20: 1 to 2 for drums, 4 to "
                "8 for chords. ktone 0 dark, 1 bright. Mix 0.2 to 0.4",
                "aL, aR"},
    OpcodeUsage{"fx_plate", moduleEffect, "aL, aR, ktime, ktone",
                "the finest reverb, smooth and wide, for chords, piano, bells and voices. It takes almost no "
                "lows, so a kick or a bass stays dry and clear. ktime in s, 1 to 30: 6 is long, 18 is a "
                "cathedral. ktone 1 open, 0.4 soft, 0 dark. Mix 0.2 to 0.4. Use it one time at most: it "
                "needs 2 percent of a core",
                "aL, aR"},
    OpcodeUsage{"fx_fold", moduleEffect, "aL, aR, kfold, kdrive",
                "a wave folder: bright, moving overtones for a simple tone, bass or chord. Move kfold "
                "slowly from 0.2 to 0.8. kdrive 0.6. It lifts quiet tails and noise, so give it a clean "
                "sound",
                "aL, aR"},
    OpcodeUsage{"fx_ring", moduleEffect, "aL, aR, kfreq, kcolor, kdrive",
                "adds copies of each partial, 2 * kfreq higher and lower, and keeps a part of the sound: "
                "metal drums, robot, broken bells. Drums 100 to 400 Hz. For a melody it is out of tune: mix "
                "only 0.2 to 0.4 of it. kcolor 0 to 1 is harder. kdrive 0.7",
                "aL, aR"},
    OpcodeUsage{"fx_vocoder", moduleEffect, "aModL, aModR, aCarL, aCarR, kformant, krelease, kdrive",
                "the rhythm and the vowels of the first pair shape the second pair: talking or pulsing "
                "chords. The first pair needs a wide spectrum that changes: drums, or noise with a gate. "
                "The second pair needs a bright, held sound: saw or strings, not a sine. If one pair is "
                "silent, the output is silent. kformant 0.5 is neutral, krelease 0.2 is clear, 0.9 smears. "
                "kdrive 0.8",
                "aL, aR"},
    OpcodeUsage{"fx_shift", moduleEffect, "aL, aR, kleft, kright, kfeedback",
                "moves all partials by some Hz, a value for each side, -2000 to 2000. 0.2 to 4 with "
                "opposite signs is a wide, endless phaser for chords and pads. 20 to 300 is metal and out "
                "of tune: only for drums and noise. kfeedback 0.45. Mix 0.6 of it with 0.4 of the dry sound",
                "aL, aR"},

    OpcodeUsage{"vco2", oscillator, "kamp, kcps [, imode] [, kpw] [, iphase]",
                "imode 0 saw, 10 square, 12 triangle, 2 pulse, 4 saw to triangle. 2 and 4 need kpw 0.01 to "
                "0.99, and 2 needs butterhp asig, 15 after it. Use no other imode"},
    OpcodeUsage{"oscili", oscillator, "xamp, xcps [, ifn] [, iphase]",
                "without ifn, or with -1, it is a sine. Use it for audio-rate FM", "a or k"},
    OpcodeUsage{"oscil3", oscillator, "xamp, xcps [, ifn] [, iphase]", {}, "a or k"},
    OpcodeUsage{"poscil", oscillator, "xamp, xcps [, ifn] [, iphase]", "the same as oscili", "a or k"},
    OpcodeUsage{"foscili", oscillator, "xamp, kcps, xcar, xmod, kndx [, ifn]",
                "FM. xcar and xmod are ratios to kcps"},
    OpcodeUsage{"buzz", oscillator, "xamp, xcps, knh, -1",
                "knh harmonics of equal level. Keep knh below sr / 2 / iFreq, or high notes sound wrong"},
    OpcodeUsage{"gbuzz", oscillator, "xamp, xcps, knh, klh, kmul, icosine",
                "the same limit for knh. icosine is a table: ftgenonce 0, 0, 8192, 11, 1"},
    OpcodeUsage{"hsboscil", oscillator, "kamp, ktone, kbrite, ibasfreq, -1, ioctfn",
                "octave layers. ktone and kbrite are in octaves, ioctfn is a GEN 20 window"},
    OpcodeUsage{
        "lfo", oscillator, "kamp, kcps [, itype]",
        "0 sine, 1 triangle, 2 square: from -kamp to kamp. 3 square, 4 saw up, 5 saw down: from 0 to kamp",
        "k or a"},
    OpcodeUsage{"phasor", oscillator, "xcps [, iphase]", "ramp from 0 to 1", "a or k"},
    OpcodeUsage{"mpulse", oscillator, "kamp, kinterval",
                "single clicks. kinterval is in seconds, from 0.001 to 60. The first click comes at once, so "
                "mpulse 1, 60 gives one click for each note"},

    OpcodeUsage{"noise", noise, "xamp, kbeta",
                "kbeta 0 is white, 0.9 is dark. Different in each note and each call"},
    OpcodeUsage{"rand", noise, "xamp [, iseed]",
                "the same noise in each note and each call: use rnd(1) as iseed", "a or k"},
    OpcodeUsage{"pinkish", noise, "xamp", "quiet. The same noise in each note and each call"},
    OpcodeUsage{"randh", noise, "xamp, xcps, iseed", "steps from -xamp to xamp. Use rnd(1) as iseed",
                "a or k"},
    OpcodeUsage{"randi", noise, "xamp, xcps, iseed", "lines from -xamp to xamp. Use rnd(1) as iseed",
                "a or k"},
    OpcodeUsage{"random", noise, "kmin, kmax", "limits up to 1000. iR random 0, 1 is one value for each note",
                "i, k or a"},
    OpcodeUsage{
        "rnd", noise, "kmax",
        "0 to kmax. iR = rnd(1) is one value for each note. It is also one value inside a longer expression",
        "i or k"},
    OpcodeUsage{"birnd", noise, "kmax", "-kmax to kmax", "i or k"},
    OpcodeUsage{"randomh", noise, "kmin, kmax, kcps, 3",
                "random steps, limits up to 1000. Without the 3 each note starts at kmin", "k or a"},
    OpcodeUsage{"randomi", noise, "kmin, kmax, kcps, 3",
                "random lines, limits up to 1000. Without the 3 each note starts at kmin", "k or a"},
    OpcodeUsage{"jspline", noise, "xamp, kcpsmin, kcpsmax",
                "smooth random movement from -xamp to xamp. xamp up to 1000", "k or a"},
    OpcodeUsage{"rspline", noise, "xmin, xmax, kcpsmin, kcpsmax", "smooth random movement, limits up to 1000",
                "k or a"},
    OpcodeUsage{"jitter", noise, "kamp, kcpsmin, kcpsmax", "from -kamp to kamp", "k"},
    OpcodeUsage{"dust", noise, "kamp, kdensity",
                "random single clicks from 0 to kamp, kdensity for each second", "a or k"},
    OpcodeUsage{"dust2", noise, "kamp, kdensity", "as dust, from -kamp to kamp", "a or k"},
    OpcodeUsage{"gauss", noise, "krange", {}, "i, k or a"},

    OpcodeUsage{"linseg", envelope, "ia, idur1, ib [, idur2, ic ...]", "holds its last value", "k or a"},
    OpcodeUsage{"linsegr", envelope, "ia, idur1, ib [, idur2, ic ...], irel, iz",
                "holds the value before the last pair until the note ends. The last pair is the release",
                "k or a"},
    OpcodeUsage{
        "expseg", envelope, "ia, idur1, ib [, idur2, ic ...]",
        "no value can be 0. The last curve continues: add two equal values to hold, for example 0.5, 1, 0.5",
        "k or a"},
    OpcodeUsage{"expsegr", envelope, "ia, idur1, ib [, idur2, ic ...], irel, iz",
                "no value can be 0. The last pair is the release", "k or a"},
    OpcodeUsage{"cosseg", envelope, "ia, idur1, ib [, idur2, ic ...]", "smooth curves. Holds its last value",
                "k or a"},
    OpcodeUsage{"cossegr", envelope, "ia, idur1, ib [, idur2, ic ...], irel, iz",
                "as linsegr, with smooth curves", "k or a"},
    OpcodeUsage{"transeg", envelope, "ia, idur1, itype1, ib [, idur2, itype2, ic ...]",
                "itype 0 is a line, -4 starts fast, 4 starts slowly. Values can be 0. Holds its last value",
                "k or a"},
    OpcodeUsage{"transegr", envelope, "ia, idur1, itype1, ib [, idur2, itype2, ic ...], irel, itype, iz",
                "the last three arguments are the release", "k or a"},
    OpcodeUsage{"madsr", envelope, "iatt, idec, isus, irel",
                "the release starts at the note end. Times can be 0", "k or a"},
    OpcodeUsage{"mxadsr", envelope, "iatt, idec, isus, irel", "as madsr, exponential", "k or a"},
    OpcodeUsage{"adsr", envelope, "iatt, idec, isus, irel",
                "the release is inside the note and ends at p3. Only for notes that are longer than iatt + "
                "idec + irel",
                "k or a"},
    OpcodeUsage{"linen", envelope, "xamp, irise, p3, idec",
                "ends at p3. Not for fx, and not together with a release envelope", "k or a"},
    OpcodeUsage{"linenr", envelope, "xamp, irise, irel, 0.01", "the release starts at the note end",
                "k or a"},
    OpcodeUsage{"expon", envelope, "ia, idur, ib", "no value can be 0. It does not stop at ib", "k or a"},
    OpcodeUsage{"line", envelope, "ia, idur, ib", "it does not stop at ib", "k or a"},

    OpcodeUsage{"port", control, "ksig, ihalftime, istart",
                "istart is necessary: without it, the value starts at 0", "k"},
    OpcodeUsage{"portk", control, "ksig, khalftime, istart", {}, "k"},
    OpcodeUsage{"lag", control, "ksig, ktime", "starts at the input value", "k"},
    OpcodeUsage{"lagud", control, "ksig, kuptime, kdowntime [, istart]",
                "without istart, it starts at the first input value", "k"},
    OpcodeUsage{"limit", control, "xsig, klow, khigh", {}, "the rate of xsig"},
    OpcodeUsage{"mirror", control, "xsig, klow, khigh", "wavefolder: mirror asig * kdrive, -0.3, 0.3",
                "the rate of xsig"},
    OpcodeUsage{"wrap", control, "xsig, klow, khigh", {}, "the rate of xsig"},
    OpcodeUsage{"metro", control, "kcps",
                "1 for one control period, at once and then kcps times each second. Else 0", "k"},
    OpcodeUsage{"changed2", control, "kx", "1 for one control period after a change", "k"},
    OpcodeUsage{"trigger", control, "ksig, kthreshold, kmode", "kmode 0 up, 1 down, 2 both", "k"},
    OpcodeUsage{"samphold", control, "ksig, kgate", "follows ksig while kgate is not 0", "k"},
    OpcodeUsage{"lpshold", control, "kcps, 0, 0, kvalue1, ktime1 [, kvalue2, ktime2 ...]",
                "step sequence. The times are proportions of one cycle", "k"},
    OpcodeUsage{"loopseg", control, "kcps, 0, 0, kvalue1, ktime1 [, kvalue2, ktime2 ...]",
                "the same, with lines between the values", "k"},
    OpcodeUsage{"ntrpol", control, "x1, x2, kmix", "kmix 0 is x1, 1 is x2. The same rate for both",
                "the rate of x1"},
    OpcodeUsage{"scale", control, "ksig, kmax, kmin", "ksig from 0 to 1. The maximum comes first", "k"},
    OpcodeUsage{"expcurve", control, "kindex, ksteepness", "kindex 0 to 1, ksteepness about 10", "k"},
    OpcodeUsage{"logcurve", control, "kindex, ksteepness", {}, "k"},
    OpcodeUsage{"rms", control, "asig", {}, "k"},
    OpcodeUsage{"follow2", control, "asig, katt, krel", "envelope follower"},
    OpcodeUsage{"timeinsts", control, "", "seconds since the start of the note. Write timeinsts()", "k"},
    OpcodeUsage{"divz", control, "xa, xb, ksubst", "xa / xb, or ksubst if xb is 0", "the rate of xa"},

    OpcodeUsage{"tone", filter, "asig, kfreq", "soft low-pass, 6 dB for each octave"},
    OpcodeUsage{"atone", filter, "asig, kfreq", "soft high-pass"},
    OpcodeUsage{"butterlp", filter, "asig, xfreq",
                "low-pass for a fixed xfreq. If xfreq moves (a knob, an envelope), write zdf_2pole asig, "
                "kcut, 0.7071: the same sound without clicks"},
    OpcodeUsage{"butterhp", filter, "asig, xfreq",
                "high-pass. If xfreq moves, write zdf_2pole asig, kcut, 0.7071, 1"},
    OpcodeUsage{"butterbp", filter, "asig, xfreq, xband",
                "band-pass with gain 1, bandwidth in Hz. If one moves, write zdf_2pole asig, kcut, 5, 3 (5 "
                "is frequency / bandwidth, a plain number)"},
    OpcodeUsage{"butterbr", filter, "asig, xfreq, xband",
                "notch. If one moves, write zdf_2pole asig, kcut, 5, 4"},
    OpcodeUsage{"moogladder", filter, "asig, xcf, xres", "xres 0 to 0.95. Resonance makes the bass quieter"},
    OpcodeUsage{"moogvcf", filter, "asig, xcf, xres",
                "like moogladder, but xres only 0 to 0.8: with more, it can whistle"},
    OpcodeUsage{"lpf18", filter, "asig, xcf, xres, xdist",
                "xres 0 to 0.9, xdist 0 is clean. For acid sounds"},
    OpcodeUsage{"K35_lpf", filter, "asig, xcf, xq", "xq 1 to 9.5. Keeps the bass"},
    OpcodeUsage{"K35_hpf", filter, "asig, xcf, xq", "xq 1 to 9.5"},
    OpcodeUsage{
        "zdf_2pole", filter, "asig, xcf, xq [, kmode]",
        "xq from 0.5. kmode 0 low, 1 high, 2 band, 3 band with gain 1, 4 notch. A fast xcf does not click"},
    OpcodeUsage{"zdf_2pole_mode", filter, "asig, xcf, xq", "xq from 0.5", "alow, aband, ahigh"},
    OpcodeUsage{"diode_ladder", filter, "asig, xcf, xk", "xk 0 to 16. Much quieter with resonance"},
    OpcodeUsage{"bqrez", filter, "asig, xcf, xres [, imode]",
                "xres 1 to 100. imode 0 low, 1 high, 2 band, 3 notch"},
    OpcodeUsage{"rezzy", filter, "asig, xcf, xres", "xres 1 to 100, xcf up to 10000"},
    OpcodeUsage{"tbvcf", filter, "asig, xcf, xres, kdist, kasym",
                "xcf 200 to 12000, the others 0 to 1. If xcf moves, write a(kcut)"},
    OpcodeUsage{"lowpass2", filter, "asig, xcf, xq", "xq 1 to 50"},
    OpcodeUsage{"skf", filter, "asig, xcf, xres", "xres 1 to 2.9. Only for a fixed xcf"},
    OpcodeUsage{"pareq", filter, "asig, kcf, kgain, kq [, imode]",
                "kgain is a factor, not dB: 1 is flat. imode 0 peak, 1 low shelf, 2 high shelf"},
    OpcodeUsage{"rbjeq", filter, "asig, kcf, kgain, kq, 1, imode",
                "kgain is a factor above 0, not dB. imode 0 low-pass, 2 high-pass, 4 band-pass, 8 peak, 10 "
                "low shelf, 12 high shelf. kcf up to 12000"},
    OpcodeUsage{"eqfil", filter, "asig, kcf, kbw, kgain",
                "kgain is a factor, not dB. Only for a fixed kcf: if it moves, use pareq"},
    OpcodeUsage{"dcblock", filter, "asig"},
    OpcodeUsage{"mode", filter, "aexcite, xfreq, xq",
                "resonator that rings for 2.2 * xq / xfreq seconds. Only for short impulses: a steady input "
                "becomes very loud"},
    OpcodeUsage{"streson", filter, "asig, kfr, kfeedback", "string resonator. kfeedback 0.9 to 0.995"},

    OpcodeUsage{"reverbsc", effect, "ainL, ainR, kfeedback, kcutoff",
                "kfeedback 0.6 is 0.8 s, 0.8 is 2 s, 0.9 is 4 s", "aL, aR"},
    OpcodeUsage{"freeverb", effect, "ainL, ainR, kroomsize, khighdamp", "both 0 to 1", "aL, aR"},
    OpcodeUsage{"nreverb", effect, "asig, ktime, khighdamp",
                "ktime in seconds, the tail is about two times longer. Louder than the input"},
    OpcodeUsage{"flanger", effect, "asig, adel, kfeedback",
                "adel in seconds, for example 0.004 + 0.003 * oscili(1, 0.2)"},
    OpcodeUsage{"phaser1", effect, "asig, kfreq, kord, kfeedback", "kord 4 to 12"},
    OpcodeUsage{"phaser2", effect, "asig, kfreq, 1, kord, 1, 1, kfeedback", "kord 4 to 12"},
    OpcodeUsage{"clip", effect, "asig, 2, ilimit"},
    OpcodeUsage{"powershape", effect, "asig, kpower", "kpower above 0. Below 1 is dirty"},
    OpcodeUsage{"exciter", effect, "asig, kfreq, kceil, kdrive, kblend",
                "gives only the new high tones. kdrive 0.1 to 10, kblend -10 to 10"},
    OpcodeUsage{"pan2", effect, "asig, xpan", "0 is left, 1 is right", "aL, aR"},
    OpcodeUsage{"balance", effect, "asig, acompare", "gives asig the level of acompare"},
    OpcodeUsage{"gain", effect, "asig, krms", "krms is the target level, not a factor"},
    OpcodeUsage{"dam", effect, "asig, kthreshold, icomp1, 1, irise, ifall",
                "compressor. icomp1 0.5 is mild, 0 is strong. kthreshold is an average level: a third of the "
                "peak or less"},

    OpcodeUsage{"delay", delay, "asig, idlt", "iBeat * 0.75 is possible, kBeat and kK are not"},
    OpcodeUsage{"delayr", delay, "imaxtime",
                "the longest time, a plain number. Always give it an output: adum delayr 4"},
    OpcodeUsage{"deltapi", delay, "xtime", "from 0.001"},
    OpcodeUsage{"deltap3", delay, "xtime", "from 0.001. The cleanest for a time that moves"},
    OpcodeUsage{"delayw", delay, "asig", "a statement without an output", "none"},
    OpcodeUsage{"vdelay3", delay, "asig, xdelMilliseconds, imaxMilliseconds",
                "milliseconds! For chorus and vibrato move the time at audio rate: 12 + 2 * oscili(1, 0.5)"},
    OpcodeUsage{"comb", delay, "asig, krvt, ilpt", "krvt is the decay time"},
    OpcodeUsage{"alpass", delay, "asig, krvt, ilpt"},
    OpcodeUsage{"vcomb", delay, "asig, krvt, xlpt, imaxlpt"},

    OpcodeUsage{"grain", grain, "xamp, xpitch, xdens, kampoff, kpitchoff, kgdur, iwave, iwindow, imgdur",
                "xpitch and kpitchoff in Hz. kpitchoff only adds"},
    OpcodeUsage{"grain3", grain, "kcps, 0, kfmd, 0.5, kgdur, kdens, imaxovr, iwave, iwindow, 0, 0",
                "it has no amplitude: multiply by 0.1. imaxovr above kgdur * kdens"},
    OpcodeUsage{"syncgrain", grain, "kamp, kdens, kpitch, kgrsize, kprate, iwave, iwindow, iolaps",
                "kpitch is iFreq * tablesize / sr. At most 15 grains for each second"},
    OpcodeUsage{"fof", grain, "xamp, xfund, xform, 0, kband, kris, kdur, kdec, iolaps, -1, irise, itotdur",
                "voice formants. iolaps 200, irise is a table that goes from 0 to 1, itotdur is iDur + "
                "release + kdur"},
    OpcodeUsage{"fog", grain,
                "xamp, xdens, xtrans, aphs, 0, kband, kris, kdur, kdec, iolaps, iwave, irise, itotdur",
                "xtrans is iFreq * 1024 / sr for a table of 1024 points. aphs random from 0 to 1. The rest "
                "as in fof"},

    OpcodeUsage{"pluck", physicalModel, "kamp, kcps, icps, 0, 1", "string. Put dcblock after it"},
    OpcodeUsage{"wgpluck2", physicalModel, "iplk, kamp, icps, kpick, krefl",
                "string up to MIDI 72. iplk and kpick 0.1 to 0.5, krefl 0.05 is bright and long, 0.5 is dark "
                "and short. Above 0.5 it is out of tune"},
    OpcodeUsage{"wgflute", physicalModel, "kamp, kfreq, 0.34, iatt, idetk, kbreath, kvibf, kvamp, -1, 20",
                "for MIDI 60 and above. Always write 0.34 and -1, 20, and keep kbreath at 0 until 0.1 s "
                "after the attack, or the pitch is wrong: kbreath linseg 0, iatt + 0.1, 0, 0.1, 0.1, 1, 0.1. "
                "kvamp changes the level, 0.05 to 0.2"},
    OpcodeUsage{"wgclar", physicalModel, "kamp, kfreq, -0.3, iatt, idetk, kbreath, kvibf, kvamp",
                "also for low notes. kamp from 0.5 to 0.7, iatt and idetk 0.05 to 0.1, kbreath 0.05 to 0.3"},
    OpcodeUsage{"wgbow", physicalModel, "kamp, kfreq, kpres, 0.127, kvibf, kvamp",
                "kfreq must be sr / (sr / iFreq + 1), or high notes are sharp. kamp from 0.3 to 0.6, kpres "
                "0.5 to 2. kvamp 0.008 is a normal vibrato"},
    OpcodeUsage{"marimba", physicalModel, "iamp, ifreq, ihard, ipos, istrike, 5, 0, -1, 0.01, 0.1, 0.1",
                "rings 0.12 s. iamp up to 1, the peak is up to 3 * iamp. ipos 0.2 to 0.8. istrike is "
                "ftgenonce 0, 0, 256, 7, 0, 4, 1, 4, 0, 248, 0"},
    OpcodeUsage{
        "vibes", physicalModel, "iamp, ifreq, ihard, ipos, istrike, kvibf, kvamp, -1, 0.01",
        "rings 0.9 s. The peak is 3 * iamp. istrike is ftgenonce 0, 0, 256, 7, 0, 32, 1, 32, 0, 192, 0"},
    OpcodeUsage{
        "shaker", physicalModel, "kamp, kfreq, kbeans, kdamp, itimes",
        "kfreq 1000 to 10000, kbeans 8 to 64, kdamp 0.99. itimes 1 is one short shake, 100 fills the note"},
    OpcodeUsage{"cabasa", physicalModel, "iamp, 0.01 [, inum] [, idamp]", "inum 100, idamp 0.5 to 0.95"},
    OpcodeUsage{"crunch", physicalModel, "iamp, 0.01 [, inum] [, idamp]", "inum 7, idamp 0.5 to 0.95"},
    OpcodeUsage{"sekere", physicalModel, "iamp, 0.01 [, inum] [, idamp]", "inum 64, idamp 0.5 to 0.95"},
    OpcodeUsage{"stix", physicalModel, "iamp, 0.01 [, inum] [, idamp]", "inum 30"},
    OpcodeUsage{"guiro", physicalModel, "iamp, 0.01", "0.15 s long"},
    OpcodeUsage{"tambourine", physicalModel, "iamp, 0.01 [, inum] [, idamp]", "inum 32, idamp 0.3 to 0.7"},
    OpcodeUsage{"bamboo", physicalModel, "iamp, 0.01 [, inum] [, idamp]", "inum 1 to 8, idamp 0.01 to 0.04"},
    OpcodeUsage{"dripwater", physicalModel, "iamp, 0.01, 10, idamp", "idamp 1.7 to 1.8"},
    OpcodeUsage{"sleighbells", physicalModel, "iamp, 0.01 [, inum] [, idamp]", "inum 32, idamp 0.1 to 0.25"},

    OpcodeUsage{"ftgenonce", table, "0, 0, isize, igen, iarg1 [, iarg2 ...]", "plain numbers only", "i"},
    OpcodeUsage{
        "table", table, "xndx, ifn [, ixmode]",
        "with ixmode 1, xndx goes from 0 to 1 over the complete table. For a list of values leave ixmode out",
        "the rate of xndx"},
    OpcodeUsage{"tablei", table, "xndx, ifn [, ixmode]", "the same, with interpolation", "the rate of xndx"},

    OpcodeUsage{"a", math, "ksig", "k to audio, smooth", "a"},
    OpcodeUsage{"k", math, "asig", "audio to k", "k"},
    OpcodeUsage{"pow", math, "xbase, kexponent", {}, "the rate of xbase"},
    OpcodeUsage{"semitone", math, "xsemitones", "a ratio: iFreq * semitone(7)", "the rate of the argument"},
    OpcodeUsage{"cent", math, "xcents", "a ratio", "the rate of the argument"},
    OpcodeUsage{"octave", math, "xoctaves", "a ratio", "the rate of the argument"},
    OpcodeUsage{"ampdb", math, "xdecibels", "-6 is 0.5", "the rate of the argument"},
    OpcodeUsage{"cpsmidinn", math, "knote", "MIDI number to Hz", "i or k"},
    OpcodeUsage{"min", math, "x1, x2", "audio needs audio in all arguments: a(3)",
                "the rate of the arguments"},
    OpcodeUsage{"max", math, "x1, x2", "the same rule", "the rate of the arguments"},
    OpcodeUsage{"abs", math, "xsig"},
    OpcodeUsage{"ceil", math, "xsig"},
    OpcodeUsage{"floor", math, "xsig"},
    OpcodeUsage{"int", math, "xsig"},
    OpcodeUsage{"frac", math, "xsig"},
    OpcodeUsage{"round", math, "xsig"},
    OpcodeUsage{"sqrt", math, "xsig"},
    OpcodeUsage{"exp", math, "xsig"},
    OpcodeUsage{"log", math, "xsig"},
    OpcodeUsage{"log10", math, "xsig"},
    OpcodeUsage{"log2", math, "xsig"},
    OpcodeUsage{"sin", math, "xsig"},
    OpcodeUsage{"cos", math, "xsig"},
    OpcodeUsage{"tan", math, "xsig"},
    OpcodeUsage{"tanh", math, "xsig"},
    OpcodeUsage{"taninv", math, "xsig"},
    OpcodeUsage{"sinh", math, "xsig"},
    OpcodeUsage{"cosh", math, "xsig"},
    OpcodeUsage{"signum", math, "xsig"},
    OpcodeUsage{"dbamp", math, "ksig", "amplitude to dB", "i or k"},
};

} // namespace

std::span<const OpcodeUsage> opcodeUsages() {
    return kUsages;
}

} // namespace octet::csound
