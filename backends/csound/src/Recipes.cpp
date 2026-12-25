#include "ReferenceText.h"
#include <utility>

namespace octet::csound {
namespace {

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
            makePart("Synth", R"(kenv linsegr 0, 0.005, 1, iK2, 0.3, 0.2, 0
asig vco2 0.6 * iVel, iFreq
kcut limit kK1 * (1 + 2 * iVel), 40, 16000
asig moogladder asig, kcut, kK4
aL = asig * kenv
aR = asig * kenv)",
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
a1 grain 0.1 * iVel, iFreq, kK2, 0.05 * iVel, kscatter, kK1, iwave, iwindow, 0.4
a2 grain 0.1 * iVel, iFreq * 1.003, kK2, 0.05 * iVel, kscatter, kK1, iwave, iwindow, 0.4
aL = (a1 + a2 * 0.4) * kenv * 2
aR = (a2 + a1 * 0.4) * kenv * 2)",
                     R"(aL butterlp aL, kK4
aR butterlp aR, kK4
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
kjump randomh 0, 3, 12
kratio = (kjump < 1 ? 1 : (kjump < 2 ? 1.5 : 2))
a1 mode adrop, iFreq * 2 * kratio, 20 + kK2 * 300
a2 mode adrop, iFreq * 5.4, 20 + kK2 * 100
asig = (a1 + a2 * kK3) * kenv * 0.6
aL, aR pan2 asig, 0.3 + kjump * 0.13)",
                     R"(aWL, aWR reverbsc aL, aR, 0.88, 9000
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Density", 2, 60, 14, ""), knob("Ring", 0, 1, 0.4, "%"),
                      knob("Glass", 0, 1, 0.4, "%"), knob("Space", 0, 0.8, 0.35, "%")},
                     phrase(1.75))};
}

Recipe blown() {
    return {"Blown: a flute model with breath, vibrato and a moving tone.",
            makePart("Flute", R"(kenv linsegr 0, 0.06, 1, 0.15, 0
kvib linseg 0, 0.4, 1, 1, 1
asig wgflute 0.5 * iVel, iFreq, kK1, 0.06, 0.1, kK2, 5.2, kK3 * kvib
asig dcblock asig
asig butterlp asig, 5000
aL = asig * kenv
aR = asig * kenv)",
                     R"(aWL, aWR reverbsc aL, aR, 0.8, 7000
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Jet", 0.2, 0.42, 0.3, ""), knob("Breath", 0.02, 0.4, 0.12, "%"),
                      knob("Vibrato", 0, 0.2, 0.05, "%"), knob("Room", 0, 0.8, 0.25, "%")},
                     phrase(1.6))};
}

Recipe bowed() {
    return {"Bowed: a string model with bow pressure, and two resonators for the wooden body.",
            makePart("Bowed string", R"(kenv linsegr 0, 0.12, 1, 0.25, 0
kvib linseg 0, 0.5, 1, 1, 1
asig wgbow 0.4 * iVel, iFreq, kK1, 0.127, 5, 0.008 * kvib
asig dcblock asig
abody1 butterbp asig, 290, 80
abody2 butterbp asig, 580, 140
asig butterlp asig + (abody1 + abody2) * kK2, kK3
aL = asig * kenv
aR = asig * kenv)",
                     R"(aWL, aWR reverbsc aL, aR, 0.82, 6500
aL = aL + aWL * kK4
aR = aR + aWR * kK4)",
                     {knob("Pressure", 1, 5, 3, ""), knob("Body", 0, 3, 1, "x"),
                      knob("Tone", 400, 8000, 3000, "Hz"), knob("Room", 0, 0.8, 0.25, "%")},
                     phrase(1.75))};
}

Recipe plucked() {
    return {"Plucked, with a tempo delay: a string model, and an effect that shows delayr, deltapi "
            "and delayw.",
            makePart("Plucked string", R"(p3 = iK2 + 0.1
kenv expseg 1, iK2, 0.01, 0.1, 0.001
asig pluck 0.7 * iVel, iFreq, iFreq, 0, 1
itop = (sr < 36000 ? sr * 0.45 : 16000)
kbright limit kK1 * (0.4 + iVel), 60, itop
asig butterlp asig, kbright
aL = asig * kenv
aR = asig * kenv)",
                     R"(ktime port kBeat * 0.75, 0.05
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
    return {subtractive(), handDrum(), grainPad(), grainSparks(), blown(), bowed(), plucked()};
}

} // namespace octet::csound
