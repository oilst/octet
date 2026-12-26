// The sound modules (F8, F10): they must give the sound of the original code, at each sample rate.
#include "../../backends/csound/src/CsoundInstrument.h"
#include "../../backends/csound/src/OpcodeTable.h"
#include "../../backends/csound/src/RandomScope.h"
#include "../../backends/csound/src/RateConverter.h"
#include "../../backends/csound/src/ReferenceText.h"
#include "AllocationWatch.h"
#include "CsoundTestSupport.h"
#include "ModuleParts.h"
#include "airwindows.h"
#include "cloudseed/DSP/ReverbController.h"
#include "cloudseed/Programs.h"
#include "plaits/dsp/engine/chord_engine.h"
#include "rings/dsp/fx/reverb.h"
#include "warps/dsp/modulator.h"
#include <catch2/catch_test_macros.hpp>
#include <numbers>
#include <random>
#include <set>

using namespace octet;
using namespace octet::test;

namespace {

constexpr std::array<double, kKnobCount> kKnobs = {0.5, 0.5, 0.5, 0.5}; // the parts have 4 knobs

double frequencyOf(double note) {
    return 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
}

/// One long note of syn_chord without an envelope.
Stereo playChord(int note, const std::string& arguments, double sampleRate = 48000.0, double seconds = 1.0) {
    const Part part = makeTestPart("aL syn_chord 1, iFreq, " + arguments + "\naR = aL");
    const auto instrument = load(part, sampleRate);
    REQUIRE(instrument);
    return render(*instrument, {{0, note, 0.8F, seconds + 1.0}}, static_cast<int>(seconds * sampleRate),
                  {512}, kKnobs);
}

/// One note at 48 kHz, for example of an opcode with "aL syn_...".
std::vector<float> play(const std::string& voice, int note = 57, double length = 2.0, double seconds = 1.5,
                        const std::string& fx = "", double sampleRate = 48000.0) {
    const auto instrument = load(makeTestPart(voice, fx), sampleRate);
    REQUIRE(instrument);
    return render(*instrument, {{0, note, 1.0F, length}}, static_cast<int>(seconds * sampleRate), {512}, kKnobs)
        .left;
}

/// The level of one frequency, with a Hann window.
double levelAt(const std::vector<float>& audio, double frequency, double sampleRate) {
    double real = 0.0;
    double imaginary = 0.0;
    const auto size = static_cast<double>(audio.size());
    for (std::size_t i = 0; i < audio.size(); ++i) {
        const auto position = static_cast<double>(i);
        const double window = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * position / size);
        const double phase = 2.0 * std::numbers::pi * frequency * position / sampleRate;
        real += window * audio[i] * std::cos(phase);
        imaginary += window * audio[i] * std::sin(phase);
    }
    return 4.0 * std::hypot(real, imaginary) / size;
}

double peakOf(const std::vector<float>& audio) {
    double peak = 0.0;
    for (const float sample : audio)
        peak = std::max(peak, std::abs(static_cast<double>(sample)));
    return peak;
}

double sineAt(double frequency, double seconds) {
    return std::sin(2.0 * std::numbers::pi * frequency * seconds);
}

/// Converts one second of a sine.
std::vector<float> convertSine(int inputRate, int outputRate, double frequency) {
    const csound::RateTable table(inputRate, outputRate);
    csound::RateConverter converter;
    converter.start(table);
    std::vector<float> output;
    int position = 0;
    while (static_cast<int>(output.size()) < outputRate) {
        while (converter.needsInput())
            converter.push(
                static_cast<float>(sineAt(frequency, static_cast<double>(position++) / inputRate)));
        output.push_back(converter.take());
    }
    return output;
}

} // namespace

TEST_CASE("The conversion of the sample rate keeps the time and the level", "[csound][modules]") {
    for (const int moduleRate : {48000, 96000})
        for (const int rate : {22050, 31999, 44100, 48000, 88200, 96000, 192000, 384000})
            for (const bool toModule : {true, false}) {
                const int from = toModule ? rate : moduleRate;
                const int to = toModule ? moduleRate : rate;
                INFO(from << " Hz to " << to << " Hz");
                const std::vector<float> audio = convertSine(from, to, 1000.0);
                double error = 0.0;
                for (std::size_t i = 200; i < audio.size(); ++i) // the filter starts in silence
                    error = std::max(error, std::abs(audio[i] - sineAt(1000.0, static_cast<double>(i) / to)));
                CHECK(error < 0.01);
                if (from > to * 3 / 2) // a tone that the lower rate cannot have
                    CHECK(rms(convertSine(from, to, 0.62 * to), 200, 10000) < 0.002);
            }
}

TEST_CASE("The chord module gives the samples of the original engine", "[csound][modules]") {
    const std::string arguments = "5, 0.4, 0.33";
    const Stereo audio = playChord(57, arguments);

    std::array<char, 512> memory{};
    plaits::ChordEngine engine;
    stmlib::BufferAllocator allocator(memory.data(), memory.size());
    engine.Init(&allocator);
    engine.Reset();
    plaits::EngineParameters parameters{};
    parameters.trigger = plaits::TRIGGER_LOW;
    parameters.note = static_cast<float>(57.0 + 12.0 * std::log2(47872.34 / 48000.0));
    parameters.harmonics = static_cast<float>(5.5 / 11.0 / 1.02);
    parameters.timbre = 0.4F;
    parameters.morph = 0.33F;
    std::array<float, 12> out{};
    std::array<float, 12> aux{};
    bool isEnveloped = false;
    for (int i = 0; i < 96; ++i)
        engine.Render(parameters, out.data(), aux.data(), 4, &isEnveloped);
    std::vector<float> original;
    while (original.size() < 40000) {
        engine.Render(parameters, out.data(), aux.data(), out.size(), &isEnveloped);
        original.insert(original.end(), out.begin(), out.end());
    }
    // The first sample of the engine can be 0, so look for the start by comparison.
    const int start = firstSound(audio.left);
    REQUIRE(start >= 0);
    const auto offset = static_cast<std::size_t>(start - firstSound(original));
    double error = 0.0;
    for (std::size_t i = 0; i < 40000; ++i)
        error = std::max(error, std::abs(static_cast<double>(audio.left[offset + i]) - original[i]));
    CHECK(error < 1.0e-4); // the backend calculates the frequency with a different rounding
}

TEST_CASE("The chord module is in tune at each sample rate", "[csound][modules]") {
    // The original tunes its saws 3.5 cents lower and its soft waves 3.5 cents higher.
    for (const double sampleRate : {44100.0, 48000.0, 96000.0})
        for (const int note : {36, 60, 84})
            for (const char* wave : {"0.33", "0.8"}) {
                const Stereo audio = playChord(note, std::string("0, 0.4, ") + wave, sampleRate);
                double best = 0.0;
                double bestCents = 0.0;
                for (double cents = -20.0; cents <= 20.0; cents += 1.0) {
                    const double level =
                        levelAt(audio.left, frequencyOf(note + cents / 100.0), sampleRate);
                    if (level > best) {
                        best = level;
                        bestCents = cents;
                    }
                }
                INFO(sampleRate << " Hz, note " << note << ", wave " << wave);
                CHECK(std::abs(bestCents) <= 5.0);
            }
}

TEST_CASE("Each chord number plays the notes of its chord", "[csound][modules]") {
    const std::array<std::vector<int>, 11> chords = {{{12},
                                                      {7, 12},
                                                      {5, 7, 12},
                                                      {3, 7, 12},
                                                      {3, 7, 10},
                                                      {3, 10, 14},
                                                      {3, 10, 17},
                                                      {2, 9, 16},
                                                      {4, 11, 14},
                                                      {4, 7, 11},
                                                      {4, 7, 12}}};
    for (std::size_t chord = 0; chord < chords.size(); ++chord) {
        const Stereo audio = playChord(60, std::to_string(chord) + ", 0.4, 0.4");
        const std::set<int> notes(chords[chord].begin(), chords[chord].end());
        const double root = levelAt(audio.left, frequencyOf(60), 48000.0);
        for (int semitone = 1; semitone <= 18; ++semitone) {
            INFO("chord " << chord << ", semitone " << semitone);
            // From 12 semitones on, there are also the harmonics of the lower notes.
            const bool isNote = notes.contains(semitone);
            const bool isHarmonic = semitone == 12 || notes.contains(semitone - 12);
            const double level = levelAt(audio.left, frequencyOf(60 + semitone), 48000.0);
            if (isNote)
                CHECK(level > 0.1 * root);
            else if (!isHarmonic)
                CHECK(level < 0.03 * root);
        }
    }
}

TEST_CASE("The chord module has its level from the first sample", "[csound][modules]") {
    // Without the run-in, the soft waves start with a pulse that is ten times too loud.
    for (const int note : {24, 36, 48, 60, 72})
        for (const char* wave : {"0", "0.33", "0.47", "0.55", "0.6", "0.7", "1"})
            for (const char* inversion : {"0", "0.4", "0.6"}) {
                const Stereo audio =
                    playChord(note, std::string("5, ") + inversion + ", " + wave, 48000.0, 0.25);
                INFO("note " << note << ", wave " << wave << ", inversion " << inversion);
                CHECK(peakOf(audio.left) < 1.2);
                CHECK(peakOf(audio.left) > 0.4);
            }
}

TEST_CASE("The reverb module gives the samples of the original after a constant delay", "[csound][modules]") {
    const std::string voice = "aenv linseg 1, 0.1, 0, 1, 0\naL oscili 0.5 * aenv, iFreq\n"
                              "aR vco2 0.3, iFreq\naR = aR * aenv";
    const auto dry = load(makeTestPart(voice));
    const auto wet = load(makeTestPart(voice, "aL, aR fx_space aL, aR, 0.5, 0.8, 0.5"));
    REQUIRE((dry && wet));
    const std::vector<NoteEvent> events = {{100, 60, 0.8F, 0.5}};
    constexpr std::size_t kLength = 24000;
    const Stereo input = render(*dry, events, kLength, {512}, kKnobs);
    const Stereo output = render(*wet, events, kLength, {512}, kKnobs);

    // The backend delays its output, so the module starts after the first sample of the render. The start
    // decides the slow movement inside the reverb.
    constexpr std::size_t kDelay = 26; // a block of 24 samples, and 2 for the conversion of other rates
    double smallest = 1.0;
    for (std::size_t start = 0; start <= 64; ++start) {
        std::vector<std::uint16_t> memory(32768);
        struct Zeroed { // the original does not set all of its members
            rings::Reverb reverb;
        };
        const auto original = std::make_unique<Zeroed>();
        rings::Reverb& reverb = original->reverb;
        reverb.Init(memory.data());
        reverb.set_amount(1.0F);
        reverb.set_input_gain(0.1F);
        reverb.set_time(static_cast<float>(0.35 + 0.63 * 0.5));
        reverb.set_diffusion(static_cast<float>(0.75 * 0.8));
        reverb.set_lp(static_cast<float>(0.1 + 0.88 * 0.5));
        const auto skip = static_cast<std::ptrdiff_t>(start);
        std::vector<float> left(input.left.begin() + skip, input.left.end());
        std::vector<float> right(input.right.begin() + skip, input.right.end());
        reverb.Process(left.data(), right.data(), left.size());
        double error = 0.0;
        for (std::size_t i = 0; i + kDelay < left.size(); ++i)
            error = std::max({error, std::abs(output.left[start + i + kDelay] - 2.0 * left[i]),
                              std::abs(output.right[start + i + kDelay] - 2.0 * right[i])});
        smallest = std::min(smallest, error);
    }
    CHECK(smallest <= 1.0e-6);
    CHECK(rms(output.left, 0, kLength) > 0.01);
}

