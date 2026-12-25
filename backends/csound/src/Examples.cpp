#include "Examples.h"
#include <algorithm>
#include <array>
#include <utility>

namespace octet::csound {
namespace {

// The gain of each part comes from a check at 120 BPM and 48 kHz. A test compares the constants with the
// check.

Part makePart(std::string title, bool pitched, std::string voice, std::string fx, std::vector<Note> notes,
              std::array<Knob, kKnobCount> knobs, double gain) {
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
  p3 = 0.45 * iK1
  kp expseg 160 * iK2, 0.08, 46 * iK2, p3, 44 * iK2
  ae expseg 1, p3, 0.001
  a1 oscili ae * iVel * 0.9, kp
elseif iNote == 39 then
  p3 = 0.22 * iK1
  an rand 1
  af butterbp an, 1300 * iK2, 900
  ae expseg 1, p3, 0.001
  a1 = af * ae * iVel * 1.4
elseif iNote == 46 then
  p3 = 0.3 * iK1
  an rand 1
  af butterhp an, 7000 * iK2
  ae expseg 1, p3, 0.001
  a1 = af * ae * iVel * 0.35
else
  p3 = 0.05 * iK1
  an rand 1
  af butterhp an, 8000 * iK2
  ae expseg 1, p3, 0.001
  a1 = af * ae * iVel * 0.3
endif
aL = a1
aR = a1)";
    const std::string fx = R"(aL = tanh(aL * (1 + kK3 * 6)) / (1 + kK3 * 1.5)
aR = tanh(aR * (1 + kK3 * 6)) / (1 + kK3 * 1.5)
aWL, aWR reverbsc aL, aR, 0.7, 9000
aL = aL + aWL * kK4
aR = aR + aWR * kK4)";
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
                                {knob("Decay", 0.5, 2.0, 1.0, "x"), knob("Tone", 0.6, 1.6, 1.0, "x"),
                                 knob("Drive", 0.0, 1.0, 0.1, "%"), knob("Room", 0.0, 0.5, 0.08, "%")},
                                0.54));
}

TrackVersion discoBass() {
    const std::string voice = R"(kenv linsegr 0, 0.003, 1, iK3, 0.25, 0.05, 0
asaw vco2 0.5 * iVel, iFreq
kfe expseg 1, 0.14, 0.001, 1, 0.001
kcut limit kK1 + 1800 * iVel * kfe, 40, 16000
aflt moogladder asaw, kcut, kK2
aL = aflt * kenv
aR = aflt * kenv)";
    const std::string fx = R"(aL = tanh(aL * (1 + kK4 * 5)) / (1 + kK4)
aR = tanh(aR * (1 + kK4 * 5)) / (1 + kK4))";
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
                 {knob("Cutoff", 150.0, 3000.0, 520.0, "Hz"), knob("Reso", 0.0, 0.9, 0.45, "%"),
                  knob("Decay", 0.05, 0.5, 0.16, "s"), knob("Drive", 0.0, 1.0, 0.25, "%")},
                 0.95));
}

TrackVersion dubChords() {
    const std::string voice = R"(kenv linsegr 0, 0.004, 1, 0.3, 0.15, iK4, 0
a1 vco2 0.25 * iVel, iFreq
a2 vco2 0.25 * iVel, iFreq * 1.008
a3 vco2 0.25 * iVel, iFreq * 0.992
kfe expseg 1, 0.25, 0.001, 1, 0.001
kcut limit kK1 + 1200 * kfe, 60, 16000
aflt moogladder (a1 + a2 + a3) * kenv, kcut, 0.2
aL = aflt
aR = aflt)";
    const std::string fx = R"(kdt port kBeat * 0.75, 0.05
kdt limit kdt, 0.02, 2.9
adl delayr 3
atl deltapi kdt
  delayw aL + atl * kK3
adr delayr 3
atr deltapi kdt
  delayw aR + atr * kK3
