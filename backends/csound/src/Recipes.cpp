#include "ReferenceText.h"
#include <utility>

namespace octet::csound {
namespace {

// A model copies these examples. So a cutoff that moves uses zdf_2pole: with a butter filter, a fast knob
// clicks (F6).

Knob knob(std::string label, double min, double max, double value, std::string unit) {
    return {std::move(label), min, max, value, value, std::move(unit)};
}

Part makePart(std::string title, std::string voice, std::string fx, KnobList knobs,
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

// --- the recipes with 16 knobs (F7) ---

Recipe drumKit() {
    return {"Drum kit: the voice chooses the sound from iNote. The open hat has no p3, so its written "
            "length can "
            "choke it. The filter follows the level in fx.",
            makePart("Kit", R"(asig = 0
if iNote == 36 then
  p3 = 0.05 + iK5
  kbend expseg 1 + 5 * iK2, 0.01 + iK8, 1, 1, 1
  aenv expseg 1, p3, 0.001
  asig oscili 0.6 * aenv, 48 * kK1 * kbend
elseif iNote == 38 || iNote == 39 then
  p3 = 0.05 + iK6
  aenv expseg 1, p3, 0.001
  abody oscili 0.3 * aenv, 185 * kK1 * (iNote == 38 ? 1 : 3)
  anz noise 0.7 * iVel, 0
  anz zdf_2pole anz * aenv, 3200 * kK1, 1.07, 3
  asig = abody * (1 - 0.7 * kK3) + anz * kK3
else
  if iNote == 46 then
    aenv linsegr 1, 0.1 + 2 * iK7, 0.05, 0.02, 0
  else
    p3 = 0.02 + iK7
    aenv expseg 1, p3, 0.001
  endif
  anz noise 0.4, 0
  am1 vco2 0.25, 3170 * kK1, 10
  am2 vco2 0.25, 4530 * kK1, 10
  ametal = am1 * am2 * 4
  asig = butterhp(anz * (1 - kK4) + ametal * kK4, 6500) * aenv
endif
aL = asig * iVel
aR = aL)",
                     R"(asum = aL + aR
aenv follow2 asum, 0.003, 0.12
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * (1 + 4 * kK15 * k(aenv)), 60, itop
aL K35_lpf aL, kcut, 1 + 8 * kK14
aR = aL
aL zdf_2pole aL, kK16, 0.7071, 1
aR = aL
kdrive = 1 + 9 * kK9
aL = tanh(aL * kdrive) / (1 + 2 * kK9)
aR = aL
adum delayr 2
atap deltapi kBeat * 0.75
delayw aL + atap * 0.4
aWL, aWR reverbsc aL, aR, 0.4 + 0.5 * kK12, 7000
aL = aL + atap * kK10 + aWL * kK11
aR = aR + atap * kK10 * 0.7 + aWR * kK11)",
                     {knob("Tune", 0.6, 1.6, 1, "x"), knob("Punch", 0, 1, 0.4, "%"),
                      knob("Snap", 0, 1, 0.55, "%"), knob("Metal", 0, 1, 0.3, "%"),
                      knob("Kick decay", 0.08, 0.8, 0.3, "s"), knob("Snare decay", 0.04, 0.5, 0.16, "s"),
                      knob("Hat decay", 0.02, 0.3, 0.05, "s"), knob("Bend time", 0.005, 0.12, 0.03, "s"),
                      knob("Drive", 0, 1, 0.15, "%"), knob("Echo", 0, 0.7, 0.1, "%"),
                      knob("Room", 0, 0.8, 0.15, "%"), knob("Room size", 0, 1, 0.4, "%"),
                      knob("Cutoff", 300, 16000, 9000, "Hz"), knob("Reso", 0, 1, 0.15, "%"),
                      knob("Follow", 0, 1, 0.2, "%"), knob("Low cut", 20, 600, 30, "Hz")},
                     {{0.0, 0.25, 36, 1.0}, {0.5, 0.25, 42, 0.5}, {1.0, 0.25, 38, 0.9},
                      {1.5, 0.4, 46, 0.6}, {2.0, 0.25, 42, 0.5}, {2.5, 0.25, 36, 0.8},
                      {3.0, 0.25, 39, 0.95}, {3.75, 0.25, 42, 0.3}, {4.0, 0.25, 36, 1.0},
                      {4.5, 0.25, 42, 0.5}, {5.0, 0.25, 38, 0.9}, {5.5, 0.4, 46, 0.6},
                      {6.0, 0.25, 42, 0.5}, {6.5, 0.25, 36, 0.8}, {7.0, 0.25, 39, 0.95},
                      {7.75, 0.25, 42, 0.3}}, false)};
}

Recipe bass() {
    return {"Bass: two saws around the pitch, a pulse and a sub, a filter with an envelope, and drive.",
            makePart("Bass", R"(kdet = semitone(0.25 * kK2)
a1 vco2 0.18, iFreq * kdet
a2 vco2 0.18, iFreq / kdet
apul vco2 0.35, iFreq, 2, 0.4
asub oscili 0.5, iFreq * 0.5
asig = (a1 + a2) * (1 - kK1) + apul * kK1 + asub * kK3
amod oscili 1, iFreq * 2
asig butterhp asig * (1 + kK4 * amod), 15
aenv linsegr 0, iK5 + 0.002, 1, iK6, iK7, iK8, 0
kfenv linseg 1, 0.05 + iK6 * 0.7, 0, 1, 0
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(4 * kK15 * kfenv + kK16 * (iVel - 0.5) * 3), 40, itop
asig K35_lpf asig, kcut, 1 + 7.5 * kK14
aL = asig * aenv * iVel
aR = aL)",
                     R"(kdrive = 1 + 9 * kK9
aL = tanh(aL * kdrive) / (1 + 2 * kK9)
adly = 9 + 4 * oscili(1, 0.6)
ach vdelay3 aL, adly, 30
aR = aL + (ach - aL * 0.3) * kK10
aL = aL - (ach - aL * 0.3) * kK10
adum delayr 2
atap deltapi kBeat * 0.75
delayw (aL + aR) * 0.5 + atap * 0.45
aWL, aWR reverbsc aL, aR, 0.75, 5000
aL = aL + atap * kK11 + aWL * kK12
aR = aR + atap * kK11 + aWR * kK12)",
                     {knob("Wave", 0, 1, 0.35, "%"), knob("Detune", 0, 1, 0.15, "%"),
                      knob("Sub", 0, 1, 0.4, "%"), knob("Growl", 0, 1, 0.1, "%"),
                      knob("Attack", 0, 0.15, 0.003, "s"), knob("Decay", 0.05, 1, 0.25, "s"),
                      knob("Sustain", 0, 1, 0.4, "%"), knob("Release", 0.02, 0.8, 0.08, "s"),
                      knob("Drive", 0, 1, 0.2, "%"), knob("Chorus", 0, 0.8, 0.2, "%"),
                      knob("Echo", 0, 0.7, 0.1, "%"), knob("Room", 0, 0.6, 0.08, "%"),
                      knob("Cutoff", 80, 5000, 400, "Hz"), knob("Reso", 0, 1, 0.25, "%"),
                      knob("Env", 0, 1, 0.4, "%"), knob("Velocity", 0, 1, 0.4, "%")},
                     {{0.0, 0.5, 33, 1.0}, {0.75, 0.25, 33, 0.5}, {1.5, 0.5, 45, 0.7}, {2.0, 0.4, 33, 0.9},
                      {2.75, 0.25, 40, 0.6}, {3.5, 0.4, 43, 0.8}, {4.0, 0.5, 33, 1.0},
                      {4.75, 0.25, 33, 0.5}, {5.5, 0.5, 45, 0.7}, {6.0, 0.4, 33, 0.9},
                      {6.75, 0.25, 40, 0.6}, {7.5, 0.4, 43, 0.8}})};
}

