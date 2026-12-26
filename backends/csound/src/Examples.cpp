#include "Examples.h"
#include <algorithm>
#include <utility>

namespace octet::csound {
namespace {

// The gain of each part comes from a check at 120 BPM and 48 kHz. A test compares the constants with the
// check.

Part makePart(std::string title, bool pitched, std::string voice, std::string fx, std::vector<Note> notes,
              KnobList knobs, double gain) {
    std::ranges::stable_sort(notes, {}, &Note::start);
    Part part;
    part.title = std::move(title);
    part.pitched = pitched;
    part.code = {{"voice", std::move(voice)}, {"fx", std::move(fx)}};
    part.notes = std::move(notes);
    part.knobs = std::move(knobs);
    part.bars = 4;
    part.steps = part.bars * kStepsPerBar;
    part.scale = {0, ScaleType::minor};
    part.gain = gain;
    return part;
}

TrackVersion makeVersion(std::string prompt, Part part) {
    TrackVersion version;
    version.prompt = std::move(prompt);
    version.backendId = "csound";
    version.origin = VersionOrigin::example;
    version.part = std::move(part);
    return version;
}

Knob knob(std::string label, double min, double max, double value, std::string unit) {
    return {std::move(label), min, max, value, value, std::move(unit)};
}

TrackVersion houseKit() {
    const std::string voice = R"(a1 = 0
if iNote == 36 then
  p3 = iK5
  kbend expseg 1 + 6 * iK2, iK8, 1, 1, 1
  ae expseg 1, p3, 0.001
  a1 oscili ae * iVel * 0.9, 46 * kK1 * kbend
elseif iNote == 39 then
  p3 = iK6
  an rand 1
  af butterbp an, 1300 * iK1, 900
  as butterbp an, 3600 * iK1, 2500
  ae expseg 1, p3, 0.001
  aclap linseg 1, 0.011, 0.1, 0.001, 1, 0.011, 0.1, 0.001, 1, 0.02, 0, 1, 0
  a1 = (af * 1.4 * ae + as * 4 * aclap * kK3) * iVel
else
  p3 = (iNote == 46 ? iK7 : 0.02 + 0.1 * iK7)
  an rand 1
  am1 vco2 1, 3170 * kK1, 10
  am2 vco2 1, 4530 * kK1, 10
  af butterhp an * (1 - kK4) + am1 * am2 * kK4, 6800 * iK1
  ae expseg 1, p3, 0.001
  a1 = af * ae * iVel * 0.55
endif
aL = a1
aR = a1)";
    const std::string fx = R"(aenv follow2 aL, 0.003, 0.15
kopen limit 2 * k(aenv), 0, 1
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(5 * kK15 * (kopen - 1)), 60, itop
aL zdf_2pole aL, kcut, 0.7071 + 6 * kK14
aL zdf_2pole aL, kK16, 0.7071, 1
kdrive = 1 + 9 * kK9
aL = tanh(aL * kdrive) / (1 + 2 * kK9)
aR = aL
adum delayr 2
atap deltapi kBeat * 0.75
delayw aL + atap * 0.4
aWL, aWR reverbsc aL, aR, 0.4 + 0.5 * kK12, 9000
aL = aL + atap * kK10 + aWL * kK11
aR = aR + atap * kK10 * 0.7 + aWR * kK11)";
    std::vector<Note> notes;
    for (int beat = 0; beat < 16; ++beat) {
        notes.push_back({beat + 0.0, 0.25, 36, 1.0});
        notes.push_back({beat + 0.5, 0.25, 46, 0.6});
        if (beat % 2 == 1)
            notes.push_back({beat + 0.0, 0.25, 39, 0.8});
        notes.push_back({beat + 0.25, 0.1, 42, 0.3});
        notes.push_back({beat + 0.75, 0.1, 42, 0.35});
    }
    return makeVersion("four-on-the-floor house drums, off-beat open hats, clap on 2 and 4",
                       makePart("House kit", false, voice, fx, std::move(notes),
                                {knob("Tone", 0.6, 1.6, 1.0, "x"), knob("Punch", 0.0, 1.0, 0.4, "%"),
                                 knob("Snap", 0.0, 1.0, 0.1, "%"), knob("Metal", 0.0, 1.0, 0.1, "%"),
                                 knob("Kick decay", 0.1, 0.9, 0.45, "s"),
                                 knob("Clap decay", 0.05, 0.6, 0.22, "s"),
                                 knob("Hat decay", 0.04, 0.8, 0.3, "s"),
                                 knob("Bend time", 0.01, 0.2, 0.08, "s"), knob("Drive", 0.0, 1.0, 0.1, "%"),
                                 knob("Echo", 0.0, 0.7, 0.0, "%"), knob("Room", 0.0, 0.5, 0.08, "%"),
                                 knob("Room size", 0.0, 1.0, 0.6, "%"),
                                 knob("Cutoff", 300.0, 16000.0, 15000.0, "Hz"),
                                 knob("Reso", 0.0, 1.0, 0.0, "%"), knob("Follow", 0.0, 1.0, 0.0, "%"),
                                 knob("Low cut", 20.0, 600.0, 20.0, "Hz")},
                                0.504));
}