TEST_CASE("The reverb module has the same length at each sample rate", "[csound][modules]") {
    const Part part = makeTestPart("aL noise 0.3, 0\naR noise 0.3, 0",
                                   "aL, aR fx_space aL, aR, 0.5, 0.8, 0.5");
    for (const double sampleRate : {22050.0, 44100.0, 48000.0, 96000.0}) {
        const auto instrument = load(part, sampleRate);
        REQUIRE(instrument);
        const int second = static_cast<int>(sampleRate);
        const Stereo audio = render(*instrument, {{0, 60, 0.8F, 1.0}}, 4 * second, {512}, kKnobs);
        // The text for the model says 3 s for a fall of 60 dB, so 1.5 s have about 30 dB.
        const double fall = rms(audio.left, second * 11 / 10, second / 10) /
                            rms(audio.left, second * 26 / 10, second / 10);
        INFO(sampleRate << " Hz: " << 20.0 * std::log10(fall) << " dB in 1.5 s");
        CHECK(20.0 * std::log10(fall) > 22.0);
        CHECK(20.0 * std::log10(fall) < 34.0);
    }
}

TEST_CASE("Each module makes a sound, and a reset is equal to a new load", "[csound][modules]") { // H2, H3
    const auto usages = moduleUsages();
    REQUIRE(usages.size() == 47);
    for (const csound::OpcodeUsage& usage : usages) {
        INFO(usage.name);
        const Part part = modulePart(usage);
        const auto instrument = load(part);
        REQUIRE(instrument);
        const Stereo audio = render(*instrument, eventsOf(part), 48000, {512}, kKnobs);
        CHECK(rms(audio.left, 0, 48000) > 0.005);
        CHECK(rms(audio.right, 0, 48000) > 0.005);
        CHECK(peakOf(audio.left) < 1.5);
        CHECK(resetEqualsLoad(part, 50003));
    }
}

TEST_CASE("Each source is in tune at each sample rate", "[csound][modules]") {
    // The arguments give a sound with harmonic partials. The other sources have no fixed pitch.
    const std::map<std::string, std::string> calls = {
        {"syn_analog", "0, 0.5, 0.5"},
        {"syn_vcf", "4, 0.2, 0.5"},
        {"syn_phase", "1, 0.3, 0.5"},
        {"syn_fold", "0.2, 0.5, 0"},
        {"syn_fm", "1, 0.2, 0"},
        {"syn_sixfm", "17, 0.5, 0.5"},
        {"syn_formant", "600, 0, 0.5"},
        {"syn_additive", "0.05, 0, 0.2"},
        {"syn_wave", "0, 0.3, 0.3"},
        {"syn_terrain", "0, 0.2, 0.5"},
        {"syn_vowel", "0.3, 0.5, 0"},
        {"syn_pluck", "0.25, 0.5, 0.6"},
        {"syn_bar", "0.25, 0.4, 0.7"},
        {"syn_struck", "0.5, 0.4, 0.25, 0.4, 0.7, 0.3"},
        {"syn_bowed", "0.4, 0.25, 0.3, 0.6, 0.3"},
        {"syn_grains", "12, 0.5, 0.2, 0.25, 0"},
    };
    for (const auto& [name, arguments] : calls) {
        const bool isStereo = name == "syn_struck" || name == "syn_bowed" || name == "syn_grains";
        const Part part = makeTestPart((isStereo ? "aL, aR " : "aL ") + name + " 0.5, iFreq, " + arguments +
                                       "\naR = aL");
        for (const double sampleRate : {44100.0, 48000.0, 96000.0})
            for (const int note : {40, 57, 69}) {
                const auto instrument = load(part, sampleRate);
                REQUIRE(instrument);
                Stereo audio = render(*instrument, {{0, note, 0.8F, 2.0}}, static_cast<int>(1.5 * sampleRate),
                                      {512}, kKnobs);
                audio.left.erase(audio.left.begin(), audio.left.begin() + static_cast<int>(0.3 * sampleRate));
                double best = 0.0;
                double bestCents = 0.0;
                for (double cents = -30.0; cents <= 30.0; cents += 2.0) {
                    double level = 0.0;
                    for (int harmonic = 1; harmonic <= 4; ++harmonic)
                        level +=
                            levelAt(audio.left, harmonic * frequencyOf(note + cents / 100.0), sampleRate);
                    if (level > best) {
                        best = level;
                        bestCents = cents;
                    }
                }
                INFO(name << ", " << sampleRate << " Hz, note " << note);
                CHECK(std::abs(bestCents) <= 6.0);
            }
    }
}

TEST_CASE("A ratio is the ratio of the two frequencies", "[csound][modules]") {
    for (const auto& [ratio, partial] : {std::pair(0.5, 1.5), {1.5, 2.5}, {2.0, 3.0}, {3.5, 4.5}}) {
        const Part part =
            makeTestPart("aL syn_fm 0.5, iFreq, " + std::to_string(ratio) + ", 0.25, 0\naR = aL");
        const Stereo audio = render(*load(part), {{0, 57, 0.8F, 2.0}}, 48000, {512}, kKnobs);
        INFO(ratio);
        const double level = levelAt(audio.left, 220.0 * partial, 48000.0);
        CHECK(level > 0.02);
        CHECK(level > 5.0 * levelAt(audio.left, 220.0 * (partial + 0.23), 48000.0));
    }
}

TEST_CASE("The level of a source agrees with its amplitude", "[csound][modules]") {
    for (const csound::OpcodeUsage& usage : moduleUsages()) {
        if (!usage.arguments.starts_with("kamp"))
            continue;
        for (const char* value : {"0.3", "0.5", "0.7"})
            for (const int note : {40, 60}) {
                const Part part = modulePart(usage, [&](const std::string& name) {
                    const std::string usual = usualValue(name);
                    return name == "kamp" ? "0.5" : usual == "0.5" ? value : usual;
                });
                const auto instrument = load(part);
                REQUIRE(instrument);
                const Stereo audio = render(*instrument, {{0, note, 1.0F, 2.0}}, 96000, {512}, kKnobs);
                INFO(usage.name << ", " << value << ", note " << note);
                CHECK(peakOf(audio.left) > 0.5 * 0.22);
                CHECK(peakOf(audio.left) < 0.5 * 2.2);
            }
    }
}

TEST_CASE("Each FM patch sounds and stops after the release", "[csound][modules]") {
    for (int patch = 0; patch < 32; ++patch) {
        const Part part = makeTestPart("aenv linsegr 1, 1, 1, 0.5, 0\naL syn_sixfm 0.5, iFreq, " +
                                       std::to_string(patch) + ", 0.5, 0.5\naL = aL * aenv\naR = aL");
        const auto instrument = load(part);
        REQUIRE(instrument);
        const Stereo audio = render(*instrument, {{0, 57, 0.8F, 1.0}}, 96000, {512}, kKnobs);
        INFO("patch " << patch);
        CHECK(peakOf(audio.left) > 0.15);
        CHECK(peakOf(audio.left) < 1.1);
        CHECK(rms(audio.left, 80000, 16000) == 0.0);
    }
}

TEST_CASE("The gate falls by 20 dB in the time of its argument", "[csound][modules]") {
    for (const double seconds : {0.1, 0.5, 2.0}) {
        const Part part = makeTestPart("p3 = 8\nasig oscili 0.5, 400\naL lpgate asig, " +
                                       std::to_string(seconds) + ", 1\naR = aL");
        const Stereo audio = render(*load(part), {{0, 60, 0.8F, 8.0}}, 3 * 48000, {512}, kKnobs);
        const auto levelAtTime = [&](double time) {
            return rms(audio.left, static_cast<int>(time * 48000.0), 960);
        };
        const double fall = 20.0 * std::log10(levelAtTime(0.02) / levelAtTime(0.02 + seconds));
        INFO(seconds << " s: " << fall << " dB");
        CHECK(fall > 16.0);
        CHECK(fall < 25.0);
    }
}

TEST_CASE("The wet signal of each effect has the level of its input", "[csound][modules]") {
    // The original stretch mode was silent, because a line of its code was missing.
    const std::map<std::string, std::string> calls = {
        {"fx_grains", "0.3, 0.6, 0, 0.6, 0.5, 0.3, 0, 0"}, {"fx_stretch", "0.3, 0.5, 0, 0, 0, 0, 0"},
        {"fx_looper", "0.3, 0.5, 0, 0, 0, 0, 0"},          {"fx_spectral", "0, 0, 0, 0.3, 0, 0"},
        {"fx_space", "0.5, 0.8, 0.5"},
        {"fx_texture", "12, 0.6, 0.46, 0.35, 0, 0, 0.45, 0"},
        {"fx_echo", "0.375, 0.6, 0.45, 0"},
        {"fx_tape", "0.4, 0.6, 0.6"},
        {"fx_drive", "0.25"},
        {"fx_drift", "11, 0.35, 0.4"},
        {"fx_hall", "4, 0.55"},
        {"fx_plate", "10, 1"},
        {"fx_fold", "0.5, 0.6"},
        {"fx_ring", "165, 0.55, 0.7"},
        {"fx_shift", "2, -2, 0.45"},
    };
    for (const auto& [name, arguments] : calls) {
        const Part part = makeTestPart("aL vco2 0.2, iFreq\naR = aL",
                                       "aX, aY " + name + " aL, aR, " + arguments + "\naR = aX");
        const Stereo audio = render(*load(part), {{0, 57, 0.8F, 4.0}}, 4 * 48000, {512}, kKnobs);
        const double wet = rms(audio.right, 96000, 90000) / rms(audio.left, 96000, 90000);
        INFO(name << ": " << 20.0 * std::log10(wet) << " dB");
        CHECK(wet > 0.6);
        CHECK(wet < 1.7);
    }
}

