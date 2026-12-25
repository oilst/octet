#include "ReferenceText.h"
#include <utility>

namespace octet::csound {
namespace {

// A model copies the recipes. So a cutoff that moves uses zdf_2pole: with a butter filter, a fast knob clicks
// (F6).

Knob knob(std::string label, double min, double max, double value, std::string unit) {
    return {std::move(label), min, max, value, value, std::move(unit)};
}

Part makePart(std::string title, std::string voice, std::string fx, std::array<Knob, kKnobCount> knobs,
              std::vector<Note> notes, bool pitched = true) {
    Part part;
    part.title = std::move(title);
    part.pitched = pitched;
    part.code = {{"voice", std::move(voice)}, {"fx", std::move(fx)}};
    part.knobs = std::move(knobs);
    part.notes = std::move(notes);
    part.bars = 2;
    part.steps = part.bars * kStepsPerBar;
    part.scale = {0, ScaleType::minor};
    return part;
}

std::vector<Note> phrase(double duration) {
    return {{0.0, duration, 60, 0.9},
            {2.0, duration, 63, 0.7},
            {4.0, duration, 67, 0.8},
            {6.0, duration, 65, 0.6}};
}

Recipe subtractive() {
    return {"Subtractive synth: an oscillator, a filter that follows the velocity, and a reverb.",
            makePart("Synth", R"(aenv linsegr 0, 0.005, 1, iK2, 0.3, 0.2, 0
asig vco2 0.6 * iVel, iFreq
kcut limit kK1 * (1 + 2 * iVel), 40, 16000
asig moogladder asig, kcut, kK4
aL = asig * aenv
aR = asig * aenv)",
                     R"(aWL, aWR reverbsc aL, aR, 0.8, 9000
aL = aL + aWL * kK3
aR = aR + aWR * kK3)",
                     {knob("Cutoff", 150, 4000, 700, "Hz"), knob("Decay", 0.05, 1, 0.3, "s"),
                      knob("Room", 0, 0.7, 0.2, "%"), knob("Reso", 0, 0.9, 0.3, "%")},
                     phrase(1.0))};
}

Recipe handDrum() {
    return {"Organic hand drum: a short, soft noise burst strikes three tuned resonators with a falling "
            "pitch.",
            makePart("Hand drum", R"(iF = iFreq * 0.5 * iK2
p3 = 0.25 + iK1
kex expseg 1, 0.005, 0.001, 1, 0.001
anz rand iVel
aex butterlp anz * kex, 400 + 6000 * iK3
kbend expseg 1.12, 0.03, 1, 1, 1
a1 mode aex, iF * kbend, 18 + 60 * iK1
a2 mode aex, iF * 1.59, 12 + 30 * iK1
a3 mode aex, iF * 2.14, 8 + 20 * iK1
asig = (a1 + a2 * 0.45 + a3 * 0.2) * 0.25
aL, aR pan2 asig, 0.5)",
                     R"(aWL, aWR reverbsc aL, aR, 0.6, 6000
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Decay", 0.05, 1.5, 0.4, "s"), knob("Tune", 0.6, 1.6, 1, "x"),
                      knob("Stick", 0, 1, 0.3, "%"), knob("Room", 0, 0.6, 0.1, "%")},
                     {{0.0, 0.25, 48, 1.0},
                      {0.75, 0.25, 55, 0.5},
                      {1.5, 0.25, 52, 0.8},
                      {2.5, 0.25, 48, 0.9},
                      {3.0, 0.25, 60, 0.4},
                      {4.0, 0.25, 48, 1.0},
                      {5.5, 0.25, 55, 0.7}},
                     false)};
}