TrackVersion discoBass() {
    const std::string voice = R"(asaw vco2 0.2, iFreq
asaw2 vco2 0.2, iFreq * semitone(0.7 * kK2)
asqr vco2 0.3, iFreq, 10
asub oscili 0.35, iFreq * 0.5
asig = (asaw + asaw2) * (1 - kK1) + asqr * kK1 + asub * kK3
amod oscili 1, iFreq * 1.5
asig = asig * (1 + kK4 * amod) * iVel
aenv linsegr 0, 0.002 + iK5, 1, iK6, iK7, iK8, 0
kfe transeg 1, iK6, -4, 0
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(5 * kK15 * kfe + 5 * kK16 * (iVel - 0.8)), 40, itop
asig moogladder asig, kcut, kK14
aL = asig * (1 + 1.5 * kK14) * aenv
aR = aL)";
    const std::string fx = R"(kdrive = 1 + 9 * kK9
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
aR = aR + atap * kK11 + aWR * kK12)";
    constexpr std::array<int, 4> kRoots = {36, 36, 39, 34};
    constexpr std::array<int, 16> kPattern = {0, 12, 0, 12, 0, 12, 7, 12, 0, 12, 0, 12, 0, 10, 7, 12};
    std::vector<Note> notes;
    for (int i = 0; i < 64; ++i) {
        const auto step = static_cast<std::size_t>(i % 16);
        const int pitch = kRoots[static_cast<std::size_t>(i / 16)] + kPattern[step];
        notes.push_back({i / 4.0, 0.2, pitch, step % 4 == 0 ? 1.0 : 0.7});
    }
    return makeVersion(
        "octave-jumping dark disco bass, 16th notes",
        makePart("Disco bass", true, voice, fx, std::move(notes),
                 {knob("Wave", 0.0, 1.0, 0.2, "%"), knob("Detune", 0.0, 1.0, 0.1, "%"),
                  knob("Sub", 0.0, 1.0, 0.1, "%"), knob("Growl", 0.0, 1.0, 0.0, "%"),
                  knob("Attack", 0.0, 0.1, 0.001, "s"), knob("Decay", 0.05, 0.5, 0.16, "s"),
                  knob("Sustain", 0.0, 1.0, 0.25, "%"), knob("Release", 0.01, 0.6, 0.05, "s"),
                  knob("Drive", 0.0, 1.0, 0.25, "%"), knob("Chorus", 0.0, 0.8, 0.0, "%"),
                  knob("Echo", 0.0, 0.7, 0.0, "%"), knob("Room", 0.0, 0.6, 0.03, "%"),
                  knob("Cutoff", 150.0, 3000.0, 520.0, "Hz"), knob("Reso", 0.0, 0.9, 0.45, "%"),
                  knob("Env", 0.0, 1.0, 0.4, "%"), knob("Velocity", 0.0, 1.0, 0.3, "%")},
                 0.607));
}