/// The most notes of the most expensive sources, with the most expensive effects.
TEST_CASE("Sixteen notes of each expensive source stay below the limit of the check", "[csound][modules]") {
    if (!AllocationWatch::kWorks)
        SKIP("Code with a sanitizer is too slow for this measurement.");
    for (const char* source : {"aL, aR syn_struck 0.1, iFreq, kK1, 0.5, kK2, 0.5, 0.8, 0.3",
                               "aL, aR syn_blown 0.1, iFreq, 0.8, 0.4, kK1, kK2, 0.4, 0.8, 0.3",
                               "aL syn_fm 0.1, iFreq, 1, kK1, kK2\naR = aL",
                               "aL, aR syn_grains 0.1, iFreq, 40, 1, kK1, kK2, 3"}) {
        Part part = makeTestPart(source, "aX, aY fx_spectral aL, aR, 0, 0, 0, 0.5, 0, 0\n"
                                         "aS, aT fx_space aX, aY, 0.5, 0.8, 0.5\n"
                                         "aL = aX + aS * kK3\naR = aY * kK4 + aT * kK3");
        part.notes.clear();
        for (int i = 0; i < 16; ++i)
            part.notes.push_back({0.0, 4.0, 40 + 2 * i, 0.8});
        const CheckResult result = backend().check({.part = part});
        INFO(source << ": " << result.error << ", load " << result.cpuLoad);
        CHECK(result.cpuLoad > 0.0);
        CHECK(result.cpuLoad < 0.25);
    }
}

TEST_CASE("The modules are stable for all arguments", "[csound][modules]") {
    // These modules of F8 are louder than the others when their arguments jump. Measured in 400 rounds: 36.5,
    // 14.8 and 8.5.
    const std::map<std::string_view, double> loudest = {
        {"syn_noise", 40.0}, {"syn_pluck", 16.0}, {"fx_space", 9.0}};
    for (const csound::OpcodeUsage& usage : moduleUsages()) {
        // Each module has its own numbers, so a new module does not change the numbers of the others.
        std::seed_seq seed(usage.name.begin(), usage.name.end());
        std::mt19937 random(seed);
        const auto number = [&random](double low, double high) {
            return std::to_string(std::uniform_real_distribution(low, high)(random));
        };
        for (int round = 0; round < 40; ++round) {
            // Values far outside the ranges, which also move from one end to the other while the note sounds.
            // The guard limits them.
            Part part = modulePart(usage, [&](const std::string& name) -> std::string {
                if (name.starts_with("a"))
                    return "(" + usualValue(name) + " * " + number(1.0, 100.0) + ")";
                const bool isEffect = usage.family == csound::OpcodeFamily::moduleEffect;
                if (name.starts_with("i"))
                    return (isEffect ? "(1 * " : "(iVel * ") + number(-5.0, 40.0) + ")";
                const bool isPitch = name == "kfreq" || name == "kformant";
                const bool isShift = name == "kleft" || name == "kright";
                const double most = isPitch ? 30000.0 : isShift ? 3000.0 : name == "kamp" ? 1.0 : 3.0;
                return "(kjump * " + number(-most, most) + " + " + number(-most, most) + ")";
            });
            for (CodeSection& section : part.code)
                if (section.text.find(usage.name) != std::string::npos)
                    section.text = "kjump = (timeinsts() % 0.02 < 0.01 ? 0 : 1)\n" + section.text;
            INFO(part.code[0].text << "\n" << part.code[1].text);
            const auto instrument = load(part, std::array{48000.0, 44100.0, 96000.0}[round % 3]);
            REQUIRE(instrument);
            const Stereo audio = render(*instrument, {{0, 60, 0.8F, 0.4}}, 24000, {512}, kKnobs);
            CHECK_FALSE(instrument->failed());
            const auto found = loudest.find(usage.name);
            CHECK(peakOf(audio.left) < (found == loudest.end() ? 8.0 : found->second));
        }
    }
}

namespace {

/// The strongest frequency near a frequency, in cents from it.
double centsFrom(const std::vector<float>& audio, double frequency, double range) {
    double best = 0.0;
    double bestCents = 0.0;
    for (double cents = -range; cents <= range; cents += 3.0) {
        const double level = levelAt(audio, frequency * std::exp2(cents / 1200.0), 48000.0);
        if (level > best) {
            best = level;
            bestCents = cents;
        }
    }
    return bestCents;
}

double decibels(double ratio) {
    return 20.0 * std::log10(ratio);
}

const std::string kClick = "kex expseg 1, 0.005, 0.001, 1, 0.001\nasig noise 0.8, 0\nasig = asig * kex\n";

} // namespace

TEST_CASE("Bars and stiff strings are in tune for each structure", "[csound][modules]") {
    // The originals move the lowest partial: the bar up to 600 cents down, the string up to 250 cents up.
    for (const int note : {45, 57})
        for (const char* structure : {"0.25", "0.33", "0.4", "0.5", "0.6", "0.7", "0.85"}) {
            INFO("note " << note << ", structure " << structure);
            std::vector<float> bar =
                play(std::string("aL syn_bar 0.5, iFreq, ") + structure + ", 0.5, 0.75\naR = aL", note);
            CHECK(std::abs(centsFrom(bar, frequencyOf(note), 300.0)) <= 6.0);
            std::vector<float> string =
                play(kClick + "aL, aR res_string asig, iFreq, " + structure + ", 0.5, 0.65, 0.3", note);
            string.erase(string.begin(), string.begin() + 2000);
            CHECK(std::abs(centsFrom(string, frequencyOf(note), 300.0)) <= 15.0);
        }
}

TEST_CASE("Equal plucks have almost the same level", "[csound][modules]") {
    // The original starts the string with random noise, and equal notes differed by up to 14 dB.
    const auto instrument = load(makeTestPart("aL syn_pluck 0.5, iFreq, 0.25, 0.5, 0.5\naR = aL"));
    REQUIRE(instrument);
    for (const int note : {38, 50, 57, 66, 74}) {
        std::vector<NoteEvent> events;
        for (int i = 0; i < 12; ++i)
            events.push_back({i * 24000, note, 0.8F, 0.45});
        instrument->reset();
        const Stereo audio = render(*instrument, events, 12 * 24000, {512}, kKnobs);
        double lowest = 1.0;
        double highest = 0.0;
        for (int i = 0; i < 12; ++i) {
            const double level = rms(audio.left, i * 24000 + 200, 14000);
            lowest = std::min(lowest, level);
            highest = std::max(highest, level);
        }
        INFO("note " << note << ": " << decibels(highest / lowest) << " dB");
        CHECK(decibels(highest / lowest) < 5.0);
    }
}

TEST_CASE("The bow and the breath continue in the release", "[csound][modules]") {
    for (const char* source : {"syn_bowed 0.5, iFreq, 0.4, 0.5, 0.6, 0.8, 0.3",
                               "syn_blown 0.5, iFreq, 0.8, 0.4, 0.4, 0.25, 0.4, 0.8, 0.3"}) {
        const std::vector<float> audio = play(std::string("aenv linsegr 1, 1, 1, 2, 0\naL, aR ") + source +
                                                  "\naL = aL * aenv\naR = aR * aenv",
                                              57, 3.0, 4.2);
        INFO(source);
        // One second after the end of the note, the envelope is at a half.
        CHECK(decibels(rms(audio, 4 * 48000 - 4800, 9600) / rms(audio, 3 * 48000 - 9600, 9600)) > -12.0);
    }
}

TEST_CASE("The arpeggio starts with the root, and one note does not cancel itself", "[csound][modules]") {
    for (const int chord : {1, 2, 3, 4, 5, 8, 10}) {
        std::vector<float> audio =
            play("aL syn_chip 0.5, iFreq, " + std::to_string(chord) + ", 4, 0.5\naR = aL", 69);
        audio.resize(11000); // the first note has 12000 samples
        INFO("chord " << chord);
        CHECK(std::abs(centsFrom(audio, 440.0, 1300.0)) <= 12.0);
    }
    // The chord "octave" jumps between two octaves, and goes back to the root if the arpeggio stops.
    const auto part = [](const std::vector<float>& audio, int begin) {
        return std::vector<float>(audio.begin() + begin, audio.begin() + begin + 5000);
    };
    const std::vector<float> octaves =
        play("karp = (timeinsts() < 0.4 ? 4 : 0)\naL syn_chip 0.5, iFreq, 0, karp, 0.5\naR = aL", 69);
    CHECK(std::abs(centsFrom(part(octaves, 1000), 440.0, 1300.0)) <= 12.0);
    CHECK(std::abs(centsFrom(part(octaves, 13000), 880.0, 1300.0)) <= 12.0);
    CHECK(std::abs(centsFrom(part(octaves, 24000), 440.0, 1300.0)) <= 12.0);
    const std::vector<float> single = play("aL syn_chip 0.5, iFreq, 0, 0, 0.5\naR = aL");
    CHECK(std::abs(decibels(rms(single, 500, 4000) / rms(single, 40000, 4000))) < 1.0);
}

TEST_CASE("The FM drums start above their note and fall", "[csound][modules]") {
    // Between two crossings of zero there is one period.
    const auto pitchAt = [](const std::vector<float>& audio, int begin, int length) {
        std::vector<int> crossings;
        for (int i = begin; i < begin + length; ++i)
            if (audio[static_cast<std::size_t>(i)] < 0.0F && audio[static_cast<std::size_t>(i) + 1] >= 0.0F)
                crossings.push_back(i);
        REQUIRE(crossings.size() >= 2);
        return 48000.0 * static_cast<double>(crossings.size() - 1) / (crossings.back() - crossings.front());
    };
    const std::vector<float> audio = play("aL syn_sixfm 0.8, iFreq, 26, 0.2, 0.5\naR = aL", 45);
    const int start = firstSound(audio);
    CHECK(pitchAt(audio, start + 300, 1400) > 125.0);
    CHECK(std::abs(pitchAt(audio, start + 9600, 4800) - 110.0) < 4.0);
}

TEST_CASE("A chord with a high inversion and a high note still sounds", "[csound][modules]") {
    for (const int note : {60, 72, 84, 92})
        for (const char* wave : {"0.1", "0.45", "0.8"}) {
            INFO("note " << note << ", wave " << wave);
            CHECK(peakOf(playChord(note, std::string("5, 1, ") + wave).left) > 0.4);
        }
}

TEST_CASE("Slow clouds of saws do not become too loud after some seconds", "[csound][modules]") {
    for (const char* arguments : {"0, 0, 0.5", "0.1, 0.05, 0.5", "0.042, 0.314, 0.448", "0.05, 0.4, 0.3"}) {
        const std::vector<float> audio =
            play(std::string("aL syn_swarm 0.3, iFreq, ") + arguments + "\naR = aL", 45, 9.0, 8.0);
        INFO(arguments);
        CHECK(peakOf(audio) < 0.3 * 2.5);
        CHECK(peakOf(audio) > 0.3 * 0.2);
    }
}

TEST_CASE("The gate closes at the lowest sample rate", "[csound][modules]") {
    const std::vector<float> audio =
        play("asig oscili 0.5, 400\naL lpgate asig, 0.02, 0\naR = aL", 60, 2.0, 1.0, "", 22050.0);
    CHECK(rms(audio, 0, 400) > 0.01);
    CHECK(rms(audio, 11025, 11025) < 1.0e-4);
}