Recipe grainPad() {
    return {"Granular pad: overlapping grains from a wavetable. The voice makes the wave (GEN 10) and the "
            "grain window (GEN 20).",
            makePart("Grain pad", R"(iwave ftgenonce 0, 0, 8192, 10, 1, 0.5, 0.3, 0.25, 0.12
iwindow ftgenonce 0, 0, 8192, 20, 2, 1
kenv linsegr 0, 0.3, 1, 1, 0
kscatter = iFreq * kK3
a1 grain 0.1 * iVel, iFreq - kscatter * 0.5, kK2, 0.05 * iVel, kscatter, kK1, iwave, iwindow, 0.4
a2 grain 0.1 * iVel, iFreq * 1.003 - kscatter * 0.5, kK2, 0.05 * iVel, kscatter, kK1, iwave, iwindow, 0.4
aL = (a1 + a2 * 0.4) * kenv * 2
aR = (a2 + a1 * 0.4) * kenv * 2)",
                     R"(aL zdf_2pole aL, kK4, 0.7071
aR zdf_2pole aR, kK4, 0.7071
aWL, aWR reverbsc aL, aR, 0.85, 7000
aL = aL * 0.8 + aWL * 0.4
aR = aR * 0.8 + aWR * 0.4)",
                     {knob("Grain size", 0.01, 0.3, 0.09, "s"), knob("Density", 4, 60, 24, ""),
                      knob("Scatter", 0, 0.5, 0.01, "x"), knob("Tone", 300, 9000, 3500, "Hz")},
                     {{0.0, 3.5, 60, 0.8}, {0.0, 3.5, 67, 0.7}, {4.0, 3.5, 58, 0.8}, {4.0, 3.5, 65, 0.7}})};
}

Recipe grainSparks() {
    return {"Granular sparks: random impulses strike tuned resonators, so each grain is a small bell or "
            "drop.",
            makePart("Sparks", R"(kenv linsegr 0, 0.05, 1, 0.8, 0
adrop dust iVel, kK1
kjump randomh 0, 3, 12, 3
kratio = (kjump < 1 ? 1 : (kjump < 2 ? 1.5 : 2))
a1 mode adrop, iFreq * 2 * kratio, 20 + kK2 * 300
a2 mode adrop, iFreq * 5.4, 20 + kK2 * 100
asig = (a1 + a2 * kK3) * kenv * 0.6
aL, aR pan2 asig, 0.3 + portk(kjump, 0.02, 1) * 0.13)",
                     R"(aWL, aWR reverbsc aL, aR, 0.88, 9000
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Density", 2, 60, 14, ""), knob("Ring", 0, 1, 0.4, "%"),
                      knob("Glass", 0, 1, 0.4, "%"), knob("Space", 0, 0.8, 0.35, "%")},
                     phrase(1.75))};
}

Recipe blown() {
    return {"Blown: a flute model. The breath is a separate noise, and the vibrato starts after the attack.",
            makePart("Flute", R"(kvib linseg 0, 0.3, 1, 1, 1
kfreq = iFreq * (1 + 0.02 * kK2 * kvib * lfo(1, 5.2))
asig wgflute 0.5 * iVel, kfreq, 0.34, 0.06, 0.1, 0, 5, 0, -1, 20
asig dcblock asig
aenv linseg 0, 0.03, 1, 0.1, 0.4, p3, 0.4
aend linseg 1, p3 - 0.05, 1, 0.05, 0
anz noise iVel, 0
anz butterbp anz, iFreq * 2, iFreq * 2
asig zdf_2pole asig + anz * aenv * aend * kK1, kK3, 0.7071
aL = asig
aR = asig)",
                     R"(aWL, aWR reverbsc aL, aR, 0.8, 7000
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Breath", 0, 1, 0.15, "%"), knob("Vibrato", 0, 1, 0.3, "%"),
                      knob("Tone", 500, 8000, 4000, "Hz"), knob("Room", 0, 0.8, 0.25, "%")},
                     {{0.0, 1.6, 72, 0.9}, {2.0, 1.6, 75, 0.7}, {4.0, 1.6, 79, 0.8}, {6.0, 1.6, 77, 0.6}})};
}