Recipe pad() {
    return {"Pad: slow envelopes, a filter with movement, chorus and a large room.",
            makePart("Pad", R"(kdet = 0.25 * kK2
a1 vco2 0.2, iFreq * semitone(kdet)
a2 vco2 0.2, iFreq * semitone(-kdet)
a3 oscili 0.28, iFreq
anz noise 0.8, 0.3
anz butterbp anz, iFreq * 4, iFreq * 2
kwob = 1 - kK4 * 0.9 * (0.5 + 0.5 * lfo(1, 0.4 + 0.3 * iVel))
as1 = (a1 * (1 - kK1) + a3 * kK1 + anz * kK3) * kwob
as2 = (a2 * (1 - kK1) + a3 * kK1 + anz * kK3) * (1.4 - kwob * 0.4)
aenv linsegr 0, iK5 + 0.01, 1, iK6, iK7, iK8, 0
kopen linseg 0, 0.05 + iK5 * 1.5, 1, 1, 1
kmove oscili 1, kK16
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(2 * kK15 * kmove) * (0.4 + 0.6 * kopen), 60, itop
kq = 0.6 + 7 * kK14
as1 zdf_2pole as1 * (1 - 0.5 * kK14), kcut, kq
as2 zdf_2pole as2 * (1 - 0.5 * kK14), kcut, kq
aL = as1 * aenv * iVel
aR = as2 * aenv * iVel)",
                     R"(amod oscili 1, 0.45
acl vdelay3 aL, 12 + 5 * amod, 40
acr vdelay3 aR, 12 - 5 * amod, 40
aL = aL + acl * kK9
aR = aR + acr * kK9
adum delayr 3
atap deltapi kBeat * 0.75
delayw (aL + aR) * 0.5 + atap * 0.5
aWL, aWR reverbsc aL + atap * kK10, aR + atap * kK10, 0.55 + 0.38 * kK12, 8000
aL = aL + atap * kK10 + aWL * kK11
aR = aR + atap * kK10 * 0.8 + aWR * kK11)",
                     {knob("Wave", 0, 1, 0.3, "%"), knob("Detune", 0, 1, 0.3, "%"),
                      knob("Air", 0, 1, 0.15, "%"), knob("Motion", 0, 1, 0.25, "%"),
                      knob("Attack", 0.01, 3, 0.6, "s"), knob("Decay", 0.1, 4, 1.5, "s"),
                      knob("Sustain", 0.1, 1, 0.7, "%"), knob("Release", 0.1, 4, 1.2, "s"),
                      knob("Chorus", 0, 1, 0.4, "%"), knob("Echo", 0, 0.7, 0.2, "%"),
                      knob("Space", 0, 1, 0.4, "%"), knob("Size", 0, 1, 0.6, "%"),
                      knob("Cutoff", 150, 9000, 1500, "Hz"), knob("Reso", 0, 1, 0.15, "%"),
                      knob("Sweep", 0, 1, 0.3, "%"), knob("Rate", 0.05, 6, 0.3, "Hz")},
                     {{0.0, 3.8, 57, 0.8}, {0.0, 3.8, 60, 0.7}, {0.0, 3.8, 64, 0.75}, {0.0, 3.8, 67, 0.6},
                      {4.0, 3.8, 53, 0.8}, {4.0, 3.8, 57, 0.7}, {4.0, 3.8, 60, 0.75}, {4.0, 3.8, 64, 0.6}})};
}