aL = aL + atl * kK2
aR = aR + atr * kK2
aWL, aWR reverbsc aL, aR, 0.8, 8000
aL = aL + aWL * 0.25
aR = aR + aWR * 0.25)";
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
                 {knob("Cutoff", 250.0, 5000.0, 900.0, "Hz"), knob("Dry/wet", 0.0, 0.9, 0.45, "%"),
                  knob("Feedback", 0.0, 0.88, 0.55, "%"), knob("Release", 0.05, 2.5, 0.5, "s")},
                 1.15));
}

TrackVersion glassBells() {
    const std::string voice = R"(p3 = iK2 + 0.05
kenv expseg 1, iK2, 0.001, 1, 0.001
kidx expseg iK1 + 0.01, 0.25, iK1 * 0.3 + 0.01, 1, iK1 * 0.3 + 0.01
asig foscili 0.3 * iVel * kenv, iFreq, 1, 3.5, kidx
aL = asig
aR = asig)";
    const std::string fx = R"(klfo lfo 0.5, 5
ktr = 1 - kK4 * (0.5 + klfo)
aL = aL * ktr
aR = aR * ktr
aWL, aWR reverbsc aL, aR, 0.88, 10000
aL = aL * (1 - kK3 * 0.5) + aWL * kK3
aR = aR * (1 - kK3 * 0.5) + aWR * kK3)";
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
                                {knob("FM amt", 0.0, 6.0, 2.4, ""), knob("Decay", 0.08, 1.5, 0.5, "s"),
                                 knob("Reverb", 0.0, 0.9, 0.45, "%"), knob("Tremolo", 0.0, 0.9, 0.0, "%")},
                                1.8));
}

TrackVersion grainCloud() {
    const std::string voice = R"(itone ftgenonce 0, 0, 8192, 10, 1, 0.5, 0.3, 0.25, 0.12, 0.08
iwindow ftgenonce 0, 0, 8192, 20, 2, 1
kenv linsegr 0, 0.6, 1, 1.2, 0
kscatter = iFreq * kK3
a1 grain 0.1 * iVel, iFreq, kK2, 0.06 * iVel, kscatter, kK1, itone, iwindow, 0.4
a2 grain 0.1 * iVel, iFreq * 1.003, kK2 * 1.1, 0.06 * iVel, kscatter, kK1, itone, iwindow, 0.4
aL = (a1 + a2 * 0.4) * kenv
aR = (a2 + a1 * 0.4) * kenv)";
    const std::string fx = R"(aL zdf_2pole aL, kK4, 0.7071
aR zdf_2pole aR, kK4, 0.7071
aWL, aWR reverbsc aL, aR, 0.85, 7000
aL = aL * 0.8 + aWL * 0.4
aR = aR * 0.8 + aWR * 0.4)";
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
                  knob("Scatter", 0.0, 0.5, 0.01, "x"), knob("Tone", 300.0, 9000.0, 3500.0, "Hz")},
                 1.15));
}

TrackVersion pluckedHarp() {
    const std::string voice = R"(p3 = iK2 + 0.1
kenv expseg 1, iK2, 0.01, 0.1, 0.001
astring pluck 1.2 * iVel, iFreq, iFreq, 0, 1
itop = (sr < 36000 ? sr * 0.45 : 16000)
kbright limit kK1 * (0.4 + iVel), 60, itop
astring zdf_2pole astring, kbright, 0.7071
abody1 butterbp astring, 220, 60
abody2 butterbp astring, 510, 110
asig = (astring + (abody1 + abody2) * kK3) * kenv
ipan = 0.5 + (iNote - 66) * 0.012
aL, aR pan2 asig, ipan)";
    const std::string fx = R"(aWL, aWR reverbsc aL, aR, 0.78, 6500
aL = aL + aWL * kK4
aR = aR + aWR * kK4)";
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
                 {knob("Bright", 400.0, 9000.0, 2600.0, "Hz"), knob("Decay", 0.2, 3.0, 1.4, "s"),
                  knob("Body", 0.0, 3.0, 1.0, "x"), knob("Room", 0.0, 0.7, 0.2, "%")},
                 1.12));
}

} // namespace

std::vector<TrackVersion> exampleTracks() {
    return {houseKit(), discoBass(), dubChords(), glassBells(), grainCloud(), pluckedHarp()};
}

} // namespace octet::csound