Recipe bowed() {
    return {"Bowed: a string model with a corrected pitch, and two resonators for the wooden body.",
            makePart("Bowed string", R"(aenv linseg 0, 0.12, 1, iDur, 1
kvib linseg 0, 0.3, 0, 0.4, 1, 1, 1
iF = sr / (sr / iFreq + 1)
asig wgbow 0.5, iF, kK1, 0.127, 5, 0.008 * kvib
asig dcblock asig
abody1 butterbp asig, 290, 80
abody2 butterbp asig, 580, 140
asig zdf_2pole asig + (abody1 + abody2) * kK2, kK3, 0.7071
aend linseg 1, p3 - 0.05, 1, 0.05, 0
aL = asig * aenv * aend * iVel
aR = aL)",
                     R"(aWL, aWR reverbsc aL, aR, 0.82, 6500
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Pressure", 0.5, 2, 1, ""), knob("Body", 0, 3, 1, "x"),
                      knob("Tone", 400, 8000, 3000, "Hz"), knob("Room", 0, 0.8, 0.25, "%")},
                     phrase(1.75))};
}

Recipe drumKit() {
    return {"Drum kit: the voice chooses the sound from iNote. The open hat has no p3, so its written length "
            "can choke it.",
            makePart("Kit", R"(asig = 0
khat limit kK3, 1000, sr * 0.45
if iNote == 36 then
  p3 = 0.1 + iK1
  kbend expseg 3.5, 0.03, 1.2, 0.08, 1, 1, 1
  aenv expseg 1, p3, 0.001
  asig oscili 0.6 * aenv, 48 * kbend
elseif iNote == 38 then
  p3 = 0.25
  abodyenv expseg 1, 0.12, 0.001, 1, 0.001
  asnapenv expseg 1, 0.05 + 0.15 * iK2, 0.001, 1, 0.001
  abody oscili 0.3 * abodyenv, 185
  anz noise 0.6 * iVel, 0
  anz butterbp anz * asnapenv, 3200, 3000
  asig = abody + anz
elseif iNote == 46 then
  aenv linsegr 1, 0.35, 0.05, 0.01, 0
  anz noise 0.4, 0
  asig zdf_2pole anz * aenv, khat, 0.7071, 1
else
  p3 = 0.06
  aenv expseg 1, p3, 0.001
  anz noise 0.4, 0
  asig zdf_2pole anz * aenv, khat, 0.7071, 1
endif
aL = asig * iVel
aR = aL)",
                     R"(aWL, aWR reverbsc aL, aR, 0.5, 6000
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Kick", 0.1, 0.8, 0.3, "s"), knob("Snap", 0, 1, 0.4, "%"),
                      knob("Hats", 3000, 12000, 7000, "Hz"), knob("Room", 0, 0.6, 0.08, "%")},
                     {{0.0, 0.25, 36, 1.0},
                      {0.5, 0.25, 42, 0.5},
                      {1.0, 0.25, 38, 0.9},
                      {1.5, 0.5, 46, 0.6},
                      {2.0, 0.25, 42, 0.5},
                      {2.5, 0.25, 36, 0.8},
                      {3.0, 0.25, 38, 0.95},
                      {3.75, 0.25, 38, 0.25}},
                     false)};
}