TEST_CASE("A jump of the pitch does not move the terrain outside its tables", "[csound][modules]") {
    for (const char* terrain : {"3", "5", "7"})
        for (const char* model : {"0", "1"}) {
            const std::vector<float> audio =
                play(std::string("kph phasor 5.3\nkfr = iFreq * (kph < 0.33 ? 8 : (kph < 0.6 ? 1 : 3))\n"
                                 "aL syn_terrain 0.3, kfr, ") +
                     terrain + ", 1, 0.3, " + model + "\naR = aL");
            INFO("terrain " << terrain << ", model " << model);
            CHECK(peakOf(audio) < 0.3 * 2.2);
        }
}

TEST_CASE("The echo of the looper has its time from the first note", "[csound][modules]") {
    for (const auto& [position, size] : {std::pair(0.1, "0.3"), {0.375, "0.5"}, {0.75, "1"}}) {
        const auto instrument =
            load(makeTestPart("aenv expseg 1, 0.01, 0.001, 1, 0.001\naL oscili 0.9, 2000\naL = aL * aenv\naR = 0",
                              "aX, aY fx_looper aL, aL, " + std::to_string(position) + ", " + size +
                                  ", 0, 0, 0, 0, 0\naR = aX"));
        REQUIRE(instrument);
        const Stereo audio = render(*instrument, {{0, 60, 1.0F, 0.1}}, 60000, {512}, kKnobs);
        const auto peakAt = [](const std::vector<float>& channel) {
            return std::ranges::max_element(channel, {}, [](float x) { return std::abs(x); }) - channel.begin();
        };
        INFO("position " << position);
        CHECK(std::abs(static_cast<double>(peakAt(audio.right) - peakAt(audio.left)) / 48000.0 - position) <
              0.006);
    }
}

TEST_CASE("A constant freeze holds the first sound, and the tone control keeps the level", "[csound][modules]") {
    const std::string voice = "aenv linsegr 0, 0.05, 1, 0.1, 0\naL vco2 0.2, iFreq\naL = aL * aenv\naR = aL";
    for (const char* call : {"fx_grains aL, aR, 0.3, 0.6, 0, 0.6, 0.5, 0.3, 0, 1",
                             "fx_stretch aL, aR, 0.3, 0.5, 0, 0, 0, 0, 1",
                             "fx_looper aL, aR, 0.3, 0.5, 0, 0, 0, 0, 1",
                             "fx_spectral aL, aR, 0, 0, 0, 0.3, 0, 1",
                             "fx_texture aL, aR, 12, 0.5, 0.4, 0.05, 0, 0, 0, 1",
                             "fx_texture aL, aR, 12, 0.5, 2, 0.05, 0, 0, 0, 1",
                             "fx_texture aL, aR, 12, 0.5, 3.8, 0, 0, 0, 0, 1"}) {
        // The memory of fx_texture has 4 s, and the other memories have less than 1 s.
        const int length = std::string_view(call).starts_with("fx_texture") ? 5 : 2;
        const std::vector<float> audio =
            play(voice, 57, length, length + 3, std::string("aX, aY ") + call + "\naL = aX\naR = aY");
        INFO(call);
        CHECK(rms(audio, (length + 2) * 48000, 40000) > 0.02); // the note has ended two seconds before
    }
    for (const char* name : {"fx_stretch", "fx_looper"})
        for (const int note : {45, 57, 69}) {
            const auto levelOf = [&](const char* tone) {
                return rms(play(voice, note, 4.0, 3.0,
                                std::string("aX, aY ") + name + " aL, aR, 0.3, 0.5, 0, 0, " + tone +
                                    ", 0, 0\naL = aX\naR = aY"),
                           48000, 90000);
            };
            const double neutral = levelOf("0");
            INFO(name << ", note " << note);
            CHECK(decibels(levelOf("-1") / neutral) > -14.0);
            CHECK(decibels(levelOf("1") / neutral) > -14.0);
        }
}

TEST_CASE("The backend tells which chord a note plays", "[csound][modules]") { // F2
    const auto note = [](const std::string& voice) { return backend().harmonyNote({{"voice", voice}}); };
    CHECK(note("aL syn_chord 0.5, iFreq, 5, 0.4, 0.3\naR = aL") ==
          "Each note is the root of a minor 9 chord: 0, 3, 10 and 14 semitones.");
    CHECK(note("aL, aR syn_strings 0.5, iFreq, 10, 0.4, 0.3") ==
          "Each note is the root of a major chord: 0, 4, 7 and 12 semitones.");
    CHECK(note("aL = syn_chord(0.5, iFreq, iK1, 0.4, 0.3)\naR = aL") == "Each note is the root of a chord.");
    CHECK(note("asig noise 0.1, 0\naL, aR res_strings asig, iFreq, 5, 0.4, 0.5, 0.3") ==
          "Each note is the root of a minor 9 chord: 0, 3, 10 and 14 semitones.");
    CHECK(note("a1 syn_chord 0.5, iFreq, 5, 0.4, 0.3\na2 syn_chord 0.5, iFreq, 4, 0.4, 0.3\naL = a1\n"
               "aR = a2") ==
          "Each note is the root of a chord.");
    CHECK(note("aL vco2 0.5, iFreq\naR = aL").empty());
    CHECK(note("this is not code (").empty());
}

TEST_CASE("Sixteen chords at the same time are below the limit of the check", "[csound][modules]") {
    const auto recipes = csound::techniqueExamples();
    Part part = std::ranges::find(recipes, "Dub chord", [](const auto& recipe) { return recipe.part.title; })
                    ->part;
    part.notes.clear();
    for (int i = 0; i < 16; ++i)
        part.notes.push_back({0.0, 4.0, 40 + i, 0.8});
    const CheckResult result = backend().check({.part = part});
    INFO(result.error << ", load " << result.cpuLoad);
    if (!AllocationWatch::kWorks)
        SKIP("Code with a sanitizer is too slow for this measurement.");
    CHECK(result.ok);
}

namespace {

/// A part for each argument from 0 to 1 of the modules in "voice". Knob 1 sets this argument.
std::vector<std::pair<std::string, Part>> partsWithMovingArgument() {
    std::vector<std::pair<std::string, Part>> parts;
    for (const csound::OpcodeUsage& usage : moduleUsages()) {
        if (usage.family == csound::OpcodeFamily::moduleEffect)
            continue;
        for (const std::string& moved : argumentNames(usage.arguments)) {
            if (!moved.starts_with("k") || usualValue(moved) != "0.5")
                continue;
            parts.emplace_back(std::string(usage.name) + " " + moved,
                               modulePart(usage, [&](const std::string& name) {
                                   return name == moved ? "kK1" : usualValue(name);
                               }));
        }
    }
    return parts;
}

} // namespace

TEST_CASE("A note on a step with a value sounds as with a constant knob", "[csound][modules]") { // F6
    // A struck object takes its colour from the first values, so the complete note depends on them.
    constexpr int kStart = 12000 + 17; // in the middle of a frame
    for (const auto& [name, part] : partsWithMovingArgument())
        for (const auto& [before, value] : {std::pair{0.2, 0.8}, {0.8, 0.2}}) {
            const auto play = [&](double knob, const std::vector<StepValueEvent>& stepValues) {
                const auto instrument = load(part);
                REQUIRE(instrument);
                return render(*instrument, {{kStart, 48, 0.9F, 0.4}}, 36000, {512}, {knob, 0.5, 0.5, 0.5},
                              stepValues);
            };
            const Stereo constant = play(value, {});
            const Stereo moved = play(before, {{kStart, {{value, 0.0, 0.0, 0.0}, 1}}});
            double difference = 0.0;
            for (std::size_t i = 0; i < constant.left.size(); ++i)
                difference = std::max({difference, std::abs(double{constant.left[i]} - moved.left[i]),
                                       std::abs(double{constant.right[i]} - moved.right[i])});
            INFO(name << " from " << before << " to " << value);
            CHECK(peakOf(constant.left) > 0.0);
            CHECK(difference < 1.0e-4);
        }
}

TEST_CASE("A fast change of an argument gives no loud click in the modules", "[csound][modules]") { // F6
    // Single drops have different levels at each value of ktexture, and a vowel has a new sound at once.
    const std::map<std::string, double> exceptions = {{"syn_dust ktexture", 30.0}, {"syn_vowel kvowel", 5.0}};
    for (auto& [name, part] : partsWithMovingArgument())
        for (const int pitch : {48, 60}) {
            part.notes.clear();
            for (int i = 0; i < 4; ++i)
                part.notes.push_back({static_cast<double>(i), 1.0, pitch, 0.9});
            INFO(name << ", MIDI " << pitch);
            const auto exception = exceptions.find(name);
            CHECK(clickFactor(part, 0) < (exception == exceptions.end() ? 3.5 : exception->second));
        }
}

TEST_CASE("The breath gives no burst when its air falls fast", "[csound][modules]") {
    // The original smooths the air. The gain for the quiet, dark air must not act on the bright air before.
    const Part part = makeTestPart("aL, aR syn_blown iVel, iFreq, 0.6, 0.4, kK1, 0.25, 0.4, 0.8, 0.3");
    const auto instrument = load(part);
    REQUIRE(instrument);
    for (const int note : {45, 60, 72}) {
        double before = 0.0;
        double after = 0.0;
        for (int i = 0; i < 20; ++i) { // the breath is random, so use the mean of 20 positions
            const int change = 48000 + i * 1000;
            instrument->reset();
            const Stereo audio =
                render(*instrument, {{0, note, 1.0F, 3.0}}, 72000, {512}, {0.8, 0.5, 0.5, 0.5},
                       {{change, {{0.2, 0.0, 0.0, 0.0}, 1}}});
            before += rms(audio.left, change - 24000, 24000);
            after += rms(audio.left, change + 480, 2400);
        }
        INFO("note " << note << ": " << after / before);
        CHECK(after < 1.2 * before);
    }
}

// --- the modules of F10 ---

