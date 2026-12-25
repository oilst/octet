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

} // namespace

std::vector<Recipe> referenceRecipes() {
    return {subtractive(), monoGlide(),   drumKit(), handDrum(), noiseTexture(),
            grainPad(),    grainSparks(), blown(),   bowed(),    plucked()};
}

} // namespace octet::csound