Recipe monoGlide() {
    return {
        "Mono synth with glide: the voice sends only pitch and velocity, and fx is the synth. The notes must "
        "not overlap. Each note glides from the note before it. Touching notes have no new attack: end a "
        "note "
        "0.1 beat early if the next note needs one.",
        makePart("Glide", R"(aL = iFreq * iVel / 1000
aR = iVel)",
                 R"(kvel = k(aR)
kfreq init 100
kfreq = (kvel > 0 ? k(aL) * 1000 / kvel : kfreq)
kglide portk kfreq, kK2, 100
kamp lagud (kvel > 0 ? 0.4 + 0.6 * kvel : 0), 0.005, 0.08
asig vco2 0.4, kglide
kenv lagud kvel, 0.01, 0.3
kcut limit kK1 * (0.3 + 2 * kenv), 40, 16000
asig lpf18 asig, kcut, kK3, kK4
aL = asig * a(kamp)
aR = aL)",
                 {knob("Cutoff", 150, 4000, 900, "Hz"), knob("Glide", 0.002, 0.15, 0.03, "s"),
                  knob("Reso", 0, 0.9, 0.5, "%"), knob("Dirt", 0, 1, 0.1, "%")},
                 {{0.0, 0.5, 36, 0.8},
                  {0.5, 0.25, 48, 0.6},
                  {0.75, 0.5, 39, 1.0},
                  {1.5, 0.25, 36, 0.7},
                  {2.0, 0.75, 43, 0.8},
                  {2.75, 0.25, 36, 0.5}})};
}

Recipe noiseTexture() {
    return {"Noise texture: steam with slow movement, and small drops. One long note.",
            makePart("Steam", R"(aenv linsegr 0, 0.8, 1, 0.8, 0
kmove jspline 1, 0.2, 0.8
kmove limit 0.6 + 0.4 * kmove, 0.1, 1
kcut = kK1 * (0.5 + kmove)
a1 noise 1, 0
a2 noise 1, 0
a1 zdf_2pole a1, kcut, 1.67, 3
a2 zdf_2pole a2, kcut * 1.1, 1.83, 3
adrop dust2 1.5 * kK2, kK3
aring mode adrop, 1800, 12
aL = (a1 * kmove + aring) * aenv * iVel
aR = (a2 * kmove + aring * 0.7) * aenv * iVel)",
                     R"(aWL, aWR reverbsc aL, aR, 0.7, 6000
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Tone", 300, 5000, 1500, "Hz"), knob("Drops", 0, 1, 0.5, "%"),
                      knob("Rate", 1, 40, 8, ""), knob("Room", 0, 0.8, 0.2, "%")},
                     {{0.0, 8.0, 60, 0.8}}, false)};
}

Recipe plucked() {
    return {"Plucked, with a tempo delay: a string model, and an effect that shows delayr, deltapi "
            "and delayw.",
            makePart("Plucked string", R"(p3 = iK2 + 0.1
kenv expseg 1, iK2, 0.01, 0.1, 0.001
asig pluck 0.7 * iVel, iFreq, iFreq, 0, 1
asig dcblock asig
itop = (sr < 36000 ? sr * 0.45 : 16000)
kbright limit kK1 * (0.4 + iVel), 60, itop
asig zdf_2pole asig, kbright, 0.7071
aL = asig * kenv
aR = asig * kenv)",
                     R"(ktime portk kBeat * 0.75, 0.05, 0.4
adum delayr 3
atap deltapi ktime
delayw (aL + aR) * 0.5 + atap * kK4
aL = aL + atap * kK3
aR = aR + atap * kK3)",
                     {knob("Bright", 300, 9000, 2500, "Hz"), knob("Decay", 0.1, 3, 1, "s"),
                      knob("Echo", 0, 0.9, 0.35, "%"), knob("Repeats", 0, 0.85, 0.4, "%")},
                     phrase(0.5))};
}