TrackVersion dubChords() {
    const std::string voice = R"(kdet = semitone(0.5 * kK2)
kshape = 0.01 + 0.49 * kK1
a1 vco2 0.25, iFreq, 4, kshape
a2 vco2 0.25, iFreq * kdet, 4, kshape
a3 vco2 0.25, iFreq / kdet, 4, kshape
asub oscili 0.4, iFreq * 0.5
anz noise 2.5, 0
anz butterlp anz, 2000
aenv linsegr 0, 0.002 + iK5, 1, iK6, iK7, iK8, 0
asig = (a1 + a2 + a3 + asub * kK3 + anz * kK4) * aenv * iVel
kfe transeg 1, 0.25, -4, 0
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(4 * kK15 * kfe), 60, itop
asig moogladder asig, kcut, kK14
aL = asig * (1 + kK14)
aR = aL)";
    const std::string fx = R"(aL zdf_2pole aL, kK16, 0.7071, 1
aR = aL
adly = 11 + 5 * oscili(1, 0.4)
ach vdelay3 aL, adly, 30
ach = (ach - aL * 0.3) * kK9
aL = aL / (1 + 0.5 * kK9)
aR = aL + ach
aL = aL - ach
ktime portk kBeat * 0.75, 0.05, 0.4
adl delayr 3
atl deltapi ktime
delayw aL + atl * kK11
adr delayr 3
atr deltapi ktime
delayw aR + atr * kK11
aL = aL + atl * kK10
aR = aR + atr * kK10
aWL, aWR reverbsc aL, aR, 0.8, 8000
aL = aL + aWL * kK12
aR = aR + aWR * kK12)";
    std::vector<Note> notes;
    for (int bar = 0; bar < 4; ++bar) {
        const std::array<int, 4> chord = bar == 3 ? std::array{53, 56, 60, 63} : std::array{51, 55, 58, 62};
        for (const double offset : {1.5, 3.5}) {
            if (offset == 3.5 && bar % 2 == 1)
                continue;
            for (const int pitch : chord)
                notes.push_back({bar * 4 + offset, 0.3, pitch, 0.75});
        }
    }
    return makeVersion(
        "atmospheric dub techno chord stabs with delay",
        makePart("Dub chords", true, voice, fx, std::move(notes),
                 {knob("Wave", 0.0, 1.0, 0.0, "%"), knob("Detune", 0.0, 1.0, 0.28, "%"),
                  knob("Sub", 0.0, 1.0, 0.0, "%"), knob("Noise", 0.0, 1.0, 0.02, "%"),
                  knob("Attack", 0.0, 0.2, 0.002, "s"), knob("Decay", 0.05, 2.0, 0.3, "s"),
                  knob("Sustain", 0.0, 1.0, 0.15, "%"), knob("Release", 0.05, 2.5, 0.5, "s"),
                  knob("Chorus", 0.0, 0.8, 0.1, "%"), knob("Dry/wet", 0.0, 0.9, 0.45, "%"),
                  knob("Feedback", 0.0, 0.88, 0.55, "%"), knob("Room", 0.0, 0.8, 0.25, "%"),
                  knob("Cutoff", 250.0, 5000.0, 900.0, "Hz"), knob("Reso", 0.0, 0.9, 0.2, "%"),
                  knob("Env", 0.0, 1.0, 0.3, "%"), knob("Low cut", 30.0, 1200.0, 30.0, "Hz")},
                 0.881));
}