namespace {

/// The guide of each new effect.
std::vector<csound::OpcodeUsage> newEffects() {
    std::vector<csound::OpcodeUsage> result;
    for (const csound::OpcodeUsage& usage : moduleUsages())
        if (std::set<std::string_view>{"fx_texture", "fx_echo", "fx_tape", "fx_drive", "fx_drift", "fx_hall",
                                       "fx_fold", "fx_ring", "fx_vocoder", "fx_shift", "fx_plate"}
                .contains(usage.name))
            result.push_back(usage);
    REQUIRE(result.size() == 11);
    return result;
}

/// The lowest and the highest value of each argument, from the ranges of the guard.
std::map<std::string, std::pair<double, double>> endsOf(const csound::OpcodeUsage& usage) {
    std::map<std::string, std::pair<double, double>> ends;
    int index = 0;
    for (const std::string& name : argumentNames(usage.arguments)) {
        const auto* range = csound::rangeForArgument(*csound::findOpcodeRule(usage.name), index++);
        if (range != nullptr)
            ends[name] = {range->low, range->high};
        else if (!name.starts_with("a"))
            ends[name] = name == "kpitch" ? std::pair(-24.0, 24.0) : std::pair(0.0, 1.0);
    }
    return ends;
}

const std::string kShortTone =
    "aenv expseg 1, 0.01, 0.001, 1, 0.001\naL oscili 0.9, 2000\naL = aL * aenv\naR = 0";

/// The samples from the peak of the dry sound on the left to the peak of the wet sound on the right.
double echoTime(const Stereo& audio) {
    const auto peakAt = [](const std::vector<float>& channel) {
        return std::ranges::max_element(channel, {}, [](float x) { return std::abs(x); }) - channel.begin();
    };
    return static_cast<double>(peakAt(audio.right) - peakAt(audio.left));
}

/// True if the first part gives the same samples while a second part plays (H3).
bool playsAloneAndTogether(const Part& first, const Part& second) {
    constexpr int kLength = 48000;
    const std::vector<NoteEvent> notes = {{0, 60, 0.8F, 1.0}};
    const Stereo alone = render(*load(first), notes, kLength, {512}, kKnobs);
    const auto a = load(first);
    const auto b = load(second);
    REQUIRE((a && b));
    Stereo together;
    for (int position = 0; position < kLength; position += 480) {
        const auto now = position == 0 ? notes : std::vector<NoteEvent>{};
        const Stereo part = render(*a, now, 480, {480}, kKnobs);
        render(*b, now, 480, {480}, kKnobs);
        together.left.insert(together.left.end(), part.left.begin(), part.left.end());
        together.right.insert(together.right.end(), part.right.begin(), part.right.end());
    }
    CHECK(peakOf(alone.left) > 0.05);
    return alone == together;
}

} // namespace

TEST_CASE("The new effects stay below 1 with their arguments at both ends", "[csound][modules]") { // F10
    for (const csound::OpcodeUsage& usage : newEffects()) {
        const auto ends = endsOf(usage);
        const int step = ends.size() == 1 ? 1 : 3;
        for (int mask = 0; mask < 1 << ends.size(); mask += step) { // each argument has both ends
            const Part part = modulePart(usage, [&](const std::string& name) {
                const auto found = ends.find(name);
                if (found == ends.end())
                    return usualValue(name);
                const auto bit = std::distance(ends.begin(), found);
                return std::to_string((mask >> bit & 1) != 0 ? found->second.second : found->second.first);
            });
            const auto instrument = load(part);
            REQUIRE(instrument);
            const Stereo audio = render(*instrument, {{0, 45, 1.0F, 3.0}}, 5 * 48000, {512}, kKnobs);
            INFO(part.code[1].text);
            CHECK_FALSE(instrument->failed());
            CHECK(extremesOf(audio).peak <= 1.0); // also false for a value that is not a number
        }
    }
}

TEST_CASE("The new effects stay below 1 with a loud noise at each sample rate", "[csound][modules]") { // F10
    // The filter for the sample rate lifts the peaks: without the last limit, the vocoder has 1.4 at 192 kHz.
    for (const double sampleRate : {44100.0, 88200.0, 192000.0})
        for (const std::string effect :
             {"fx_texture aL, aR, 50, 0.01, 0, 1, 12, 1, 0.2, 0", "fx_echo aL, aR, 0.1, 0.8, 1, 0",
              "fx_echo aL, aR, 0.1, 0.8, 1, 1", "fx_tape aL, aR, 1, 1, 1", "fx_drive aL, aR, 1",
              "fx_drift aL, aR, 4, 1, 1", "fx_hall aL, aR, 1, 1", "fx_plate aL, aR, 1, 1",
              "fx_fold aL, aR, 0.8, 0", "fx_ring aL, aR, 20, 0, 0.9",
              "fx_vocoder aL, aR, aR, aL, 0.3, 0, 0.9", "fx_shift aL, aR, 1383, 1881, 0"}) {
            const auto instrument =
                load(makeTestPart("aL noise 0.9, 0\naR = aL", "aL, aR " + effect), sampleRate);
            REQUIRE(instrument);
            const Stereo audio = render(*instrument, {{0, 60, 1.0F, 1.0}}, static_cast<int>(1.5 * sampleRate),
                                        {512}, kKnobs);
            INFO(sampleRate << " Hz, " << effect);
            CHECK(extremesOf(audio).peak > 0.3);
            CHECK(extremesOf(audio).peak <= 1.0);
        }
}

TEST_CASE("A fast change of an argument gives no click in the new effects", "[csound][modules]") { // F10
    for (const csound::OpcodeUsage& usage : newEffects())
        for (const auto& [moved, ends] : endsOf(usage)) {
            if (!moved.starts_with("k"))
                continue;
            const std::string knob = moved;
            Part part = modulePart(usage, [&](const std::string& name) {
                if (name.starts_with("aMod")) // the vocoder is silent for a sine
                    return std::string("anoise");
                return name == knob ? "kK1" : name == "kfeedback" ? "0" : usualValue(name);
            });
            part.code[1].text = "anoise noise 0.5, 0\n" + part.code[1].text;
            part.code[0].text = "aenv linsegr 0, 0.01, iVel, 0.05, 0\naL oscili 0.4 * aenv, iFreq\naR = aL";
            part.knobs[0] = testKnob(ends.first, ends.second, ends.first);
            part.notes.clear();
            for (int i = 0; i < 4; ++i)
                part.notes.push_back({static_cast<double>(i), 1.0, 60, 0.9});
            INFO(usage.name << " " << moved);
            CHECK(clickFactor(part, 0) < 2.5);
        }
}

TEST_CASE("Two tracks with random grains do not change each other", "[csound][modules]") { // F10, H3
    const Part first = makeTestPart("aL, aR syn_grains 0.3, iFreq, 20, 0.2, 0.3, 0.5, 3",
                                    "aL, aR fx_texture aL, aR, 20, 0.1, 0.2, 0.5, 0, 0, 0, 0");
    const Part second = makeTestPart("aL, aR syn_grains 0.3, iFreq, 50, 0.1, 0.8, 0.5, 5");
    CHECK(playsAloneAndTogether(first, second));
}

TEST_CASE("The grain synth is in tune, and each bank and rate has the same peak",
          "[csound][modules]") { // F10
    for (const double frequency : {32.7, 130.8, 2093.0}) {
        const std::vector<float> audio =
            play("aL, aR syn_grains 0.5, " + std::to_string(frequency) + ", 0.4, 3, 0, 0, 0", 57, 4.0, 3.0);
        INFO(frequency << " Hz");
        CHECK(std::abs(centsFrom(audio, frequency, 60.0)) <= 6.0);
    }
    for (int bank = 0; bank < 10; ++bank)
        for (const char* grains : {"1.5, 0.05", "4, 0.6", "40, 1"}) {
            const std::vector<float> audio =
                play(std::string("aL, aR syn_grains 0.5, iFreq, ") + grains + ", 0.4, 0.25, " +
                         std::to_string(bank),
                     57, 5.0, 4.0);
            INFO("bank " << bank << ", grains " << grains << ": " << peakOf(audio));
            CHECK(peakOf(audio) > 0.25); // the panorama of a grain can be on the other side
            CHECK(peakOf(audio) < 0.6);
        }
}

TEST_CASE("The grains have the rate, the length and the position of their arguments",
          "[csound][modules]") { // F10
    // Short grains with a pause between them. A threshold after a slow envelope finds each start.
    const auto countOf = [](const std::vector<float>& audio) {
        double level = 0.0;
        int count = 0;
        bool isOn = false;
        for (const float sample : audio) {
            level = std::max(std::abs(static_cast<double>(sample)), level * 0.999);
            if (isOn ? level < 0.02 : level > 0.1) {
                isOn = !isOn;
                count += isOn ? 1 : 0;
            }
        }
        return count;
    };
    const double grains = countOf(play("aL, aR syn_grains 0.8, 1000, 4, 0.03, 0, 0, 0", 57, 41.0, 40.0));
    INFO(grains / 40.0 << " grains each second");
    CHECK(grains / 40.0 > 4.0 * 0.75);
    CHECK(grains / 40.0 < 4.0 * 1.25);

    // Many short grains at one position give one echo of a click.
    for (const double position : {0.1, 1.0, 3.8}) {
        const auto instrument =
            load(makeTestPart(kShortTone, "aX, aY fx_texture aL, aL, 50, 0.03, " + std::to_string(position) +
                                              ", 0, 0, 0, 0, 0\naR = aX"));
        REQUIRE(instrument);
        const Stereo audio = render(*instrument, {{0, 60, 1.0F, 0.1}}, 5 * 48000, {512}, kKnobs);
        const double measured = echoTime(audio) / 48000.0;
        INFO("position " << position << ": " << measured);
        CHECK(std::abs(measured - position) < 0.02);
    }
}

TEST_CASE("The echo has its time from the first note at each sample rate", "[csound][modules]") { // F10
    for (const double sampleRate : {44100.0, 48000.0, 96000.0})
        for (const double seconds : {0.02, 0.1, 0.369, 1.5, 3.8})
            for (const char* tape : {"0", "1"}) {
                const auto instrument =
                    load(makeTestPart(kShortTone, "aX, aY fx_echo aL, aL, " + std::to_string(seconds) +
                                                      ", 0, 0, " + tape + "\naR = aX"),
                         sampleRate);
                REQUIRE(instrument);
                const Stereo audio = render(*instrument, {{0, 60, 1.0F, 0.1}},
                                            static_cast<int>((seconds + 0.2) * sampleRate), {512}, kKnobs);
                const double measured = echoTime(audio) / sampleRate;
                INFO(sampleRate << " Hz, " << seconds << " s, tape " << tape << ": " << measured);
                CHECK(std::abs(measured - seconds) < 0.005);
                CHECK(std::abs(decibels(peakOf(audio.right) / peakOf(audio.left))) < 1.5);
            }
}

TEST_CASE("The echo time is correct after a change in each direction", "[csound][modules]") { // F10
    // The original had an error of up to 6 percent after a change.
    for (const auto& [before, after] : {std::pair(0.3, 0.5), {0.7, 0.5}}) {
        const Part part =
            makeTestPart(kShortTone, "ktime = (timeinsts() < 0.5 ? " + std::to_string(before) + " : " +
                                         std::to_string(after) +
                                         ")\naX, aY fx_echo aL, aL, ktime, 0, 0, 0\naR = aX");
        const Stereo audio = render(*load(part), {{96000, 60, 1.0F, 0.1}}, 3 * 48000, {512}, kKnobs);
        const double measured = echoTime(audio) / 48000.0;
        INFO("from " << before << ": " << measured);
        CHECK(std::abs(measured - after) < 0.002);
    }
}