Recipe dubChord() {
    return {"Dub techno chord: syn_chord with one detuned chord for each side, a filter with a short "
            "envelope, a dark echo that changes sides, and fx_space.",
            makePart("Dub chord", R"(p3 = iK2 + 0.05
kenv expseg 0.001, 0.004, 1, iK2, 0.001, 1, 0.001
kopen expseg 1, 0.3, 0.05, 1, 0.05
a1 syn_chord 0.8 * iVel, iFreq * 1.003, 5, 0.4, 0.38
a2 syn_chord 0.8 * iVel, iFreq * 0.997, 5, 0.4, 0.38
kcut limit kK1 * octave(1.8 * iVel * kopen), 60, 16000
a1 zdf_2pole a1 * kenv, kcut, 0.6
a2 zdf_2pole a2 * kenv, kcut, 0.6
a1 zdf_2pole a1, kcut, 1.6
a2 zdf_2pole a2, kcut * 1.05, 1.6
aL = tanh(a1 * 3) * 0.7
aR = tanh(a2 * 3) * 0.7)",
                     R"(aL butterhp aL, 150
aR butterhp aR, 150
ktime portk kBeat * 0.75, 0.05, 0.4
kwow lfo 0.0012, 0.4
aER init 0
adum delayr 2
aEL deltapi ktime + 0.002 + kwow
aEL butterlp aEL, 2400
delayw aL * 0.8 + aR * 0.3 + aER * kK3
adum delayr 2
aER deltapi ktime + 0.002 - kwow
aER butterlp aER, 2000
aER butterhp aER, 260
delayw aEL * kK3
aSL, aSR fx_space aL * 0.4 + aEL * 0.8, aR * 0.4 + aER * 0.8, 0.7, 0.9, 0.5
aL = aL + aEL * 0.7 + aSL * kK4
aR = aR + aER * 0.7 + aSR * kK4)",
                     {knob("Cutoff", 200, 4000, 900, "Hz"), knob("Decay", 0.2, 3, 1.2, "s"),
                      knob("Echo", 0, 0.9, 0.7, "%"), knob("Space", 0, 1, 0.45, "%")},
                     {{0.5, 0.25, 45, 0.9},
                      {3.25, 0.25, 45, 0.55},
                      {4.5, 0.25, 45, 0.9},
                      {5.25, 0.25, 45, 0.5}})};
}

Recipe mallet() {
    return {"Mallet: syn_struck with a soft mallet. p3 is the ring time, and the velocity also changes the "
            "hardness.",
            makePart("Marimba", R"(p3 = 0.3 + 1.7 * iK1
khard = kK2 * (0.6 + 0.4 * iVel)
aL, aR syn_struck 0.4 * iVel, iFreq, 0.5, khard, kK3, 0.35, 0.25 + 0.4 * iK1, 0.3
aend linseg 1, p3 - 0.05, 1, 0.05, 0
aL = aL * aend
aR = aR * aend)",
                     R"(aSL, aSR fx_space aL, aR, 0.1, 0.7, 0.6
aL = aL + aSL * kK4
aR = aR + aSR * kK4)",
                     {knob("Ring", 0, 1, 0.45, "%"), knob("Mallet", 0.1, 0.9, 0.45, ""),
                      knob("Material", 0.25, 0.7, 0.4, ""), knob("Room", 0, 0.8, 0.2, "%")},
                     {{0.0, 0.25, 60, 0.9},
                      {0.75, 0.25, 67, 0.5},
                      {1.5, 0.25, 63, 0.7},
                      {2.25, 0.25, 70, 0.5},
                      {3.0, 0.25, 65, 0.8},
                      {3.5, 0.25, 67, 0.4}})};
}

Recipe bowedGlass() {
    return {"Bowed glass: syn_bowed needs long notes. The bow speaks slowly, so the attack is short.",
            makePart("Bowed glass", R"(aenv linsegr 0, 0.05, 1, 1.5, 0
kmove jspline 0.06, 0.1, 0.4
kgeo portk kK2, 0.05, iK2
aL, aR syn_bowed 0.4 * iVel, iFreq, kK1, kgeo + kmove, kK3, 0.8, 0.3 + kmove
aL = aL * aenv
aR = aR * aenv)",
                     R"(aSL, aSR fx_space aL, aR, 0.7, 0.9, 0.6
aL = aL + aSL * kK4
aR = aR + aSR * kK4)",
                     {knob("Bow", 0.1, 1, 0.35, "%"), knob("Material", 0.2, 0.85, 0.5, ""),
                      knob("Bright", 0.1, 0.9, 0.45, "%"), knob("Space", 0, 1, 0.4, "%")},
                     {{0.0, 3.5, 60, 0.8}, {4.0, 3.5, 67, 0.7}})};
}