TrackVersion glassBells() {
    const std::string voice = R"(iattack = 0.001 + iK5
p3 = iattack + iK8 + iK6 + 0.05
kidx expseg iK1 + 0.01, iK7, iK1 * 0.3 + 0.01, 1, iK1 * 0.3 + 0.01
a1 foscili 0.3, iFreq, 1, kK2, kidx
a2 foscili 0.3, iFreq * semitone(0.4 * kK3), 1, kK2, kidx
anz noise 2, 0
aclick expseg 1, 0.06, 0.001, 1, 0.001
anz butterbp anz * aclick, 5000, 4000
asig = dcblock(a1 + a2) + anz * kK4
kfe linseg 1, iattack + iK8 + iK6, 0, 1, 0
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(6 * kK15 * (kfe - 0.5) + 8 * kK16 * (iVel - 0.7)), 60, itop
asig zdf_2pole asig, kcut, 0.6 + 7 * kK14
aatt linseg 0, iattack, 1, 1, 1
aenv expseg 1, iattack + iK8, 1, iK6, 0.001, 1, 0.001
aL = asig * (1 - 0.6 * kK14) * aatt * aenv * iVel
aR = aL)";
    const std::string fx = R"(klfo lfo 0.5, 5
atrem = a(1 - kK9 * (0.5 + klfo))
aL = aL * atrem
aR = aL
adum delayr 2
atap deltapi kBeat * 0.75
delayw aL + atap * 0.45
aL = aL + atap * kK10
aR = aR + atap * kK10 * 0.7
aWL, aWR reverbsc aL, aR, 0.6 + 0.37 * kK12, 10000
aL = aL * (1 - kK11 * 0.5) + aWL * kK11
aR = aR * (1 - kK11 * 0.5) + aWR * kK11)";
    constexpr std::array<int, 16> kSequence = {72, 75, 79, 82, 84, 82, 79, 75,
                                               72, 74, 79, 80, 84, 80, 79, 74};
    std::vector<Note> notes;
    for (int i = 0; i < 64; ++i) {
        if (i % 2 != 0 && i % 16 <= 11)
            continue;
        const int pitch = kSequence[static_cast<std::size_t>(i % 16)] - (i / 16 == 3 ? 2 : 0);
        notes.push_back({i / 4.0, 0.25, pitch, i % 4 == 0 ? 0.85 : 0.55});
    }
    return makeVersion("glassy FM bell arpeggio with a long reverb",
                       makePart("Glass bells", true, voice, fx, std::move(notes),
                                {knob("FM amt", 0.0, 6.0, 2.4, ""), knob("Ratio", 1.0, 7.0, 3.5, "x"),
                                 knob("Detune", 0.0, 1.0, 0.1, "%"), knob("Strike", 0.0, 1.0, 0.05, "%"),
                                 knob("Attack", 0.0, 0.1, 0.0, "s"), knob("Decay", 0.08, 1.5, 0.5, "s"),
                                 knob("FM decay", 0.02, 1.5, 0.25, "s"), knob("Hold", 0.0, 0.2, 0.0, "s"),
                                 knob("Tremolo", 0.0, 0.9, 0.0, "%"), knob("Echo", 0.0, 0.7, 0.0, "%"),
                                 knob("Reverb", 0.0, 0.9, 0.45, "%"), knob("Size", 0.0, 1.0, 0.76, "%"),
                                 knob("Cutoff", 800.0, 16000.0, 6000.0, "Hz"),
                                 knob("Reso", 0.0, 1.0, 0.03, "%"), knob("Env", 0.0, 1.0, 0.2, "%"),
                                 knob("Velocity", 0.0, 1.0, 0.2, "%")},
                                1.146));
}

