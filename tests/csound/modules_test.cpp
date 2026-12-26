// The sound modules (F8): they must give the sound of the original code, at each sample rate.
#include "../../backends/csound/src/RateConverter.h"
#include "../../backends/csound/src/ReferenceText.h"
#include "AllocationWatch.h"
#include "CsoundTestSupport.h"
#include "ModuleParts.h"
#include "plaits/dsp/engine/chord_engine.h"
#include "rings/dsp/fx/reverb.h"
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

/// Converts one second of a sine.
std::vector<float> convertSine(int inputRate, int outputRate, double frequency) {
    const csound::RateTable table(inputRate, outputRate);
    csound::RateConverter converter;
    converter.start(table);
    std::vector<float> output;
    int position = 0;
    while (static_cast<int>(output.size()) < outputRate) {
        while (converter.needsInput())
            converter.push(static_cast<float>(
                std::sin(2.0 * std::numbers::pi * frequency * position++ / inputRate)));
        output.push_back(converter.take());
    }
    return output;
}

} // namespace

TEST_CASE("The conversion of the sample rate keeps the time and the level", "[csound][modules]") {
    for (const int rate : {22050, 31999, 44100, 48000, 88200, 96000, 192000, 384000})
        for (const bool toModule : {true, false}) {
            const int from = toModule ? rate : 48000;
            const int to = toModule ? 48000 : rate;
            INFO(from << " Hz to " << to << " Hz");
            const std::vector<float> audio = convertSine(from, to, 1000.0);
            double error = 0.0;
            for (std::size_t i = 200; i < audio.size(); ++i) // the filter starts in silence
                error = std::max(error, std::abs(audio[i] - std::sin(2.0 * std::numbers::pi * 1000.0 *
                                                                     static_cast<double>(i) / to)));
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
    REQUIRE(usages.size() == 35);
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
    };
    for (const auto& [name, arguments] : calls) {
        const bool isStereo = name == "syn_struck" || name == "syn_bowed";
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
                               "aL syn_fm 0.1, iFreq, 1, kK1, kK2\naR = aL"}) {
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
    std::mt19937 random(1);
    const auto number = [&random](double low, double high) {
        return std::to_string(std::uniform_real_distribution(low, high)(random));
    };
    for (int round = 0; round < 40; ++round)
        for (const csound::OpcodeUsage& usage : moduleUsages()) {
            // Values far outside the ranges, which also move from one end to the other while the note sounds.
            // The guard limits them.
            Part part = modulePart(usage, [&](const std::string& name) -> std::string {
                if (name.starts_with("a"))
                    return "(" + name + " * " + number(1.0, 100.0) + ")";
                if (name == "ichord" || name == "ipatch" || name == "imodel")
                    return "(iVel * " + number(-5.0, 40.0) + ")";
                const bool isPitch = name == "kfreq" || name == "kformant";
                const double most = isPitch ? 30000.0 : name == "kamp" ? 1.0 : 3.0;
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
            CHECK(peakOf(audio.left) < 8.0);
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
                             "fx_looper aL, aR, 0.3, 0.5, 0, 0, 0, 0, 1", "fx_spectral aL, aR, 0, 0, 0, 0.3, 0, 1"}) {
        const std::vector<float> audio =
            play(voice, 57, 2.0, 5.0, std::string("aX, aY ") + call + "\naL = aX\naR = aY");
        INFO(call);
        CHECK(rms(audio, 4 * 48000, 40000) > 0.02); // the note has ended two seconds before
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