Recipe breath() {
    return {"Breath pipe: syn_blown in a tube. The vibrato starts late, and the breath follows the envelope.",
            makePart("Breath pipe", R"(aenv linsegr 0, 0.12, 1, 0.3, 0.8, 0.35, 0
kvib linseg 0, 0.4, 0, 0.6, 1, 1, 1
kfreq = iFreq * semitone(0.25 * kvib * lfo(1, 4.8))
aL, aR syn_blown 0.4 * iVel, kfreq, kK2, 0.4, kK1 * (0.7 + 0.3 * kvib), 0.25, kK3, 0.85, 0.3
aL = aL * aenv
aR = aR * aenv)",
                     R"(aSL, aSR fx_space aL, aR, 0.55, 0.85, 0.5
aL = aL + aSL * kK4
aR = aR + aSR * kK4)",
                     {knob("Air", 0.15, 0.8, 0.35, "%"), knob("Reed", 0, 1, 0.6, "%"),
                      knob("Bright", 0.1, 0.8, 0.35, "%"), knob("Space", 0, 1, 0.35, "%")},
                     {{0.0, 1.8, 60, 0.8}, {2.0, 1.8, 63, 0.7}, {4.0, 2.8, 67, 0.9}, {7.0, 0.9, 65, 0.6}})};
}

Recipe cloudPad() {
    return {"Cloud pad: syn_strings into fx_grains, one octave higher, then fx_space. The dry sound stays.",
            makePart("Cloud pad", R"(aenv linsegr 0, 0.6, 1, 1.5, 0
kmove lfo 0.08, 0.13
aL, aR syn_strings 0.4 * iVel, iFreq, 5, kK1 + kmove, 0.25 + kmove
aL = aL * aenv
aR = aR * aenv)",
                     R"(aGL, aGR fx_grains aL, aR, 0.3, kK2, 12, 0.65, 0.6, 0.7, 0.3, 0
aGL = aGL * kK3
aGR = aGR * kK3
aSL, aSR fx_space aL * 0.5 + aGL, aR * 0.5 + aGR, 0.65, 0.9, 0.5
aL = aL * 0.7 + aGL * 0.4 + aSL * kK4
aR = aR * 0.7 + aGR * 0.4 + aSR * kK4)",
                     {knob("Tone", 0.05, 0.6, 0.2, ""), knob("Grain size", 0.1, 0.9, 0.6, ""),
                      knob("Shimmer", 0, 1, 0.4, "%"), knob("Space", 0, 1, 0.5, "%")},
                     {{0.0, 3.8, 48, 0.8}, {4.0, 3.8, 53, 0.7}})};
}

Recipe machineDrums() {
    return {"Drum machine: syn_kick, syn_snare and syn_hat, one for each iNote. The drums have their own "
            "envelopes, so p3 is only the ring time.",
            makePart("Machine", R"(asig = 0
if iNote == 36 then
  p3 = 0.6
  asig syn_kick 0.6 * iVel, 48, 0.3, 0.6, iK1
elseif iNote == 38 then
  p3 = 0.5
  asig syn_snare 0.4 * iVel, 185, iK2, 0.5, 0.5
elseif iNote == 46 then
  p3 = 0.5
  asig syn_hat 0.4 * iVel, 400, 0.7, kK3, 0.62
else
  p3 = 0.15
  asig syn_hat 0.4 * iVel, 400, 0.7, kK3, 0.28
endif
aend linseg 1, p3 - 0.03, 1, 0.03, 0
aL = asig * aend
aR = aL)",
                     R"(aSL, aSR fx_space aL, aR, 0.05, 0.6, 0.5
aL = aL + aSL * kK4
aR = aR + aSR * kK4)",
                     {knob("Kick decay", 0.3, 0.75, 0.55, ""), knob("Snap", 0.1, 0.95, 0.6, "%"),
                      knob("Hat tone", 0.6, 0.95, 0.8, ""), knob("Room", 0, 0.6, 0.1, "%")},
                     {{0.0, 0.25, 36, 1.0},
                      {0.5, 0.25, 46, 0.6},
                      {1.0, 0.25, 36, 0.9},
                      {1.0, 0.25, 38, 0.8},
                      {1.5, 0.25, 46, 0.7},
                      {1.75, 0.25, 42, 0.4},
                      {2.0, 0.25, 36, 1.0},
                      {2.5, 0.25, 46, 0.6},
                      {3.0, 0.25, 36, 0.9},
                      {3.0, 0.25, 38, 0.85},
                      {3.25, 0.25, 42, 0.35},
                      {3.5, 0.25, 46, 0.7}},
                     false)};
}