TEST_CASE("The feedback of the grains becomes silent after the sound", "[csound][modules]") { // F10
    // With the feedback of the original, these grains sound for ever from 0.8 on.
    const std::vector<float> audio =
        play("aL vco2 0.3, iFreq\naR = aL", 45, 1.0, 40.0,
             "aL, aR fx_texture aL, aR, 12, 0.5, 0.5, 0.35, 12, 1, 0, 0");
    CHECK(rms(audio, 4 * 48000, 48000) > 0.001);
    CHECK(rms(audio, 39 * 48000, 48000) < 0.0001);
}

TEST_CASE("The echo becomes quieter for each feedback", "[csound][modules]") { // F10
    // With the feedback of the original, the echoes become louder from 0.82 on.
    for (const char* tape : {"0", "1"})
        for (const auto& [feedback, fall] :
             {std::pair("0.3", 13.0), {"0.6", 6.0}, {"0.9", 2.0}, {"1", 1.5}}) {
            const std::vector<float> audio =
                play("aenv linseg 0, 0.005, 1, 0.15, 1, 0.02, 0\naL vco2 0.3, iFreq\naL = aL * aenv\naR = aL",
                     45, 0.3, 3.0, std::string("aL, aR fx_echo aL, aR, 0.4, ") + feedback + ", 0, " + tape);
            const double measured = decibels(rms(audio, 19200, 19200) / rms(audio, 3 * 19200, 19200)) / 2.0;
            INFO("feedback " << feedback << ", tape " << tape << ": " << measured << " dB");
            CHECK(std::abs(measured - fall) < 0.8);
        }
}

TEST_CASE("The echo of each tone ends with the highest feedback", "[csound][modules]") { // F10
    // The filters of the loop make a saw quieter, but not a sine of 2 kHz. With a loop gain of 1, it never
    // ends.
    for (const std::string reverb : {"0", "1"})
        for (const std::string tape : {"0", "1"})
            for (const int note : {69, 96, 104}) {
                const std::vector<float> audio =
                    play("aenv linsegr 0, 0.02, 1, 0.02, 0\naL oscili 0.3 * aenv, iFreq\naR = aL", note, 0.2,
                         20.0, "aL, aR fx_echo aL, aR, 0.375, 1, " + reverb + ", " + tape);
                const double fall = decibels(rms(audio, 2 * 48000, 96000) / rms(audio, 18 * 48000, 96000));
                INFO("note " << note << ", reverb " << reverb << ", tape " << tape << ": " << fall << " dB");
                CHECK(fall > 20.0);
            }
}

namespace {

const std::string kDrums = "kenv expseg 1, 0.2, 0.01, 1, 0.001\nanoise noise 0.5, 0\nakick oscili 0.5, 55\n"
                           "aL = (iNote > 60 ? anoise : akick) * kenv\naR = aL";

/// A kick and a noise that alternate, eight notes in each two seconds.
std::vector<NoteEvent> drumEvents(int seconds) {
    std::vector<NoteEvent> events;
    for (int i = 0; i < 4 * seconds; ++i)
        events.push_back({i * 12000, i % 2 == 0 ? 36 : 84, 1.0F, 0.2});
    return events;
}

/// The level of an effect against its input, in dB. The first second is not in it.
double levelChange(const std::string& voice, const std::string& effect,
                   const std::vector<NoteEvent>& events) {
    constexpr int kLength = 4 * 48000;
    const auto levelOf = [&](const std::string& fx) {
        const auto instrument = load(makeTestPart(voice, fx));
        REQUIRE(instrument);
        return rms(render(*instrument, events, kLength, {512}, kKnobs).left, 48000, kLength - 48000);
    };
    return decibels(levelOf("aL, aR " + effect) / levelOf(""));
}

/// The correlation of two sounds with the best delay from 0 to 100 samples. It is 1 if only the level is not
/// equal.
double likeness(const std::vector<float>& late, const std::vector<float>& early, std::size_t begin,
                std::size_t length) {
    double best = 0.0;
    for (std::size_t delay = 0; delay < 100; ++delay) {
        double both = 0.0;
        double first = 0.0;
        double second = 0.0;
        for (std::size_t i = begin; i < begin + length; ++i) {
            const double a = late[i + delay];
            const double b = early[i];
            both += a * b;
            first += a * a;
            second += b * b;
        }
        best = std::max(best, both / std::sqrt(first * second));
    }
    return best;
}

/// Plays the audio through an original with the given settings.
template <typename Original>
Stereo playOriginal(const Stereo& input, const std::vector<float>& settings, float gain) {
    std::uint32_t random = 1;
    const csound::RandomScope scope(random);
    const auto original = std::make_unique<Original>(nullptr);
    for (std::size_t i = 0; i < settings.size(); ++i)
        original->setParameter(static_cast<int>(i), settings[i]);
    Stereo audio = input;
    for (std::vector<float>* channel : {&audio.left, &audio.right})
        for (float& sample : *channel)
            sample *= gain;
    std::array<float*, 2> channels = {audio.left.data(), audio.right.data()};
    original->processReplacing(channels.data(), channels.data(), static_cast<int>(input.left.size()));
    return audio;
}

} // namespace

TEST_CASE("The four effects of Airwindows have the sound of the originals", "[csound][modules]") { // F10
    const std::string voice = "aenv linsegr 0, 0.01, 1, 0.4, 0.05, 0.1, 0\naL vco2 0.4, iFreq\n"
                              "aR vco2 0.4, iFreq * 1.5\naL = aL * aenv\naR = aR * aenv";
    const auto playPart = [&](const std::string& fx) {
        const auto instrument = load(makeTestPart(voice, fx));
        REQUIRE(instrument);
        return render(*instrument, {{100, 45, 1.0F, 0.5}, {48000, 52, 1.0F, 0.5}}, 96000, {512}, kKnobs);
    };
    const Stereo dry = playPart("");
    const auto check = [&](const std::string& fx, const Stereo& original) {
        const Stereo audio = playPart("aL, aR " + fx);
        INFO(fx);
        // The level moves slowly, so compare short pieces.
        for (const std::size_t begin : {2000U, 10000U, 50000U, 60000U}) {
            CHECK(likeness(audio.left, original.left, begin, 4800) > 0.99);
            CHECK(likeness(audio.right, original.right, begin, 4800) > 0.99);
        }
    };
    check("fx_tape aL, aR, 0.4, 0, 0.6",
          playOriginal<airwindows::tape::ToTape8>(dry, {0.7F, 0.5F, 0.5F, 0, 0.4F, 0.5F, 0.6F}, 1.0F));
    check("fx_drive aL, aR, 0.25", playOriginal<airwindows::mixer::Mackity>(dry, {0.2F}, 1.0F));
    check("fx_drift aL, aR, 11, 0.35, 0",
          playOriginal<airwindows::drift::Galactic>(dry, {0.386F, 0.4475F, 0}, 1.0F));
    check("fx_hall aL, aR, 4.9, 0.55",
          playOriginal<airwindows::hall::Verbity2>(dry, {0.6F, 0.5F, 0.45F}, 0.05F));
}

TEST_CASE("Tape and drive have the level of their input for all arguments", "[csound][modules]") { // F10
    // Without a correction, the drive is up to 28 dB louder, so its knob is only a volume knob.
    std::vector<std::string> effects;
    for (const char* drive : {"0", "0.25", "0.6", "1"}) {
        effects.push_back(std::string("fx_drive aL, aR, ") + drive);
        for (const char* others : {", 0, 0", ", 0.6, 0.6", ", 1, 1"})
            effects.push_back(std::string("fx_tape aL, aR, ") + drive + others);
    }
    for (const std::string& effect : effects)
        for (const std::string amplitude : {"0.05", "0.3", "0.8"}) {
            INFO(effect << ", amplitude " << amplitude);
            const std::string saw = "aL vco2 " + amplitude + ", iFreq\naR = aL";
            CHECK(std::abs(levelChange(saw, effect, {{0, 57, 1.0F, 8.0}})) < 1.0);
            const std::string drums = kDrums + "\naL = aL * 2 * " + amplitude + "\naR = aL";
            CHECK(std::abs(levelChange(drums, effect, drumEvents(4))) < 3.0);
        }
}

TEST_CASE("The first hit and a jump of the drive are not too loud", "[csound][modules]") { // F10
    const std::string jump = "kdrive = (timeinsts() < 1 ? 0 : 1)\n";
    for (const std::string effect : {"fx_drive aL, aR, kdrive", "fx_tape aL, aR, kdrive, 0.6, 0.6",
                                     "fx_fold aL, aR, 0.5, kdrive", "fx_ring aL, aR, 165, 0.55, kdrive"}) {
        const std::vector<float> audio =
            play("aL vco2 0.3, iFreq\naR = aL", 57, 4.0, 3.0, jump + "aL, aR " + effect);
        const double before = rms(audio, 24000, 20000);
        INFO(effect);
        for (int begin = 48000; begin < 72000; begin += 1200)
            CHECK(std::abs(decibels(rms(audio, begin, 1200) / before)) < 6.0);
    }
    for (const std::string effect : {"fx_drive aL, aR, 1", "fx_tape aL, aR, 1, 0.6, 0.6",
                                     "fx_fold aL, aR, 0.5, 1", "fx_ring aL, aR, 165, 0.55, 1"}) {
        const std::vector<float> audio =
            play("kenv expseg 1, 0.3, 0.01, 1, 0.001\naL oscili 0.8 * kenv, iFreq\naR = aL", 45, 1.0, 1.0,
                 "aL, aR " + effect);
        INFO(effect);
        CHECK(peakOf(audio) > 0.25);
        CHECK(peakOf(audio) < 1.0);
    }
}

TEST_CASE("The long reverbs have about the level of their input", "[csound][modules]") { // F10
    // The originals differ by 23 dB and by 16 dB. Fast drums in a dark hall stay quieter.
    for (const char* effect : {"fx_drift aL, aR, 4, 0, 0.4", "fx_drift aL, aR, 11, 0.35, 0.4",
                               "fx_drift aL, aR, 30, 0, 1", "fx_drift aL, aR, 30, 1, 0",
                               "fx_hall aL, aR, 0.3, 0", "fx_hall aL, aR, 0.3, 1", "fx_hall aL, aR, 4, 0.55",
                               "fx_hall aL, aR, 20, 0", "fx_hall aL, aR, 20, 1"}) {
        const double saw = levelChange("aL vco2 0.2, iFreq\naR = aL", effect, {{0, 57, 1.0F, 8.0}});
        const double drums = levelChange(kDrums, effect, drumEvents(4));
        INFO(effect << ": saw " << saw << " dB, drums " << drums << " dB");
        CHECK(std::abs(saw) < 6.0);
        CHECK(drums > -9.0);
        CHECK(drums < 5.0);
    }
}