Recipe plucked() {
    return {"Plucked, with a tempo delay: two string models and a body, and an effect that shows delayr, "
            "deltapi "
            "and delayw.",
            makePart("Plucked string", R"(p3 = 0.1 + iK6
kenv expseg 1, p3, 0.001
a1 wgpluck2 0.02 + 0.47 * iK1, 0.6, iFreq, 0.2, 0.05 + 0.4 * iK2
a2 pluck 0.5, iFreq * semitone(0.02 + 0.3 * kK4), iFreq, 0, 1
asig = dcblock(a1 + a2 * kK4)
ab1 butterbp asig, 240, 90
ab2 butterbp asig, 510, 160
asig = asig + (ab1 + ab2) * 4 * kK3
aatt linseg 0, 0.001 + iK5, 1, 1, 1
kgate linseg 1, iDur, 1, iK8, 1 - iK7, 1, 1 - iK7
kfenv expseg 1, 0.05 + iK6 * 0.5, 0.05, 1, 0.05
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(4 * kK15 * (kfenv - 0.3) * (0.4 + iVel)), 80, itop
asig zdf_2pole asig, kcut, 0.6 + 8 * kK14
asig zdf_2pole asig, kK16, 0.7071, 1
aL, aR pan2 asig * aatt * kenv * a(kgate) * iVel, 0.4 + 0.2 * rnd(1))",
                     R"(kdrive = 1 + 9 * kK9
aL = tanh(aL * kdrive) / (1 + 2 * kK9)
aR = tanh(aR * kdrive) / (1 + 2 * kK9)
ktime portk kBeat * 0.75, 0.05, 0.4
adum delayr 3
atap deltapi ktime
delayw (aL + aR) * 0.5 + atap * kK11
aWL, aWR reverbsc aL, aR, 0.85, 8000
aL = aL + atap * kK10 + aWL * kK12
aR = aR + atap * kK10 * 0.7 + aWR * kK12)",
                     {knob("Pick", 0, 1, 0.3, "%"), knob("Damp", 0, 1, 0.15, "%"),
                      knob("Body", 0, 1, 0.3, "%"), knob("2nd string", 0, 1, 0.25, "%"),
                      knob("Attack", 0, 0.08, 0, "s"), knob("Decay", 0.15, 4, 1.6, "s"),
                      knob("Mute", 0, 1, 0.6, "%"), knob("Release", 0.01, 0.8, 0.12, "s"),
                      knob("Drive", 0, 1, 0.05, "%"), knob("Echo", 0, 0.8, 0.25, "%"),
                      knob("Repeats", 0, 0.85, 0.4, "%"), knob("Room", 0, 0.8, 0.15, "%"),
                      knob("Cutoff", 200, 10000, 2500, "Hz"), knob("Reso", 0, 1, 0.1, "%"),
                      knob("Env", 0, 1, 0.3, "%"), knob("Low cut", 30, 1000, 60, "Hz")},
                     {{0.0, 0.5, 57, 0.95}, {0.5, 0.5, 69, 0.6}, {1.0, 0.5, 72, 0.7},
                      {1.75, 0.5, 64, 0.55}, {2.5, 0.5, 69, 0.8}, {3.0, 0.5, 72, 0.65},
                      {3.5, 0.5, 64, 0.5}, {4.0, 0.5, 53, 0.95}, {4.5, 0.5, 65, 0.6}, {5.0, 0.5, 69, 0.7},
                      {5.75, 0.5, 60, 0.55}, {6.5, 0.5, 65, 0.8}, {7.0, 0.5, 69, 0.65},
                      {7.5, 0.5, 60, 0.5}})};
}