Recipe gatedFm() {
    return {"FM pluck: syn_fm sounds all the time, and lpgate makes the soft pluck. The velocity changes the "
            "brightness.",
            makePart("FM pluck", R"(p3 = 2 * iK2 + 0.1
kindex expseg 1, 0.4 * iK2, 0.3, 1, 0.3
asig syn_fm 0.5 * iVel, iFreq, 2, kK1 * (0.5 + iVel) * kindex, 0
asig lpgate asig, iK2, kK3
aL = asig
aR = asig)",
                     R"(ktime portk kBeat * 0.75, 0.05, 0.4
adum delayr 2
atap deltapi ktime
atap butterlp atap, 3000
delayw (aL + aR) * 0.5 + atap * 0.45
aL = aL + atap * kK4
aR = aR + atap * kK4 * 0.7)",
                     {knob("Index", 0.05, 0.8, 0.4, "%"), knob("Decay", 0.1, 2, 0.6, "s"),
                      knob("Colour", 0, 1, 0.5, "%"), knob("Echo", 0, 0.9, 0.35, "%")},
                     phrase(0.5))};
}

Recipe pluckedHalo() {
    return {"Plucked strings with a halo: syn_pluck in voice, and in fx the eight strings of res_strings "
            "ring "
            "with it.",
            makePart("String halo", R"(p3 = 0.5 + 3 * iK2
aL syn_pluck 0.5 * iVel, iFreq, 0.25, kK1 * (0.6 + 0.4 * iVel), 0.35 + 0.3 * iK2
aend linseg 1, p3 - 0.1, 1, 0.1, 0
aL = aL * aend
aR = aL)",
                     R"(aHL, aHR res_strings (aL + aR) * 0.15, 130.8, 1, kK3, 0.6, 0.3
khalo portk kK4, 0.02, 0.35
aL = aL + aHL * khalo
aR = aR + aHR * khalo)",
                     {knob("Pick", 0.2, 0.95, 0.55, "%"), knob("Ring", 0, 1, 0.5, "%"),
                      knob("Halo tone", 0.1, 0.8, 0.4, "%"), knob("Halo", 0, 1, 0.35, "%")},
                     phrase(0.5))};
}

Recipe talkingBass() {
    return {"Talking bass: syn_vowel, with a vowel that moves in each note.",
            makePart("Talking bass", R"(aenv linsegr 0, 0.01, 1, iK3, 0.6, 0.08, 0
kmove linseg 0, 0.05, 0, iK3, 1, 1, 1
kvowel limit kK1 + kK2 * kmove, 0, 1
asig syn_vowel 0.5 * iVel, iFreq, kvowel, 0.35, 0.2
asub oscili 0.25 * iVel, iFreq
aL = (asig + asub) * aenv
aR = aL)",
                     R"(aL = tanh(aL * kK4) * 0.5
aR = tanh(aR * kK4) * 0.5)",
                     {knob("Vowel", 0, 1, 0.2, "%"), knob("Move", 0, 1, 0.5, "%"),
                      knob("Speed", 0.05, 0.6, 0.2, "s"), knob("Drive", 1, 8, 2, "x")},
                     {{0.0, 0.75, 36, 0.9},
                      {1.0, 0.25, 36, 0.6},
                      {1.5, 0.5, 39, 0.8},
                      {2.5, 0.75, 34, 0.9},
                      {3.5, 0.25, 36, 0.5}})};
}