TEST_CASE("A held chord is not much louder in the long reverbs", "[csound][modules]") { // F10
    // With 5 dB more than its input, a loud chord in a hall meets the soft limit and has a distortion.
    std::string chord = "aL = 0";
    for (const char* frequency : {"196", "247", "294", "392"})
        chord += std::string("\naTone oscili 0.05, ") + frequency + "\naL = aL + aTone";
    for (const char* effect :
         {"fx_hall aL, aR, 0.3, 0", "fx_hall aL, aR, 4, 0.55", "fx_hall aL, aR, 7, 0",
          "fx_hall aL, aR, 7, 0.55", "fx_hall aL, aR, 20, 1", "fx_plate aL, aR, 6, 1",
          "fx_drift aL, aR, 11, 0.35, 0"}) {
        const double level = levelChange(chord + "\naR = aL", effect, {{0, 57, 1.0F, 8.0}});
        INFO(effect << ": " << level << " dB");
        CHECK(level > -6.0);
        CHECK(level < 4.5);
    }
}

TEST_CASE("The long reverbs have the time of their argument at each sample rate",
          "[csound][modules]") { // F10
    for (const double sampleRate : {22050.0, 44100.0, 48000.0, 96000.0})
        for (const auto& [effect, seconds] : {std::pair("fx_drift aL, aR, 6, 0.35, 0.4", 6.0),
                                              {"fx_drift aL, aR, 11, 1, 0.4", 11.0},
                                              {"fx_drift aL, aR, 30, 0.35, 1", 30.0},
                                              {"fx_hall aL, aR, 1, 0.5", 1.0},
                                              {"fx_hall aL, aR, 4, 0", 4.0},
                                              {"fx_hall aL, aR, 4, 1", 4.0},
                                              {"fx_hall aL, aR, 13, 0.55", 13.0},
                                              {"fx_hall aL, aR, 20, 0.5", 20.0},
                                              {"fx_plate aL, aR, 1, 1", 1.0},
                                              {"fx_plate aL, aR, 4, 0.5", 4.0},
                                              {"fx_plate aL, aR, 10, 1", 10.0},
                                              {"fx_plate aL, aR, 10, 0", 10.0},
                                              {"fx_plate aL, aR, 30, 1", 30.0},
                                              {"fx_plate aL, aR, 30, 0", 30.0}}) {
            const std::vector<float> audio =
                play("aL noise 0.5, 0\naR noise 0.5, 0", 57, 0.5, 0.8 + 0.6 * seconds,
                     std::string("aL, aR ") + effect, sampleRate);
            const auto levelAtTime = [&](double time) {
                return rms(audio, static_cast<int>(time * sampleRate), static_cast<int>(0.1 * sampleRate));
            };
            const double fall = decibels(levelAtTime(0.65) / levelAtTime(0.65 + 0.5 * seconds));
            INFO(sampleRate << " Hz, " << effect << ": " << 30.0 * seconds / fall << " s");
            CHECK(std::abs(30.0 / fall - 1.0) < 0.25);
        }
}

TEST_CASE("The hall is stable with a loud tone", "[csound][modules]") { // F10
    // The original became louder for ever if a tone had a peak of 0.5 or more.
    for (const int note : {24, 45, 57, 69, 81, 100, 120})
        for (const char* tone : {"0", "1"}) {
            const std::vector<float> audio =
                play("aL oscili 4, iFreq\naR = aL", note, 3.0, 9.0,
                     std::string("aL, aR fx_hall aL, aR, 20, ") + tone);
            INFO("note " << note << ", tone " << tone);
            CHECK(peakOf(audio) <= 1.0);
            CHECK(rms(audio, 8 * 48000, 48000) < 0.6 * rms(audio, 3 * 48000, 48000));
        }
}

TEST_CASE("The four effects of Airwindows are silent without a sound", "[csound][modules]") { // F10
    for (const char* effect : {"fx_tape aL, aR, 1, 1, 1", "fx_drive aL, aR, 1", "fx_drift aL, aR, 30, 0, 1",
                               "fx_hall aL, aR, 20, 1"}) {
        const std::vector<float> audio =
            play("aL = 0\naR = 0", 57, 1.0, 5.0, std::string("aL, aR ") + effect);
        INFO(effect);
        CHECK(peakOf(audio) < 1.0e-5);
    }
}

TEST_CASE("Two tracks with random reverbs do not change each other", "[csound][modules]") { // F10, H3
    const Part first = makeTestPart("aL vco2 0.3, iFreq\naR = aL",
                                    "aL, aR fx_drift aL, aR, 5, 0.8, 1\naL, aR fx_tape aL, aR, 0.5, 1, 0.5");
    const Part second = makeTestPart("aL vco2 0.3, iFreq\naR = aL",
                                     "aL, aR fx_hall aL, aR, 5, 0\naL, aR fx_tape aL, aR, 0.5, 1, 0.5");
    CHECK(playsAloneAndTogether(first, second));
}

namespace {

/// Plays a sound at 96 kHz through the original. `carrier` can be empty.
std::vector<float> playWarps(const std::vector<float>& input, const std::vector<float>& carrier,
                             const warps::Parameters& settings, float gain, bool easterEgg = false) {
    struct Zeroed { // the original does not set all of its members
        warps::Modulator modulator;
    };
    const auto original = std::make_unique<Zeroed>();
    original->modulator.Init(96000.0F);
    original->modulator.set_easter_egg(easterEgg);
    *original->modulator.mutable_parameters() = settings;
    std::vector<float> audio;
    std::array<warps::ShortFrame, 60> frames{};
    original->modulator.Process(frames.data(), frames.data(), frames.size());
    frames = {};
    while (audio.size() + frames.size() <= input.size()) {
        for (std::size_t i = 0; i < frames.size(); ++i) {
            const float left = carrier.empty() ? 0.0F : carrier[audio.size() + i];
            frames[i] = {static_cast<short>(gain * left * 32767.0F),
                         static_cast<short>(gain * input[audio.size() + i] * 32767.0F)};
        }
        original->modulator.Process(frames.data(), frames.data(), frames.size());
        for (const warps::ShortFrame& frame : frames)
            audio.push_back(static_cast<float>(frame.l) / 32768.0F);
    }
    return audio;
}

} // namespace

TEST_CASE("The four effects of Warps have the sound of the original", "[csound][modules]") { // F10
    // The settings of the listening test. The vocoder gives its original a peak of 0.8.
    const auto playPart = [&](const std::string& fx) {
        const auto instrument =
            load(makeTestPart("aL vco2 0.2, iFreq\naR vco2 0.2, iFreq * 1.5", fx), 96000.0);
        REQUIRE(instrument);
        return render(*instrument, {{0, 45, 1.0F, 2.0}}, 96000, {512}, kKnobs);
    };
    // Csound starts one frame after the start of the render. Without this frame, and with one block of
    // silence before the sound, the tone of the ring modulator has the same phase as in the opcode.
    Stereo dry = playPart("");
    dry.left.erase(dry.left.begin(), dry.left.begin() + 32);
    dry.right.erase(dry.right.begin(), dry.right.begin() + 32);
    const auto check = [&](const std::string& fx, const std::vector<float>& original) {
        const Stereo audio = playPart(fx);
        for (const std::size_t begin : {20000U, 50000U, 80000U}) {
            const double equal = likeness(audio.left, original, begin, 9600);
            INFO(fx << ": " << equal);
            CHECK(equal > 0.98); // the opcode also has a high-pass filter at 10 Hz
        }
    };
    check("aL, aR fx_fold aL, aR, 0.5, 0.6",
          playWarps(dry.left, dry.left, {{0.6F, 0.6F}, 0.125F, 0.5F, 0, 0, 0, 0, 0}, 1.0F));
    const auto note = static_cast<float>(69.0 + 12.0 * std::log2(165.0 / 440.0));
    check("aL, aR fx_ring aL, aR, 165, 0.55, 0.7",
          playWarps(dry.left, {}, {{0.7F, 0.7F}, 0.27F, 0.55F, 0, 0, 0, note, 2}, 1.0F));
    check("aL, aR fx_vocoder aL, aL, aR, aR, 0.5, 0.44, 0.8",
          playWarps(dry.left, dry.right, {{0.8F, 0.8F}, 0.86F, 0.5F, 0, 0, 0, 0, 0}, 4.0F));
    const auto knob = static_cast<float>(0.5 + 0.5 * std::cbrt(2.0 / 62.5));
    check("aL, aR fx_shift aL, aR, 2, -2, 0.45",
          playWarps(dry.left, {}, {{0.45F, 1.0F}, 0, 1.0F, knob, 0, 0, 0, 1}, 1.0F, true));
}

TEST_CASE("The ring modulator moves the partials by two times its frequency", "[csound][modules]") { // F10
    // The diodes of the original do not change if the tone changes its sign, so the frequency doubles.
    for (const double frequency : {100.0, 200.0, 400.0}) {
        const std::vector<float> audio =
            play("aL oscili 0.4, 1000\naR = aL", 57, 2.0, 1.5,
                 "aL, aR fx_ring aL, aR, " + std::to_string(frequency) + ", 0.55, 0.7");
        const auto levelOf = [&](double wanted) { return levelAt(audio, wanted, 48000.0); };
        INFO(frequency << " Hz");
        for (const double side : {-1.0, 1.0}) {
            CHECK(levelOf(1000.0 + 2.0 * side * frequency) > 2.0 * levelOf(1000.0 + side * frequency));
            CHECK(levelOf(1000.0 + 2.0 * side * frequency) < levelOf(1000.0));
        }
    }
}

TEST_CASE("The shifter moves each partial by its arguments at each sample rate", "[csound][modules]") { // F10
    for (const double sampleRate : {44100.0, 48000.0, 96000.0})
        for (const double shift : {0.2, 2.0, 4.0, 5.0, 100.0, 300.0, 2000.0}) {
            const auto instrument = load(makeTestPart("aL oscili 0.4, 1000\naR = aL",
                                                      "aL, aR fx_shift aL, aR, " + std::to_string(shift) +
                                                          ", " + std::to_string(-shift) + ", 0"),
                                         sampleRate);
            REQUIRE(instrument);
            Stereo audio = render(*instrument, {{0, 60, 1.0F, 9.0}}, static_cast<int>(4.0 * sampleRate),
                                  {512}, kKnobs);
            for (const auto& [channel, wanted] :
                 {std::pair(&audio.left, 1000.0 + shift), {&audio.right, 1000.0 - shift}}) {
                channel->erase(channel->begin(), channel->begin() + static_cast<int>(sampleRate / 2.0));
                double best = 0.0;
                double bestError = 0.0;
                for (double error = -2.0; error <= 2.0; error += 0.05) {
                    // A frequency below 0 is the same as the frequency above 0.
                    const double level = levelAt(*channel, std::abs(wanted + error), sampleRate);
                    if (level > best) {
                        best = level;
                        bestError = error;
                    }
                }
                INFO(sampleRate << " Hz, to " << wanted << " Hz: error " << bestError << ", level " << best);
                CHECK(std::abs(bestError) < 0.05 + 0.0005 * shift);
                CHECK(std::abs(decibels(best / 0.4)) < 0.5);
                if (shift >= 2.0) // the other side band
                    CHECK(levelAt(*channel, std::abs(2000.0 - wanted), sampleRate) < 0.001);
            }
        }
}