Recipe monoGlide() {
    return {"Mono synth with glide: the voice sends only pitch and velocity, and fx is the synth. The notes "
            "must "
            "not overlap. Each note glides from the note before it. Touching notes have no new attack: end a "
            "note 0.1 beat early if the next note needs one.",
            makePart("Glide", R"(aL = iFreq * iVel / 1000
aR = iVel)",
                     R"(kvel = k(aR)
kgate = (kvel > 0 ? 1 : 0)
kfreq init 100
kfreq = (kvel > 0 ? k(aL) * 1000 / kvel : kfreq)
kglide portk kfreq, kK4, 100
asaw vco2 0.4, kglide
apul vco2 0.4, kglide, 2, 0.5
asub oscili 0.5, kglide * 0.5
asig = asaw * (1 - kK1) + apul * kK1 + asub * kK2
amod oscili 1, kglide * 2
asig butterhp asig * (1 + kK3 * amod), 15
kopen lagud kgate, 0.002 + kK5, kK8, 0
kslow lagud kgate, kK6, kK8, 0
kacc lagud kvel, 0.005, 0.1, 0
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(4 * kK15 * (kopen - kslow) + 3 * kK16 * (kacc - 0.5)), 40, itop
asig K35_lpf asig, kcut, 1 + 8 * kK14
kamp = kopen * (1 - 0.7 * kslow) * (1 - kK7 + kK7 * kacc)
asig = asig * a(kamp)
kdrive = 1 + 9 * kK9
asig = tanh(asig * kdrive) / (1 + 2 * kK9)
adum delayr 2
atap deltapi kBeat * 0.75
delayw asig + atap * kK11
aWL, aWR reverbsc asig, asig, 0.75, 6000
aL = asig + atap * kK10 + aWL * kK12
aR = asig + atap * kK10 * 0.7 + aWR * kK12)",
                     {knob("Wave", 0, 1, 0.3, "%"), knob("Sub", 0, 1, 0.3, "%"),
                      knob("Growl", 0, 1, 0.1, "%"), knob("Glide", 0.002, 0.15, 0.03, "s"),
                      knob("Attack", 0, 0.1, 0.002, "s"), knob("Decay", 0.03, 1, 0.2, "s"),
                      knob("Accent", 0, 1, 0.5, "%"), knob("Release", 0.01, 0.5, 0.05, "s"),
                      knob("Drive", 0, 1, 0.2, "%"), knob("Echo", 0, 0.7, 0.15, "%"),
                      knob("Repeats", 0, 0.85, 0.4, "%"), knob("Room", 0, 0.6, 0.08, "%"),
                      knob("Cutoff", 80, 5000, 500, "Hz"), knob("Reso", 0, 1, 0.45, "%"),
                      knob("Env", 0, 1, 0.5, "%"), knob("Velocity", 0, 1, 0.4, "%")},
                     {{0.0, 0.5, 36, 0.8}, {0.5, 0.25, 48, 0.6}, {0.75, 0.5, 39, 1.0},
                      {1.5, 0.25, 36, 0.7}, {2.0, 0.75, 43, 0.8}, {2.75, 0.25, 36, 0.5}})};
}

// --- the examples of a technique ---

/// Plain numbers in the place of the knobs, so that these examples cannot contradict the four knob pages.
Recipe technique(std::string description, std::string title, std::string voice, std::vector<Note> notes,
                 bool pitched = true) {
    return {std::move(description),
            makePart(std::move(title), std::move(voice), "", {}, std::move(notes), pitched)};
}

/// The same with a sound module (F8). Some of these examples also have an effect.
Recipe moduleTechnique(std::string description, std::string title, std::string voice, std::string fx,
                       std::vector<Note> notes, bool pitched = true) {
    return {std::move(description),
            makePart(std::move(title), std::move(voice), std::move(fx), {}, std::move(notes), pitched), true};
}