TrackVersion grainCloud() {
    const std::string voice = R"(itone ftgenonce 0, 0, 8192, 10, 1, 0.5, 0.3, 0.25, 0.12, 0.08
iwindow ftgenonce 0, 0, 8192, 20, 2, 1
kscatter = iFreq * kK3
kbase = iFreq - kscatter * 0.5
ksize portk kK1, 0.03, iK1
a1 grain 0.1 * iVel, kbase, kK2, 0.06 * iVel, kscatter, ksize, itone, iwindow, 0.31
a2 grain 0.1 * iVel, kbase * 1.003, kK2 * 1.1, 0.06 * iVel, kscatter, ksize, itone, iwindow, 0.31
a3 grain 0.1 * iVel, kbase * 2, kK2, 0.06 * iVel, kscatter, ksize, itone, iwindow, 0.31
aenv linsegr 0, iK5, 1, iK6, 0
kmove oscili 0.5, kK8
alevel = a(1 - 0.8 * kK7 * (0.5 + kmove))
aoctave = a3 * a(kK4)
aL = (a1 + a2 * 0.4 + aoctave) * aenv * alevel
aR = (a2 + a1 * 0.4 + aoctave) * aenv * alevel)";
    const std::string fx = R"(kmove oscili 1, kK16
itop = (sr < 45000 ? sr * 0.35 : 16000)
kcut limit kK13 * octave(3 * kK15 * kmove), 60, itop
acut = a(kcut)
kq = 0.6 + 5 * kK14
aL zdf_2pole aL * (1 - 0.35 * kK14), acut, kq
aR zdf_2pole aR * (1 - 0.35 * kK14), acut, kq
amod oscili 1, 0.45
acl vdelay3 aL, 12 + 5 * amod, 40
acr vdelay3 aR, 12 - 5 * amod, 40
aL = aL + acl * a(kK9)
aR = aR + acr * a(kK9)
adum delayr 3
atap deltapi kBeat * 0.75
delayw (aL + aR) * 0.5 + atap * 0.5
aecho = atap * a(kK10)
aL = aL + aecho
aR = aR + aecho * 0.8
aWL, aWR reverbsc aL, aR, 0.55 + 0.38 * kK12, 7000
aL = aL * 0.8 + aWL * a(kK11)
aR = aR * 0.8 + aWR * a(kK11))";
    std::vector<Note> notes;
    constexpr std::array<std::array<int, 3>, 4> kChords = {
        {{60, 67, 75}, {60, 68, 75}, {58, 65, 74}, {55, 62, 70}}};
    for (std::size_t bar = 0; bar < kChords.size(); ++bar)
        for (const int pitch : kChords[bar])
            notes.push_back({static_cast<double>(bar) * 4.0, 3.75, pitch, 0.8});
    return makeVersion(
        "slow granular cloud pad, soft and wide",
        makePart("Grain cloud", true, voice, fx, std::move(notes),
                 {knob("Grain size", 0.01, 0.3, 0.09, "s"), knob("Density", 4.0, 60.0, 24.0, ""),
                  knob("Scatter", 0.0, 0.5, 0.01, "x"), knob("Octave", 0.0, 1.0, 0.0, "%"),
                  knob("Attack", 0.01, 3.0, 0.6, "s"), knob("Release", 0.1, 4.0, 1.2, "s"),
                  knob("Swell", 0.0, 1.0, 0.3, "%"), knob("Swell rate", 0.05, 6.0, 0.4, "Hz"),
                  knob("Chorus", 0.0, 1.0, 0.1, "%"), knob("Echo", 0.0, 0.7, 0.0, "%"),
                  knob("Space", 0.0, 1.0, 0.4, "%"), knob("Size", 0.0, 1.0, 0.75, "%"),
                  knob("Tone", 300.0, 9000.0, 3500.0, "Hz"), knob("Reso", 0.0, 1.0, 0.03, "%"),
                  knob("Sweep", 0.0, 1.0, 0.3, "%"), knob("Rate", 0.05, 6.0, 0.3, "Hz")},
                 1.315));
}