TEST_CASE("The feedback of the shifter stops after the sound", "[csound][modules]") { // F10
    // In the original, a shift down with a feedback of 0.45 or more sounds for ever.
    for (const char* shift : {"0.2", "-2", "-30", "-300", "300"})
        for (const char* feedback : {"0.45", "1"}) {
            const std::vector<float> audio =
                play("aL vco2 0.3, iFreq\naR = aL", 57, 2.0, 9.0,
                     std::string("aL, aR fx_shift aL, aR, ") + shift + ", 2, " + feedback);
            INFO("shift " << shift << ", feedback " << feedback);
            CHECK(rms(audio, 48000, 40000) > 0.1);
            CHECK(rms(audio, 8 * 48000, 48000) < 1.0e-4);
        }
}

TEST_CASE("Folder and ring modulator have the level of their input for all arguments",
          "[csound][modules]") { // F10
    // The originals are silent at the lowest drive and up to 30 dB louder at the highest one.
    std::vector<std::string> effects;
    for (const char* color : {"0", "0.3", "1"})
        for (const char* drive : {"0", "0.6", "1"}) {
            effects.push_back(std::string("fx_fold aL, aR, ") + color + ", " + drive);
            effects.push_back(std::string("fx_ring aL, aR, 165, ") + color + ", " + drive);
        }
    for (const std::string& effect : effects)
        for (const std::string amplitude : {"0.05", "0.3", "0.6"}) {
            INFO(effect << ", amplitude " << amplitude);
            const std::string saw = "aL vco2 " + amplitude + ", iFreq\naR = aL";
            CHECK(std::abs(levelChange(saw, effect, {{0, 57, 1.0F, 8.0}})) < 2.5);
            const std::string drums = kDrums + "\naL = aL * 2 * " + amplitude + "\naR = aL";
            CHECK(std::abs(levelChange(drums, effect, drumEvents(4))) < 5.0);
        }
}

TEST_CASE("The vocoder gives the second sound the rhythm of the first one", "[csound][modules]") { // F10
    // The original changes its level by 100 dB with its drive, and it is silent for a quiet sound.
    const auto vocoderPart = [](const std::string& modulator, const std::string& carrier,
                                const std::string& arguments) {
        return makeTestPart("aL vco2 " + carrier + ", iFreq\naR = aL",
                            "kgate = (timeinsts() % 1 < 0.5 ? 1 : 0)\nanoise noise " + modulator +
                                ", 0\namod = anoise * kgate\naL, aR fx_vocoder amod, amod, aL, aR, " +
                                arguments);
    };
    for (const std::string modulator : {"0.1", "0.9"})
        for (const std::string carrier : {"0.05", "0.3"})
            for (const std::string arguments :
                 {"0.5, 0.2, 0", "0.5, 0.2, 0.8", "0.5, 0.2, 1", "0, 0.2, 0.8", "1, 0.2, 0.8",
                  "0.5, 1, 0.8"}) {
                const auto instrument = load(vocoderPart(modulator, carrier, arguments));
                REQUIRE(instrument);
                const std::vector<float> audio =
                    render(*instrument, {{0, 45, 1.0F, 9.0}}, 4 * 48000, {512}, kKnobs).left;
                const double open = rms(audio, 2 * 48000 + 9600, 9600);
                const double closed = rms(audio, 2 * 48000 + 38400, 9600);
                const double level = decibels(open / (std::stod(carrier) / std::sqrt(3.0)));
                INFO(modulator << ", " << carrier << ", " << arguments << ": " << level << " dB, closed "
                               << decibels(closed / open) << " dB");
                CHECK(level > -9.0);
                CHECK(level < 6.0);
                if (arguments != "0.5, 1, 0.8") // the highest release smears the rhythm
                    CHECK(decibels(closed / open) < -20.0);
            }
    for (const Part& part : {vocoderPart("0", "0.5", "0.5, 0.2, 1"), vocoderPart("0.9", "0", "0, 0.2, 1")})
        CHECK(peakOf(render(*load(part), {{0, 45, 1.0F, 9.0}}, 48000, {512}, kKnobs).left) < 1.0e-5);
}

TEST_CASE("The effects of Warps are silent without a sound", "[csound][modules]") { // F10
    // The folder of the original gives a constant value of 0.005.
    for (const char* effect : {"fx_fold aL, aR, 1, 1", "fx_fold aL, aR, 0, 0", "fx_ring aL, aR, 165, 1, 1",
                               "fx_shift aL, aR, 2, -2, 1"}) {
        INFO(effect);
        CHECK(peakOf(play("aL = 0\naR = 0", 57, 1.0, 2.0, std::string("aL, aR ") + effect)) < 1.0e-5);
        const std::vector<float> after =
            play("aL vco2 0.5, iFreq\naR = aL", 57, 1.0, 6.0, std::string("aL, aR ") + effect);
        CHECK(rms(after, 5 * 48000, 48000) < 1.0e-5);
    }
}

TEST_CASE("Two tracks with the effects of Warps do not change each other", "[csound][modules]") { // F10, H3
    const std::string voice = "aL vco2 0.3, iFreq\naR = aL";
    const Part first = makeTestPart(
        voice, "aL, aR fx_fold aL, aR, 0.5, 0.6\naL, aR fx_shift aL, aR, 2, -2, 0.45");
    const Part second = makeTestPart(
        voice, "aL, aR fx_ring aL, aR, 165, 0.5, 0.7\naL, aR fx_vocoder aL, aR, aL, aR, 0.5, 0.4, 0.8");
    CHECK(playsAloneAndTogether(first, second));
    CHECK(playsAloneAndTogether(second, first));
}

namespace {

/// Plays the audio from `start` through the preset of the original with a time of 4.8 s.
Stereo playPlate(const Stereo& input, std::size_t start) {
    struct Zeroed { // the original does not set all of its members
        Cloudseed::ReverbController reverb{48000};
    };
    std::uint32_t random = 1;
    const csound::RandomScope scope(random);
    Cloudseed::initPrograms();
    const auto original = std::make_unique<Zeroed>();
    for (int i = 0; i < Cloudseed::Parameter::COUNT; ++i)
        original->reverb.SetParameter(i, Cloudseed::ProgramDarkPlate[i]);
    original->reverb.SetParameter(Cloudseed::Parameter::DryOut, 0.0);
    original->reverb.SetSamplerate(48000);
    const auto skip = static_cast<std::ptrdiff_t>(start);
    Stereo audio;
    audio.left.assign(input.left.begin() + skip, input.left.end());
    audio.right.assign(input.right.begin() + skip, input.right.end());
    for (std::size_t i = 0; i + 128 <= audio.left.size(); i += 128)
        original->reverb.Process(&audio.left[i], &audio.right[i], &audio.left[i], &audio.right[i], 128);
    return audio;
}

} // namespace

TEST_CASE("The plate gives the samples of the original preset", "[csound][modules]") { // F10
    const std::string voice = "aenv linsegr 0, 0.01, 1, 0.2, 0\naL vco2 0.1, iFreq\n"
                              "aR vco2 0.1, iFreq * 1.5\naL = aL * aenv\naR = aR * aenv";
    const std::vector<NoteEvent> events = {{100, 57, 1.0F, 0.3}, {30000, 64, 1.0F, 0.3}};
    constexpr int kLength = 96000;
    const Stereo dry = render(*load(makeTestPart(voice)), events, kLength, {512}, kKnobs);
    const Stereo wet = render(*load(makeTestPart(voice, "aL, aR fx_plate aL, aR, 10, 1")), events, kLength,
                              {512}, kKnobs);
    constexpr std::size_t kDelay = 130; // a block, and 2 for the conversion of other rates
    double smallest = 1.0;
    for (std::size_t start = 0; start <= 64; start += 32) { // Csound can start one frame later
        const Stereo original = playPlate(dry, start);
        const double gain = 1.3 / std::sqrt(0.022 * 11.1);
        double error = 0.0;
        for (std::size_t i = 0; i + 256 < original.left.size() - kDelay; ++i)
            error = std::max({error, std::abs(wet.left[start + i + kDelay] - gain * original.left[i]),
                              std::abs(wet.right[start + i + kDelay] - gain * original.right[i])});
        smallest = std::min(smallest, error);
    }
    INFO(smallest);
    CHECK(smallest < 1.0e-5);
    CHECK(rms(wet.left, 48000, 48000) > 0.01);
}

TEST_CASE("The plate has about the level of its input", "[csound][modules]") { // F10
    // The original differs by 13 dB. Its low cut removes most of a kick.
    for (const char* time : {"1", "3", "10", "30"})
        for (const char* tone : {"0", "0.5", "1"}) {
            const std::string effect = std::string("fx_plate aL, aR, ") + time + ", " + tone;
            const double saw = levelChange("aL vco2 0.2, iFreq\naR = aL", effect, {{0, 57, 1.0F, 8.0}});
            const double drums = levelChange(kDrums, effect, drumEvents(4));
            INFO(effect << ": saw " << saw << " dB, drums " << drums << " dB");
            CHECK(std::abs(saw) < 3.0);
            CHECK(drums > -12.0);
            CHECK(drums < -3.0);
        }
}

TEST_CASE("The plate is silent without a sound and after its end", "[csound][modules]") { // F10
    const std::string effect = "aL, aR fx_plate aL, aR, 1, 1";
    CHECK(peakOf(play("aL = 0\naR = 0", 57, 1.0, 5.0, effect)) == 0.0);
    CHECK(peakOf(play("aL vco2 0.5, iFreq\naR = aL", 57, 0.5, 5.0, effect)) > 0.3);
    CHECK(rms(play("aL vco2 0.5, iFreq\naR = aL", 57, 0.5, 5.0, effect), 4 * 48000, 48000) < 1.0e-4);
}

TEST_CASE("The plate leaves most of the memory of a track free", "[csound][modules]") { // F10
    // The original needs 65 MB, and a track has 64 MB.
    const auto memoryOf = [](const std::string& fx) {
        const auto [instrument, error] =
            csound::CsoundInstrument::create(makeTestPart("aL vco2 0.2, iFreq\naR = aL", fx), 120.0, 48000.0);
        INFO(error);
        REQUIRE(instrument);
        return instrument->memoryUsed();
    };
    CHECK(memoryOf("aL, aR fx_plate aL, aR, 10, 1") - memoryOf("") < std::size_t{4} << 20);
}

TEST_CASE("Two tracks with a plate do not change each other", "[csound][modules]") { // F10, H3
    const std::string voice = "aL vco2 0.3, iFreq\naR = aL";
    const Part first = makeTestPart(voice, "aL, aR fx_plate aL, aR, 10, 1");
    const Part second =
        makeTestPart(voice, "aL, aR fx_plate aL, aR, 3, 0.2\naL, aR fx_drift aL, aR, 5, 1, 1");
    CHECK(playsAloneAndTogether(first, second));
    CHECK(playsAloneAndTogether(second, first));
}