std::vector<Note> phrase(double duration) {
    return {{0.0, duration, 60, 0.9},
            {2.0, duration, 63, 0.7},
            {4.0, duration, 67, 0.8},
            {6.0, duration, 65, 0.6}};
}

Recipe handDrum() {
    return technique("Organic hand drum: a click and a quiet noise burst strike three tuned resonators "
                     "with a falling pitch.",
                     "Hand drum", R"(iF = iFreq * 0.5
p3 = 0.65
kex expseg 1, 0.005, 0.001, 1, 0.001
anz noise iVel * 0.05, 0
aclick mpulse iVel, 60
aex butterlp aclick + anz * kex, 2200
kbend expseg 1.12, 0.03, 1, 1, 1
a1 mode aex, iF * kbend, 42
a2 mode aex, iF * 1.59, 24
a3 mode aex, iF * 2.14, 16
aL = (a1 + a2 * 0.45 + a3 * 0.2) * 0.5
aR = aL)",
                     {{0.0, 0.25, 48, 1.0},
                      {0.75, 0.25, 55, 0.5},
                      {1.5, 0.25, 52, 0.8},
                      {2.5, 0.25, 48, 0.9},
                      {3.0, 0.25, 60, 0.4},
                      {4.0, 0.25, 48, 1.0},
                      {5.5, 0.25, 55, 0.7}},
                     false);
}

Recipe grainPad() {
    return technique("Granular pad: overlapping grains from a wavetable. The voice makes the wave (GEN 10) "
                     "and the "
                     "grain window (GEN 20).",
                     "Grain pad", R"(iwave ftgenonce 0, 0, 8192, 10, 1, 0.5, 0.3, 0.25, 0.12
iwindow ftgenonce 0, 0, 8192, 20, 2, 1
kenv linsegr 0, 0.3, 1, 1, 0
kscatter = iFreq * 0.01
a1 grain 0.1 * iVel, iFreq - kscatter * 0.5, 24, 0.05 * iVel, kscatter, 0.09, iwave, iwindow, 0.4
a2 grain 0.1 * iVel, iFreq * 1.003 - kscatter * 0.5, 24, 0.05 * iVel, kscatter, 0.09, iwave, iwindow, 0.4
aL = (a1 + a2 * 0.4) * kenv * 2
aR = (a2 + a1 * 0.4) * kenv * 2)",
                     {{0.0, 3.5, 60, 0.8}, {0.0, 3.5, 67, 0.7}, {4.0, 3.5, 58, 0.8}, {4.0, 3.5, 65, 0.7}});
}

Recipe grainSparks() {
    return technique("Granular sparks: random impulses strike tuned resonators, so each grain is a small "
                     "bell or "
                     "drop.",
                     "Sparks", R"(kenv linsegr 0, 0.05, 1, 0.8, 0
adrop dust iVel, 14
kjump randomh 0, 3, 12, 3
kratio = (kjump < 1 ? 1 : (kjump < 2 ? 1.5 : 2))
a1 mode adrop, iFreq * 2 * kratio, 140
a2 mode adrop, iFreq * 5.4, 60
asig = (a1 + a2 * 0.4) * kenv * 0.6
aL, aR pan2 asig, 0.3 + portk(kjump, 0.02, 1) * 0.13)",
                     phrase(1.75));
}

Recipe blown() {
    return technique("Blown: a flute model. The breath is a separate noise, and the vibrato starts after "
                     "the attack.",
                     "Flute", R"(kvib linseg 0, 0.3, 1, 1, 1
kfreq = iFreq * (1 + 0.006 * kvib * lfo(1, 5.2))
asig wgflute 0.5 * iVel, kfreq, 0.34, 0.06, 0.1, 0, 5, 0, -1, 20
asig dcblock asig
aenv linseg 0, 0.03, 1, 0.1, 0.4, p3, 0.4
aend linseg 1, p3 - 0.05, 1, 0.05, 0
anz noise iVel, 0
anz butterbp anz, iFreq * 2, iFreq * 2
aL = asig + anz * aenv * aend * 0.15
aR = aL)",
                     {{0.0, 1.6, 72, 0.9}, {2.0, 1.6, 75, 0.7}, {4.0, 1.6, 79, 0.8}, {6.0, 1.6, 77, 0.6}});
}

Recipe bowed() {
    return technique("Bowed: a string model with a corrected pitch, and two resonators for the wooden body.",
                     "Bowed string", R"(aenv linseg 0, 0.12, 1, iDur, 1
kvib linseg 0, 0.3, 0, 0.4, 1, 1, 1
iF = sr / (sr / iFreq + 1)
asig wgbow 0.5, iF, 1, 0.127, 5, 0.008 * kvib
asig dcblock asig
abody1 butterbp asig, 290, 80
abody2 butterbp asig, 580, 140
aend linseg 1, p3 - 0.05, 1, 0.05, 0
aL = (asig + abody1 + abody2) * aenv * aend * iVel
aR = aL)",
                     phrase(1.75));
}