Recipe rain() {
    return {"Rain: syn_dust makes the drops, one pitch range for each side, and syn_noise the air behind "
            "them.",
            makePart("Rain", R"(aenv linsegr 0, 1, 1, 1.5, 0
kslow jspline 0.3, 0.1, 0.5
a1 syn_dust 0.5, 2200, kK1, 0.5, kK2
a2 syn_dust 0.5, 3100, kK1, 0.5, kK2
a3 syn_noise 0.2, 900 * octave(kslow), 1, 0.4, 0.1
a4 syn_noise 0.2, 1100 * octave(-kslow), 1, 0.4, 0.1
aL = (a1 + a2 * 0.3 + a3 * kK3) * aenv * iVel
aR = (a2 + a1 * 0.3 + a4 * kK3) * aenv * iVel)",
                     R"(aSL, aSR fx_space aL, aR, 0.4, 0.8, 0.4
aL = aL + aSL * kK4
aR = aR + aSR * kK4)",
                     {knob("Drops", 0.3, 0.9, 0.6, "%"), knob("Drop ring", 0.4, 0.85, 0.6, "%"),
                      knob("Air", 0, 2, 0.6, "x"), knob("Space", 0, 1, 0.25, "%")},
                     {{0.0, 8.0, 60, 0.8}}, false)};
}

Recipe smear() {
    return {"Smeared waves: syn_wave with slow movement into fx_spectral.",
            makePart("Smear", R"(aenv linsegr 0, 0.8, 1, 1.5, 0
kx jspline 0.3, 0.05, 0.3
ky jspline 0.3, 0.05, 0.3
a1 syn_wave 0.4 * iVel, iFreq * 1.003, kK1, 0.5 + kx, 0.5 + ky
a2 syn_wave 0.4 * iVel, iFreq * 0.997, kK1, 0.5 - kx, 0.5 + ky
aL = a1 * aenv
aR = a2 * aenv)",
                     R"(aWL, aWR fx_spectral aL, aR, 0.2, 0, 0, kK3, 0, 0
aL = aL * (1 - kK2) + aWL * kK2
aR = aR * (1 - kK2) + aWR * kK2
aL zdf_2pole aL, kK4, 0.7071
aR zdf_2pole aR, kK4, 0.7071)",
                     {knob("Wave", 0, 1, 0.4, "%"), knob("Smear", 0, 1, 0.6, "%"),
                      knob("Blur", 0, 0.95, 0.6, "%"), knob("Tone", 300, 9000, 3500, "Hz")},
                     {{0.0, 3.8, 48, 0.8}, {0.0, 3.8, 55, 0.7}, {4.0, 3.8, 51, 0.8}, {4.0, 3.8, 58, 0.7}})};
}

/// A recipe that shows a sound module.
Recipe withModules(Recipe recipe) {
    recipe.usesModules = true;
    return recipe;
}

} // namespace

std::vector<Recipe> referenceRecipes() {
    return {subtractive(),
            monoGlide(),
            drumKit(),
            handDrum(),
            noiseTexture(),
            grainPad(),
            grainSparks(),
            blown(),
            bowed(),
            plucked(),
            withModules(dubChord()),
            withModules(cloudPad()),
            withModules(mallet()),
            withModules(bowedGlass()),
            withModules(breath()),
            withModules(machineDrums()),
            withModules(gatedFm()),
            withModules(pluckedHalo()),
            withModules(talkingBass()),
            withModules(rain()),
            withModules(smear())};
}

} // namespace octet::csound