TrackVersion pluckedHarp() {
    const std::string voice = R"(p3 = iK6 + 0.1
astring pluck 1.2, iFreq, iFreq, 0, 1
asecond pluck 0.8, iFreq * semitone(0.02 + 0.2 * kK2), iFreq, 0, 1
asoft vco2 0.45, iFreq, 12
anz noise 6, 0
aclick expseg 1, 0.06, 0.001, 1, 0.001
anz butterbp anz * aclick, 3000, 3000
asig = dcblock(astring * (1 - kK1) + asoft * kK1 + asecond * kK2) + anz * kK3
abody1 butterbp asig, 220, 60
abody2 butterbp asig, 510, 110
asig = (asig + (abody1 + abody2) * kK4) * iVel
itop = (sr < 45000 ? sr * 0.35 : 16000)
kbright limit kK13 * octave(3 * kK15 * (iVel - 0.6)), 60, itop
asig zdf_2pole asig, kbright, 0.6 + 8 * kK14
aatt linseg 0, 0.001 + iK5, 1, 1, 1
aenv expseg 1, iK6, 0.01, 0.1, 0.001
kmute linseg 1, iDur, 1, iK8, 1 - iK7, 1, 1 - iK7
asig = asig * (1 - 0.6 * kK14) * aatt * aenv * a(kmute)
ipan = 0.5 + (iNote - 66) * 0.012
aL, aR pan2 asig, ipan)";
    const std::string fx = R"(aL zdf_2pole aL, kK16, 0.7071, 1
aR zdf_2pole aR, kK16, 0.7071, 1
kdrive = 1 + 9 * kK9
aL = tanh(aL * kdrive) / (1 + 3 * kK9)
aR = tanh(aR * kdrive) / (1 + 3 * kK9)
adum delayr 2
atap deltapi kBeat * 0.75
delayw (aL + aR) * 0.5 + atap * 0.45
aWL, aWR reverbsc aL, aR, 0.5 + 0.45 * kK12, 6500
aL = aL + atap * kK10 + aWL * kK11
aR = aR + atap * kK10 * 0.7 + aWR * kK11)";
    constexpr std::array<std::array<int, 6>, 4> kFigures = {{{48, 60, 63, 67, 72, 75},
                                                             {44, 60, 63, 68, 72, 75},
                                                             {51, 58, 63, 67, 70, 75},
                                                             {46, 58, 62, 65, 70, 74}}};
    constexpr std::array<double, 6> kStarts = {0.0, 0.75, 1.5, 2.0, 2.75, 3.25};
    std::vector<Note> notes;
    for (std::size_t bar = 0; bar < kFigures.size(); ++bar)
        for (std::size_t i = 0; i < kStarts.size(); ++i)
            notes.push_back({static_cast<double>(bar) * 4.0 + kStarts[i], 0.5, kFigures[bar][i],
                             i == 0 ? 0.95 : 0.6 + 0.05 * static_cast<double>(i % 3)});
    return makeVersion(
        "warm plucked harp with a wooden body, slow broken chords",
        makePart("Wood harp", true, voice, fx, std::move(notes),
                 {knob("Soft", 0.0, 1.0, 0.1, "%"), knob("2nd string", 0.0, 1.0, 0.1, "%"),
                  knob("Pick", 0.0, 1.0, 0.03, "%"), knob("Body", 0.0, 3.0, 1.0, "x"),
                  knob("Attack", 0.0, 0.08, 0.0, "s"), knob("Decay", 0.2, 3.0, 1.4, "s"),
                  knob("Mute", 0.0, 1.0, 0.3, "%"), knob("Release", 0.01, 0.8, 0.2, "s"),
                  knob("Drive", 0.0, 1.0, 0.0, "%"), knob("Echo", 0.0, 0.7, 0.0, "%"),
                  knob("Room", 0.0, 0.7, 0.2, "%"), knob("Room size", 0.0, 1.0, 0.62, "%"),
                  knob("Bright", 400.0, 9000.0, 2600.0, "Hz"), knob("Reso", 0.0, 1.0, 0.03, "%"),
                  knob("Velocity", 0.0, 1.0, 0.4, "%"), knob("Low cut", 30.0, 1000.0, 30.0, "Hz")},
                 1.291));
}

} // namespace

std::vector<TrackVersion> exampleTracks() {
    return {houseKit(), discoBass(), dubChords(), glassBells(), grainCloud(), pluckedHarp()};
}

} // namespace octet::csound