Recipe noiseTexture() {
    return technique("Noise texture: steam with slow movement, and small drops. One long note.",
                     "Steam", R"(aenv linsegr 0, 0.8, 1, 0.8, 0
kmove jspline 1, 0.2, 0.8
kmove limit 0.6 + 0.4 * kmove, 0.1, 1
kcut = 1500 * (0.5 + kmove)
a1 noise 1, 0
a2 noise 1, 0
a1 zdf_2pole a1, kcut, 1.67, 3
a2 zdf_2pole a2, kcut * 1.1, 1.83, 3
adrop dust2 0.7, 8
aring mode adrop, 1800, 12
aL = (a1 * kmove + aring) * aenv * iVel
aR = (a2 * kmove + aring * 0.7) * aenv * iVel)",
                     {{0.0, 8.0, 60, 0.8}}, false);
}

Recipe dubChord() {
    return moduleTechnique("Dub techno chord: syn_chord with one detuned chord for each side, a filter with "
                           "a short envelope, a dark echo that changes sides (fx_echo does not), and "
                           "fx_space.",
                           "Dub chord", R"(p3 = 1.25
kenv expseg 0.001, 0.004, 1, 1.2, 0.001, 1, 0.001
kopen expseg 1, 0.3, 0.05, 1, 0.05
aL syn_chord 0.8 * iVel, iFreq * 1.003, 5, 0.4, 0.38
aR syn_chord 0.8 * iVel, iFreq * 0.997, 5, 0.4, 0.38
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit 900 * octave(1.8 * iVel * kopen), 60, itop
aL zdf_2pole aL * kenv, kcut, 0.6
aR zdf_2pole aR * kenv, kcut, 0.6
aL zdf_2pole aL, kcut, 1.6
aR zdf_2pole aR, kcut * 1.05, 1.6)",
                           R"(aL butterhp tanh(aL * 3) * 0.7, 150
aR butterhp tanh(aR * 3) * 0.7, 150
ktime portk kBeat * 0.75, 0.05, 0.4
kwow lfo 0.0012, 0.4
aER init 0
adum delayr 2
aEL deltapi ktime + 0.002 + kwow
aEL butterlp aEL, 2400
delayw aL * 0.8 + aR * 0.3 + aER * 0.7
adum delayr 2
aER deltapi ktime + 0.002 - kwow
aER butterlp aER, 2000
aER butterhp aER, 260
delayw aEL * 0.7
aSL, aSR fx_space aL * 0.4 + aEL * 0.8, aR * 0.4 + aER * 0.8, 0.7, 0.9, 0.5
aL = aL + aEL * 0.7 + aSL * 0.45
aR = aR + aER * 0.7 + aSR * 0.45)",
                           {{0.5, 0.25, 45, 0.9},
                            {3.25, 0.25, 45, 0.55},
                            {4.5, 0.25, 45, 0.9},
                            {5.25, 0.25, 45, 0.5}});
}

Recipe mallet() {
    return moduleTechnique("Mallet: syn_struck with a soft mallet. p3 is the ring time, and the velocity "
                           "also changes the hardness.",
                           "Marimba", R"(p3 = 1.1
khard = 0.45 * (0.6 + 0.4 * iVel)
aL, aR syn_struck 0.4 * iVel, iFreq, 0.5, khard, 0.4, 0.35, 0.43, 0.3
aend linseg 1, p3 - 0.05, 1, 0.05, 0
aL = aL * aend
aR = aR * aend)",
                           R"(aSL, aSR fx_space aL, aR, 0.1, 0.7, 0.6
aL = aL + aSL * 0.2
aR = aR + aSR * 0.2)",
                           {{0.0, 0.25, 60, 0.9},
                            {0.75, 0.25, 67, 0.5},
                            {1.5, 0.25, 63, 0.7},
                            {2.25, 0.25, 70, 0.5},
                            {3.0, 0.25, 65, 0.8},
                            {3.5, 0.25, 67, 0.4}});
}

Recipe bowedGlass() {
    return moduleTechnique("Bowed glass: syn_bowed with long notes and a short attack.",
                           "Bowed glass", R"(aenv linsegr 0, 0.05, 1, 1.5, 0
kmove jspline 0.06, 0.1, 0.4
aL, aR syn_bowed 0.4 * iVel, iFreq, 0.35, 0.5 + kmove, 0.45, 0.8, 0.3 + kmove
aL = aL * aenv
aR = aR * aenv)",
                           R"(aSL, aSR fx_space aL, aR, 0.7, 0.9, 0.6
aL = aL + aSL * 0.4
aR = aR + aSR * 0.4)",
                           {{0.0, 3.5, 60, 0.8}, {4.0, 3.5, 67, 0.7}});
}

Recipe breath() {
    return moduleTechnique("Breath pipe: syn_blown in a tube. The vibrato starts late, and the breath "
                           "follows the envelope.",
                           "Breath pipe", R"(aenv linsegr 0, 0.12, 1, 0.3, 0.8, 0.35, 0
kvib linseg 0, 0.4, 0, 0.6, 1, 1, 1
kfreq = iFreq * semitone(0.25 * kvib * lfo(1, 4.8))
aL, aR syn_blown 0.4 * iVel, kfreq, 0.6, 0.4, 0.35 * (0.7 + 0.3 * kvib), 0.25, 0.35, 0.85, 0.3
aL = aL * aenv
aR = aR * aenv)",
                           R"(aSL, aSR fx_space aL, aR, 0.55, 0.85, 0.5
aL = aL + aSL * 0.35
aR = aR + aSR * 0.35)",
                           {{0.0, 1.8, 60, 0.8}, {2.0, 1.8, 63, 0.7}, {4.0, 2.8, 67, 0.9},
                            {7.0, 0.9, 65, 0.6}});
}

Recipe grainSynthPad() {
    return moduleTechnique("Grain pad: syn_grains with a slow wave, scattered again by fx_texture one octave "
                           "higher, then fx_plate.",
                           "Grain pad", R"(aenv linsegr 0, 0.8, 1, 1.5, 0
kmove lfo 0.12, 0.09
aL, aR syn_grains 0.3 * iVel, iFreq, 12, 0.5, 0.3 + kmove, 0.25, 3
aL = aL * aenv
aR = aR * aenv)",
                           R"(aGL, aGR fx_texture aL, aR, 6, 0.5, 0.5, 0.35, 12, 0.3, 0.3, 0
aSL, aSR fx_plate aL * 0.5 + aGL * 0.4, aR * 0.5 + aGR * 0.4, 10, 0.8
aL = aL * 0.7 + aGL * 0.35 + aSL * 0.4
aR = aR * 0.7 + aGR * 0.35 + aSR * 0.4)",
                           {{0.0, 3.8, 57, 0.8}, {0.0, 3.8, 64, 0.6}, {4.0, 3.8, 53, 0.7},
                            {4.0, 3.8, 60, 0.6}});
}

Recipe dustyStab() {
    return moduleTechnique("Dusty dub stab: syn_chord with a short envelope, a tape echo of three "
                           "sixteenths, fx_hall, and fx_tape at the end.",
                           "Dusty stab", R"(p3 = 0.6
kenv expseg 0.001, 0.004, 1, 0.59, 0.001
aL syn_chord 0.6 * iVel, iFreq * 1.003, 5, 0.4, 0.38
aR syn_chord 0.6 * iVel, iFreq * 0.997, 5, 0.4, 0.38
aL zdf_2pole aL * kenv, 300 + 1800 * iVel * kenv, 0.8
aR zdf_2pole aR * kenv, 300 + 1800 * iVel * kenv, 0.8)",
                           R"(aEL, aER fx_echo aL, aR, 0.75 * kBeat, 0.6, 0.2, 1
aSL, aSR fx_hall aL * 0.4 + aEL * 0.6, aR * 0.4 + aER * 0.6, 4, 0.4
aL, aR fx_tape aL + aEL * 0.6 + aSL * 0.3, aR + aER * 0.6 + aSR * 0.3, 0.4, 0.5, 0.6)",
                           {{0.5, 0.25, 45, 0.9}, {3.25, 0.25, 45, 0.6}, {4.5, 0.25, 45, 0.9}});
}

Recipe pulsingChord() {
    return moduleTechnique("Pulsing chord: syn_strings holds the chord, and fx_vocoder gives it the rhythm "
                           "and the vowels of gated noise.",
                           "Pulsing chord", R"(aenv linsegr 0, 0.05, 1, 0.5, 0
aL, aR syn_strings 0.4 * iVel, iFreq, 5, 0.7, 0.5
aL = aL * aenv
aR = aR * aenv)",
                           R"(kgate loopseg 4 / kBeat, 0, 0, 1, 0.4, 0, 0.6, 0
kvowel lfo 1, 0.5 / kBeat
anoise noise 0.4, 0
amod zdf_2pole anoise, 900 * octave(kvowel), 1, 3
amod = (amod * 3 + anoise * 0.2) * kgate
aL, aR fx_vocoder amod, amod, aL, aR, 0.5, 0.3, 0.8)",
                           {{0.0, 7.8, 45, 0.8}});
}

Recipe machineDrums() {
    return moduleTechnique("Drum machine: syn_kick, syn_snare and syn_hat, one for each iNote. p3 is "
                           "only the ring time.",
                           "Machine", R"(asig = 0
if iNote == 36 then
  p3 = 0.6
  asig syn_kick 0.6 * iVel, 48, 0.3, 0.6, 0.55
elseif iNote == 38 then
  p3 = 0.5
  asig syn_snare 0.4 * iVel, 185, 0.6, 0.5, 0.5
elseif iNote == 46 then
  p3 = 0.5
  asig syn_hat 0.4 * iVel, 400, 0.7, 0.8, 0.62
else
  p3 = 0.15
  asig syn_hat 0.4 * iVel, 400, 0.7, 0.8, 0.28
endif
aend linseg 1, p3 - 0.03, 1, 0.03, 0
aL = asig * aend
aR = aL)",
                           R"(aSL, aSR fx_space aL, aR, 0.05, 0.6, 0.5
aL = aL + aSL * 0.1
aR = aR + aSR * 0.1)",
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
                           false);
}

Recipe pluckedHalo() {
    return moduleTechnique("Plucked strings with a halo: syn_pluck in voice, and in fx the eight strings of "
                           "res_strings ring with it.",
                           "String halo", R"(p3 = 2
aL syn_pluck 0.5 * iVel, iFreq, 0.25, 0.55 * (0.6 + 0.4 * iVel), 0.5
aend linseg 1, p3 - 0.1, 1, 0.1, 0
aL = aL * aend
aR = aL)",
                           R"(aHL, aHR res_strings (aL + aR) * 0.15, 130.8, 1, 0.4, 0.6, 0.3
aL = aL + aHL * 0.35
aR = aR + aHR * 0.35)",
                           phrase(0.5));
}

Recipe talkingBass() {
    return moduleTechnique("Talking bass: syn_vowel, with a vowel that moves in each note.",
                           "Talking bass", R"(aenv linsegr 0, 0.01, 1, 0.2, 0.6, 0.08, 0
kmove linseg 0, 0.05, 0, 0.2, 1, 1, 1
kvowel limit 0.2 + 0.5 * kmove, 0, 1
asig syn_vowel 0.5 * iVel, iFreq, kvowel, 0.35, 0.2
asub oscili 0.25 * iVel, iFreq
aL = (asig + asub) * aenv
aR = aL)",
                           R"(aL = tanh(aL * 2) * 0.5
aR = tanh(aR * 2) * 0.5)",
                           {{0.0, 0.75, 36, 0.9},
                            {1.0, 0.25, 36, 0.6},
                            {1.5, 0.5, 39, 0.8},
                            {2.5, 0.75, 34, 0.9},
                            {3.5, 0.25, 36, 0.5}});
}

Recipe rain() {
    return moduleTechnique("Rain: syn_dust for the drops and syn_noise for the air, different on each "
                           "side.",
                           "Rain", R"(aenv linsegr 0, 1, 1, 1.5, 0
kslow jspline 0.3, 0.1, 0.5
a1 syn_dust 0.5, 2200, 0.6, 0.5, 0.6
a2 syn_dust 0.5, 3100, 0.6, 0.5, 0.6
a3 syn_noise 0.2, 900 * octave(kslow), 1, 0.4, 0.1
a4 syn_noise 0.2, 1100 * octave(-kslow), 1, 0.4, 0.1
aL = (a1 + a2 * 0.3 + a3 * 0.6) * aenv * iVel
aR = (a2 + a1 * 0.3 + a4 * 0.6) * aenv * iVel)",
                           R"(aSL, aSR fx_space aL, aR, 0.4, 0.8, 0.4
aL = aL + aSL * 0.25
aR = aR + aSR * 0.25)",
                           {{0.0, 8.0, 60, 0.8}}, false);
}

Recipe replacedByModules(Recipe recipe) {
    recipe.isReplacedByModules = true;
    return recipe;
}

} // namespace

std::vector<Recipe> referenceRecipes() {
    return {drumKit(), bass(), pad(), plucked(), monoGlide()};
}

std::vector<Recipe> techniqueExamples() {
    // The sound modules replace the second to the sixth example (F9).
    return {handDrum(),
            replacedByModules(grainPad()),
            replacedByModules(grainSparks()),
            replacedByModules(blown()),
            replacedByModules(bowed()),
            replacedByModules(noiseTexture()),
            dubChord(),
            grainSynthPad(),
            dustyStab(),
            pulsingChord(),
            mallet(),
            bowedGlass(),
            breath(),
            machineDrums(),
            pluckedHalo(),
            talkingBass(),
            rain()};
}

} // namespace octet::csound
