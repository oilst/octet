// The offline check: levels, errors, knobs, speed and cancellation.
#include "../../backends/csound/src/PartCheck.h"
#include "KnobPageParts.h"
#include "octet/core/PartJson.h"
#include <atomic>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

using namespace octet;
using namespace octet::test;
using Catch::Matchers::ContainsSubstring;

namespace {

CheckResult check(const Part& part, double tempo = 120.0) {
    return backend().check({.part = part, .tempo = tempo});
}

/// The four knobs change the level in the effect, so the voice code can be anything.
Part partWithVoice(const std::string& voice) {
    return makeTestPart(voice, "kall = (0.5 + kK1) * (0.5 + kK2) * (0.5 + kK3) * (0.5 + kK4)\n"
                               "aL = aL * kall\naR = aR * kall");
}

} // namespace

TEST_CASE("A good part passes with a measured level", "[csound][check]") {
    const CheckResult result = check(healthyPart());
    INFO(result.error);
    CHECK(result.ok);
    CHECK(result.error.empty());
    CHECK(result.rms > 0.001);
    CHECK(result.peak > result.rms);
    const double wanted = std::min(0.09 / result.rms, 0.85 / result.peak);
    CHECK(result.gain == Catch::Approx(wanted));
    CHECK(result.cpuLoad > 0.0);
    CHECK(result.cpuLoad < 0.25);
    CHECK(knobEffects(healthyPart(), result) == "");
}

TEST_CASE("The level measurement is exact", "[csound][check]") {
    Part part = partWithVoice("aL = 0.5\naR = -0.25");
    part.notes = {{0.0, 8.0, 60, 1.0}};
    const CheckResult result = check(part);
    INFO(result.error);
    CHECK(result.ok);
    CHECK(result.peak == Catch::Approx(0.5));
    // 4 seconds of sound in 5.2 seconds of audio
    CHECK(result.rms == Catch::Approx(std::sqrt((0.25 + 0.0625) / 2.0 * 4.0 / 5.2)).epsilon(0.001));
    CHECK(result.gain == Catch::Approx(0.09 / result.rms));
}

TEST_CASE("Two checks of a part give the same numbers", "[csound][check]") {
    const CheckResult first = check(example("Grain cloud"));
    const CheckResult second = check(example("Grain cloud"));
    CHECK(first.ok);
    CHECK(first.rms == second.rms);
    CHECK(first.peak == second.peak);
}

TEST_CASE("The check and the playback give the same audio level", "[csound][check]") {
    const Part& part = example("Disco bass");
    const CheckResult result = check(part);
    const auto instrument = load(part);
    REQUIRE(instrument);
    std::vector<NoteEvent> events = eventsOf(part);
    std::erase_if(events, [](const NoteEvent& event) { return event.sampleOffset >= 4 * 48000; });
    const Stereo audio = render(*instrument, events, static_cast<int>(5.2 * 48000), {333}, startValues(part));
    CHECK(extremesOf(audio).peak == result.peak);
}

TEST_CASE("The check fails for silence, runaway values and errors", "[csound][check]") {
    const auto errorOf = [](const Part& part) {
        const CheckResult result = check(part);
        CHECK_FALSE(result.ok);
        CHECK(result.error.size() <= 800);
        return result.error;
    };
    CHECK_THAT(errorOf(partWithVoice("a1 = 1")), ContainsSubstring("silence"));
    CHECK_THAT(errorOf(partWithVoice("aL = 0.00001")), ContainsSubstring("silence"));
    CHECK_THAT(errorOf(partWithVoice("")), ContainsSubstring("silence"));
    CHECK_THAT(errorOf(partWithVoice("aL = a(log(-1))")), ContainsSubstring("invalid or runaway"));
    CHECK_THAT(errorOf(partWithVoice("aL = 1e7")), ContainsSubstring("invalid or runaway"));
    CHECK_THAT(errorOf(partWithVoice("aL = 1 / 0 * 1e300")), ContainsSubstring("invalid or runaway"));
    CHECK_THAT(errorOf(partWithVoice("aL = 1\naL oscili amissing, 440")), ContainsSubstring("amissing"));
    CHECK_THAT(errorOf(partWithVoice("aL = 1\nouts aL, aL")), ContainsSubstring("voice line 2"));
    CHECK_THAT(errorOf(partWithVoice("aL oscili 1, 440, 77")), ContainsSubstring("voice line 1"));

    Part empty = healthyPart();
    empty.notes.clear();
    CHECK_THAT(errorOf(empty), ContainsSubstring("no notes"));
}

TEST_CASE("The check finds an error that appears later in the part", "[csound][check]") {
    Part part = partWithVoice("aL oscili 0.3, iFreq, (iNote == 72 ? 77 : -1)\naR = aL");
    CHECK(check(part).ok);
    part.notes.push_back({6.0, 0.5, 72, 0.8});
    const CheckResult result = check(part);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.error, ContainsSubstring("ftable"));
}

TEST_CASE("The check finds a knob that does nothing", "[csound][check]") {
    Part part =
        makeTestPart("aL vco2 0.3 * (0.2 + kK1), iFreq * (1 + kK3)\naR = aL", "aL = aL * (0.2 + kK4)");
    const CheckResult result = check(part);
    CHECK(result.ok); // the part can play (K7)
    CHECK(knobEffects(part, result) == " s2");
}

TEST_CASE("Random opcodes do not hide a knob that does nothing", "[csound][check]") {
    const Part part = makeTestPart("aL rand 0.3\naR pinkish 0.3", "aL = aL * (0.2 + kK1)");
    CHECK(knobEffects(part, check(part)) == " s2 s3 s4");
}

TEST_CASE("The threshold for an audible knob is about 1 dB", "[csound][check]") {
    const auto isAudible = [](const std::string& range) {
        return check(makeTestPart("aL vco2 0.3, iFreq\naR = aL",
                                  "aL = aL * (1 - kK1 * " + range + ")\naR = aR * (1 - kK1 * " + range + ")"))
                   .knobEffects[0] == KnobEffect::audible;
    };
    CHECK(isAudible("0.2"));
    CHECK(isAudible("0.12"));
    CHECK_FALSE(isAudible("0.08"));
    CHECK_FALSE(isAudible("0.01"));
}

TEST_CASE("The check fails if a knob breaks the sound at the end of its range", "[csound][check]") {
    Part part = partWithVoice("aL vco2 0.3, iFreq\naR = aL");
    part.code[1].text += "\naL = aL * (kK3 > 0.9 ? 1e9 : 1)";
    const CheckResult result = check(part);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.error, ContainsSubstring("knob 3"));
    CHECK_THAT(result.error, ContainsSubstring("maximum"));
}

TEST_CASE("The check stops early for a part that is too slow", "[csound][check]") {
    const Part part = slowPart();
    const auto start = std::chrono::steady_clock::now();
    const CheckResult result = check(part);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    INFO(result.error);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.error, ContainsSubstring("processor time"));
    CHECK_THAT(result.error, ContainsSubstring("the limit is 25%"));
    CHECK(result.cpuLoad > 0.25);
    CHECK(seconds < 20.0);
}

TEST_CASE("The check finds short moments with much work", "[csound][check]") {
    const CheckResult result = check(peakPart());
    INFO(result.error);
    CHECK_FALSE(result.ok);
    CHECK(result.cpuLoad < 0.25);
    CHECK_THAT(result.error, ContainsSubstring("too much processor time in some short moments"));
}

TEST_CASE("The check measures the processor load of the bars with the most notes", "[csound][check]") {
    // The first two bars have one short note. The other notes sound in the bars 5 and 6.
    Part part = slowPart();
    for (Note& note : part.notes)
        note.start += 16.0;
    part.notes.insert(part.notes.begin(), {0.0, 4.0, 60, 0.8});
    part.bars = 8;
    part.steps = 128;
    const CheckResult result = check(part);
    INFO(result.error);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.error, ContainsSubstring("processor time"));
    CHECK(result.cpuLoad > 0.25);
    // The level comes from the first bars.
    Part first = part;
    first.notes.resize(1);
    const CheckResult reference = check(first);
    CHECK(reference.ok);
    CHECK(result.rms == reference.rms);

    // The long notes start before the densest bars.
    Part held = slowPart();
    for (std::size_t i = 0; i < held.notes.size(); ++i)
        held.notes[i] = {4.0 + 4.0 * (static_cast<double>(i) / 32.0), 24.0, 40 + static_cast<int>(i), 0.8};
    held.notes.insert(held.notes.begin(), {0.0, 4.0, 60, 0.8});
    held.bars = 8;
    held.steps = 128;
    CHECK(check(held).cpuLoad > 0.25);
}

TEST_CASE("The check plays the length of the track with its repeats", "[csound][check]") { // T6
    const auto isEqual = [](const CheckResult& a, const CheckResult& b) {
        INFO(a.error << b.error);
        CHECK(a.ok);
        return a.ok && b.ok && a.rms == b.rms && a.peak == b.peak && a.gain == b.gain;
    };
    const std::string voice = "aL oscili 0.3 * iVel, iFreq\naR = aL";
    Part part = partWithVoice(voice);
    part.notes = {{0.0, 0.5, 60, 0.8}, {1.5, 0.5, 67, 0.6}};
    part.bars = 1;
    part.steps = 12;
    Part repeated = part; // the two bars of the excerpt, without a repeat in them
    repeated.bars = 2;
    repeated.steps = 32;
    repeated.notes = {{0.0, 0.5, 60, 0.8}, {1.5, 0.5, 67, 0.6}, {3.0, 0.5, 60, 0.8},
                      {4.5, 0.5, 67, 0.6}, {6.0, 0.5, 60, 0.8}, {7.5, 0.5, 67, 0.6}};
    const CheckResult result = check(part);
    CHECK(isEqual(result, check(repeated)));

    Part once = repeated;
    once.notes.resize(2);
    CHECK_FALSE(isEqual(result, check(once)));

    // The notes after the end do not play. The user can switch a muted step on at any time.
    part.notes.push_back({3.0, 0.5, 72, 1.0});
    part.notes.push_back({6.0, 0.5, 72, 1.0});
    part.mutedSteps = {6};
    CHECK(isEqual(check(part), result));
}

TEST_CASE("The check plays the shifts and the retrigs", "[csound][check]") {
    const auto isEqual = [](const CheckResult& a, const CheckResult& b) {
        INFO(a.error << b.error);
        CHECK(a.ok);
        return a.ok && b.ok && a.rms == b.rms && a.peak == b.peak && a.gain == b.gain;
    };
    Part part = partWithVoice("aL oscili 0.3 * iVel, iFreq\naR = aL");
    part.notes = {{0.0, 0.5, 60, 0.8}, {1.0, 0.5, 67, 0.8}, {7.95, 0.5, 72, 0.8}};
    part.bars = 2;
    part.steps = 32;
    const CheckResult plain = check(part);
    StepSettings first;
    first.shift = -0.5;
    StepSettings second;
    second.step = 4;
    second.shift = 0.5;
    second.retrig = Retrig{RetrigRate::r16, 2, -0.5};
    StepSettings last; // its note sounds only in the second pass, which is after the excerpt
    last.step = 31;
    last.shift = 0.5;
    part.stepSettings = {first, second, last};
    Part expected = part; // the same sound without settings. The note before beat 0 comes at the end
    expected.stepSettings.clear();
    expected.notes = {{1.125, 0.25, 67, 0.8}, {1.375, 0.25, 67, 0.4}, {7.875, 0.5, 60, 0.8}};
    const CheckResult result = check(part);
    CHECK(isEqual(result, check(expected)));
    CHECK_FALSE(isEqual(result, plain));
    part.mutedSteps = {4}; // the user can switch it on at any time
    CHECK(isEqual(check(part), result));
}

TEST_CASE("The check finds a note that a shift moves into the second pass", "[csound][check]") {
    Part part = partWithVoice("aL oscili 0.3 * iVel, iFreq\naR = aL");
    part.notes = {{15.95, 0.5, 60, 0.8}};
    part.bars = 4;
    part.steps = 64;
    StepSettings settings;
    settings.step = 63;
    settings.shift = 0.5;
    part.stepSettings = {settings};
    const CheckResult result = check(part); // the first bars of the part are silent
    INFO(result.error);
    CHECK(result.ok);
}

TEST_CASE("Step values and conditions do not change the check", "[csound][check]") { // K7
    Part part = healthyPart();
    const CheckResult plain = check(part);
    REQUIRE(plain.ok);
    for (int step = 0; step < 32; ++step) {
        StepSettings settings;
        settings.step = step;
        settings.values = {0.0, 0.0, 0.0, 0.0};
        settings.condition = StepCondition{StepCondition::Kind::ratio, 50, 8, 8, false};
        part.stepSettings.push_back(settings);
    }
    const CheckResult result = check(part);
    INFO(result.error);
    CHECK(result.ok);
    CHECK(knobEffects(part, result) == "");
    CHECK(result.rms == plain.rms);
    CHECK(result.gain == plain.gain);
}

TEST_CASE("A retrig increases the load in the check", "[csound][check]") {
    Part part = slowPart();
    for (std::size_t i = 0; i < part.notes.size(); ++i)
        part.notes[i] = {0.0, 0.125, 40 + static_cast<int>(i), 0.8};
    part.bars = 2;
    part.steps = 32;
    const double once = check(part).cpuLoad;
    StepSettings settings;
    settings.retrig = Retrig{RetrigRate::r32, 32, 0.0};
    part.stepSettings = {settings};
    const CheckResult result = check(part);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.error, ContainsSubstring("processor time"));
    CHECK(result.cpuLoad > 4.0 * once);
}

TEST_CASE("The check measures the load of a short track with its repeats", "[csound][check]") {
    Part part = slowPart();
    for (std::size_t i = 0; i < part.notes.size(); ++i)
        part.notes[i] = {0.0, 0.25, 40 + static_cast<int>(i), 0.8};
    part.bars = 1;
    part.steps = 1;
    const CheckResult repeated = check(part);
    CHECK_FALSE(repeated.ok);
    CHECK_THAT(repeated.error, ContainsSubstring("processor time"));
    part.bars = 2;
    part.steps = 32;
    CHECK(repeated.cpuLoad > 4.0 * check(part).cpuLoad);

    // The notes after the end can be as expensive as they want.
    part = slowPart();
    for (Note& note : part.notes)
        note.start += 4.0;
    part.notes.insert(part.notes.begin(), {0.0, 0.5, 60, 0.8});
    part.steps = 16;
    CHECK(check(part).cpuLoad < 0.25);
}

TEST_CASE("The gain gives each accepted part the same level", "[csound][check]") {
    const auto scaled = [](const std::string& scale) {
        Part part = partWithVoice("aL oscili 0.3, iFreq\naR = aL");
        part.code[1].text += "\naL = aL * " + scale + "\naR = aR * " + scale;
        return check(part);
    };
    const CheckResult reference = scaled("1");
    REQUIRE(reference.ok);
    const double level = reference.rms * reference.gain;
    for (const char* scale : {"0.035", "0.1", "10", "1000", "30000", "100000"}) {
        const CheckResult result = scaled(scale);
        INFO(scale << " " << result.error);
        CHECK(result.ok);
        CHECK(result.rms * result.gain == Catch::Approx(level).epsilon(0.001));
        CHECK(result.gain >= kMinPartGain);
        CHECK(result.gain <= kMaxPartGain);
    }
    for (const char* scale : {"0.025", "0.01", "0.006"}) {
        const CheckResult result = scaled(scale);
        INFO(scale);
        CHECK_FALSE(result.ok);
        CHECK_THAT(result.error, ContainsSubstring("too quiet"));
        CHECK_THAT(result.error, ContainsSubstring("increase the level"));
    }
}

TEST_CASE("The check starts at the first bar with notes and accepts extreme tempos", "[csound][check]") {
    Part part = healthyPart();
    for (Note& note : part.notes)
        note.start += 8.0;
    part.bars = 4;
    part.steps = 64;
    CHECK(check(part).ok);
    for (const double tempo : {20.0, 60.0, 240.0, 400.0}) {
        const CheckResult result = check(healthyPart(), tempo);
        INFO(tempo << " " << result.error);
        CHECK(result.ok);
    }
    CHECK_FALSE(check(healthyPart(), 0.0).ok);
}

TEST_CASE("A cancelled check stops soon", "[csound][check]") {
    std::atomic<bool> cancelled{true};
    const Part part = healthyPart();
    const CheckResult before = backend().check({.part = part, .cancelled = &cancelled});
    CHECK_FALSE(before.ok);
    CHECK_FALSE(before.error.empty());

    cancelled = false;
    std::thread stopper([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        cancelled = true;
    });
    const auto start = std::chrono::steady_clock::now();
    const CheckResult during = backend().check({.part = example("Grain cloud"), .cancelled = &cancelled});
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    stopper.join();
    CHECK_FALSE(during.ok);
    CHECK(seconds < 2.0);
}

TEST_CASE("Checks, loads and playback run at the same time", "[csound][check]") {
    const Part& part = example("Dub chords");
    const auto instrument = load(part);
    REQUIRE(instrument);
    const auto events = eventsOf(part);
    const Stereo reference = render(*load(part), events, 48000 * 4, {256}, startValues(part));
    std::vector<std::thread> threads;
    std::atomic<int> good{0};
    for (const char* title : {"House kit", "Disco bass", "Grain cloud"}) {
        threads.emplace_back([&good, title] { good += check(example(title)).ok ? 1 : 0; });
        threads.emplace_back([&good, title] { good += load(example(title)) != nullptr ? 1 : 0; });
    }
    const Stereo audio = render(*instrument, events, 48000 * 4, {256}, startValues(part));
    for (std::thread& thread : threads)
        thread.join();
    CHECK(good == 6);
    CHECK(audio == reference);
}

// --- F7: sounds with 16 knobs, and the method of the check ---

namespace {

/// Each of the 16 knobs changes the level a little, so each one is audible at both ends of its range.
std::string levelOfAllKnobs() {
    std::string code = "kall = 1\n";
    for (int i = 1; i <= kKnobCount; ++i)
        code += "kall = kall * (0.8 + 0.4 * kK" + std::to_string(i) + ")\n";
    return code + "aL = aL * kall\naR = aR * kall\n";
}

/// Shows if a level is at the end of a range.
std::string isAtEnd(int knob, bool isMaximum) {
    return "kK" + std::to_string(knob) + (isMaximum ? " > 0.99" : " < 0.01");
}

/// Knob 12 is the size of a room, and knob 11 is its level.
Part roomPart(double level) {
    Part part = makeTestPart16(
        "aL oscili 0.2 * iVel, iFreq\naR = aL",
        "kall = 1\n"
        "kall = kall * (0.8 + 0.4 * kK1) * (0.8 + 0.4 * kK2) * (0.8 + 0.4 * kK3) * (0.8 + 0.4 * kK4)\n"
        "kall = kall * (0.8 + 0.4 * kK5) * (0.8 + 0.4 * kK6) * (0.8 + 0.4 * kK7) * (0.8 + 0.4 * kK8)\n"
        "kall = kall * (0.8 + 0.4 * kK9) * (0.8 + 0.4 * kK10) * (0.8 + 0.4 * kK13) * (0.8 + 0.4 * kK14)\n"
        "kall = kall * (0.8 + 0.4 * kK15) * (0.8 + 0.4 * kK16)\n"
        "aL = aL * kall\naR = aR * kall\n"
        "awl, awr reverbsc aL, aR, 0.5 + 0.45 * kK12, 8000\n"
        "aL = aL + awl * kK11\naR = aR + awr * kK11\n");
    part.knobs[10] = testKnob(0.0, 1.0, level);
    part.knobs[10].label = "Room";
    part.knobs[11].label = "Room size";
    return part;
}

/// Delay lines in the voice that need much memory only if the condition is true. The limit is 64 MB, and a
/// delay of 1.9 seconds needs 0.75 MB. A delay is 2 seconds long at most.
std::string delaysIf(const std::string& condition, int count, const std::string& seconds) {
    std::string code = "itime = 0.01 + (" + condition + " ? " + seconds + " : 0)\n";
    for (int i = 0; i < count; ++i)
        code += "aL = aL + delay(aL, itime) * 0.001\n";
    return code;
}

std::vector<std::filesystem::path> storedAnswers(const std::string& model) {
    std::vector<std::filesystem::path> files;
    const auto folder = std::filesystem::path(OCTET_SOURCE_DIR) / "quality/results" / model / "first";
    for (const auto& entry : std::filesystem::directory_iterator(folder))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::ranges::sort(files);
    return files;
}

} // namespace

TEST_CASE("The check names the knob that breaks the sound on each knob page", "[csound][check]") { // G5, F7
    const int knob = GENERATE(1, 6, 11, 16); // a different place on each knob page
    const bool isMaximum = GENERATE(false, true);
    CAPTURE(knob, isMaximum);
    Part part = makeTestPart16("aL vco2 0.2, iFreq\naR = aL", levelOfAllKnobs());
    REQUIRE(check(part).ok);
    part.code[1].text += "aL = aL * (" + isAtEnd(knob, isMaximum) + " ? 1e9 : 1)\n";
    const CheckResult result = check(part);
    CHECK_FALSE(result.ok);
    const std::string place = displayPlace(static_cast<std::size_t>(knob - 1), true);
    CHECK_THAT(result.error, ContainsSubstring("with " + place + " (kK" + std::to_string(knob) +
                                               ", \"Knob\") at its " +
                                               (isMaximum ? "maximum: " : "minimum: ")));
    CHECK_THAT(result.error, ContainsSubstring("invalid or runaway"));
}

TEST_CASE("The first bad knob gives the error, and each check gives the same one", "[csound][check]") { // H3
    Part part = makeTestPart16("aL vco2 0.2, iFreq\naR = aL", levelOfAllKnobs());
    part.code[1].text += "aL = aL * (" + isAtEnd(14, true) + " ? 1e9 : 1)\n" + //
                         "aL = aL * (" + isAtEnd(7, true) + " ? 1e9 : 1)\n" +  //
                         "aL = aL * (" + isAtEnd(7, false) + " ? 1e9 : 1)\n";
    for (int i = 0; i < 5; ++i)
        CHECK_THAT(check(part).error, ContainsSubstring("with Shape 3 (kK7, \"Knob\") at its minimum"));
}

TEST_CASE("The check finds a knob that fails alone, also if the other knobs of its page hide it",
          "[csound][check]") { // G5, F7
    SECTION("A resonance makes a filter stable at a high cutoff") {
        Part part = makeTestPart16("aL vco2 0.2 * iVel, iFreq\naR = aL\n"
                                   "aL, ahigh, aband svfilter aL, kK13, kK14\naR = aL\n",
                                   levelOfAllKnobs());
        part.knobs[12] = testKnob(80.0, 14000.0, 1200.0);
        part.knobs[12].unit = "Hz";
        part.knobs[13] = testKnob(1.0, 50.0, 2.0);
        const CheckResult result = check(part);
        CHECK_FALSE(result.ok);
        CHECK_THAT(result.error, ContainsSubstring("with Filter 1 (kK13, \"Knob\") at its maximum: "));
    }
    SECTION("A long time makes the growth of an echo slow") {
        Part part = makeTestPart16("aL vco2 0.2 * iVel, iFreq\naR = aL\n",
                                   levelOfAllKnobs() + "abuf delayr 1.5\n"
                                                       "aecho deltap3 a(kK10)\n"
                                                       "delayw aL + aecho * kK11\n"
                                                       "aL = aL + aecho * 0.5\naR = aL\n");
        part.knobs[9] = testKnob(0.01, 1.2, 0.05);
        part.knobs[10] = testKnob(0.0, 1.2, 0.4);
        const CheckResult result = check(part);
        CHECK_FALSE(result.ok);
        CHECK_THAT(result.error, ContainsSubstring("with Effects 3 (kK11, \"Knob\") at its maximum: "));
    }
}

TEST_CASE("The check finds an error that comes after the first audible difference of a knob",
          "[csound][check]") { // G5, F7
    const bool isMaximum = GENERATE(false, true);
    CAPTURE(isMaximum);
    // The other knobs of the page stop the error, so only a complete render of this knob alone finds it.
    Part part = makeTestPart16("aL vco2 0.2, iFreq\naR = aL", levelOfAllKnobs());
    part.code[1].text += "kwhen timeinsts\n"
                         "aL = aL * (kwhen > 2 && abs(kK6 - 0.5) < 0.1 && " +
                         isAtEnd(5, isMaximum) + " ? 1e9 : 1)\n";
    const CheckResult result = check(part);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.error, ContainsSubstring(std::string("with Shape 1 (kK5, \"Knob\") at its ") +
                                               (isMaximum ? "maximum: " : "minimum: ")));
}

TEST_CASE("Four knobs that fail only together are no error", "[csound][check]") { // F7
    Part part = makeTestPart16("aL vco2 0.2, iFreq\naR = aL", levelOfAllKnobs());
    part.code[1].text += "aL = aL * (kK5 + kK6 + kK7 + kK8 > 3.9 ? 1e9 : 1)\n";
    const CheckResult result = check(part);
    INFO(result.error);
    CHECK(result.ok);
    CHECK(knobEffects(part, result) == "");
}

TEST_CASE("The check finds the knobs without an effect on each knob page", "[csound][check]") { // K7, F7
    Part part = makeTestPart16("aL vco2 0.2, iFreq\naR = aL",
                               "kall = 1\n"
                               "kall = kall * (0.8 + 0.4 * kK1) * (0.8 + 0.4 * kK2) * (0.8 + 0.4 * kK4)\n"
                               "kall = kall * (0.8 + 0.4 * kK5) * (0.8 + 0.4 * kK6) * (0.8 + 0.4 * kK7)\n"
                               "kall = kall * (0.8 + 0.4 * kK9) * (0.8 + 0.4 * kK11) * (0.8 + 0.4 * kK12)\n"
                               "kall = kall * (0.8 + 0.4 * kK13) * (0.8 + 0.4 * kK14) * (0.8 + 0.4 * kK15)\n"
                               "aL = aL * kall\naR = aR * kall");
    const CheckResult result = check(part);
    INFO(result.error);
    CHECK(result.ok); // the part can play
    CHECK(knobEffects(part, result) == " s3 s8 s10 s16");
}

TEST_CASE("A knob that acts at only one end of its range is audible", "[csound][check]") { // K7, F7
    // Both ends are near for the test: the starting value is in the middle, or near one end.
    const double value = GENERATE(0.2, 0.5, 0.8);
    const bool isMaximum = GENERATE(false, true);
    CAPTURE(value, isMaximum);
    Part part = makeTestPart("aL vco2 0.2, iFreq\naR = aL",
                             "kend = " + isAtEnd(1, isMaximum) + " ? 0.5 : 1\naL = aL * kend\n"
                             "aR = aR * kend");
    part.knobs[0] = testKnob(0.0, 1.0, value);
    CHECK(knobEffects(part, check(part)) == " s2 s3 s4");
}

TEST_CASE("Two small changes at the ends of a knob count together", "[csound][check]") { // K7
    // 8 percent less at the minimum and 8 percent more at the maximum. Each one alone is not audible.
    const Part part = makeTestPart("aL vco2 0.3, iFreq\naR = aL",
                                   "aL = aL * (0.92 + 0.16 * kK1)\naR = aR * (0.92 + 0.16 * kK1)");
    CHECK(knobEffects(part, check(part)) == " s2 s3 s4");
}

TEST_CASE("The size of a room is audible, also if the room starts at zero", "[csound][check]") { // K7, F7
    CHECK(knobEffects(roomPart(0.5), check(roomPart(0.5))) == "");
    Part part = roomPart(0.0);
    CHECK(knobEffects(part, check(part)) == "");
    part.knobs[10].locked = true;
    CHECK(knobEffects(part, check(part)) == " h12");
    part.knobs[10].locked = false;
    part.knobs[3].locked = part.knobs[11].locked = true; // these locks do not hide it
    CHECK(knobEffects(part, check(part)) == "");
}

TEST_CASE("A lock is not the reason if the code does not use a knob", "[csound][check]") { // K7, F7
    Part part = makeTestPart("aL vco2 0.2, iFreq\naR = aL", "aL = aL * (0.5 + kK1) * (0.5 + kK3)");
    part.knobs[0].locked = part.knobs[1].locked = true;
    CHECK(knobEffects(part, check(part)) == " s2 s4");
}

TEST_CASE("An error in the second test of a silent knob is no error of the part", "[csound][check]") { // F7
    // The other knobs start at 0.2. In the middle of their ranges, the level is too high.
    Part part = makeTestPart("aL vco2 0.2, iFreq\naR = aL",
                             "aL = aL * (1 + kK2 + kK3 + kK4)\naR = aL\n"
                             "aL = aL * (kK2 + kK3 + kK4 > 1.45 && kK2 < 0.6 && kK3 < 0.6 ? 1e9 : 1)");
    for (std::size_t i = 1; i < 4; ++i)
        part.knobs[i] = testKnob(0.0, 1.0, 0.2);
    const CheckResult result = check(part);
    INFO(result.error);
    CHECK(result.ok);
    CHECK(knobEffects(part, result) == " s1");
}

TEST_CASE("The check names a knob that needs too much memory, and tests the others", "[csound][check]") {
    const std::string voice = "aL oscili 0.2, iFreq\n";
    Part part = makeTestPart16(voice + delaysIf("iK10 > 0.9", 90, "1.9") + "aR = aL", levelOfAllKnobs());
    CheckResult result = check(part);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.error, ContainsSubstring("with Effects 2 (kK10, \"Knob\") at its maximum: "));
    CHECK_THAT(result.error, ContainsSubstring("memory"));

    // Only the four knobs together need the memory. The check never moves them together.
    part.code[0].text = voice + delaysIf("iK9 + iK10 + iK11 + iK12 > 3.9", 90, "1.9") + "aR = aL";
    result = check(part);
    INFO(result.error);
    CHECK(result.ok);
    CHECK(knobEffects(part, result) == "");
}

TEST_CASE("The renders of the check do not need more memory together", "[csound][check]") { // H3, F7
    // Each condition alone fits into the memory. An instrument uses a block of memory again only for the same
    // size, so two of them do not fit into one instrument, also after a reset. The check has four instruments
    // at most, so one of them gets two of these five knobs.
    const std::string voice = "aL oscili 0.2, iFreq\n" + delaysIf("iK1 > 0.9", 40, "1.9") +
                              delaysIf("iK4 > 0.9", 45, "1.7") + delaysIf("iK8 > 0.9", 51, "1.5") +
                              delaysIf("iK11 > 0.9", 58, "1.3") + delaysIf("iK16 > 0.9", 69, "1.1");
    const Part part = makeTestPart16(voice + "aR = aL", levelOfAllKnobs());
    for (int i = 0; i < 3; ++i) {
        const CheckResult result = check(part);
        INFO(result.error);
        CHECK(result.ok);
        CHECK(knobEffects(part, result) == "");
    }
}

TEST_CASE("A release after a long note is audible in the check", "[csound][check]") { // K7, F7
    Part part = makeTestPart("kenv linsegr 0, 0.01, 1, 0.05 + iK1, 0\naL vco2 0.2 * kenv, iFreq\naR = aL",
                             "aL = aL * (0.5 + kK2) * (0.5 + kK3) * (0.5 + kK4)");
    part.notes = {{0.0, 16.0, 48, 0.8}};
    part.bars = 4;
    part.steps = 64;
    const CheckResult result = check(part);
    INFO(result.error);
    CHECK(result.ok);
    CHECK(knobEffects(part, result) == "");
    // The level and the gain are those of the note as it plays.
    Part endless = part;
    endless.code[0].text = "kenv linseg 0, 0.01, 1\naL vco2 0.2 * kenv, iFreq\naR = aL";
    const CheckResult reference = check(endless);
    CHECK(result.rms == Catch::Approx(reference.rms).epsilon(1.0e-6));
    CHECK(knobEffects(endless, reference) == " s1");
}

TEST_CASE("The check gives the same result each time, and at each sample rate", "[csound][check]") { // H3, F7
    const std::size_t index = GENERATE(0U, 1U, 2U, 3U, 4U);
    const Part& part = knobPageParts().at(index);
    const CheckResult first = check(part);
    for (const double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        INFO(part.title << " at " << rate);
        const CheckResult result = backend().check({.part = part, .sampleRate = rate});
        INFO(result.error);
        CHECK(result.ok);
        CHECK(knobEffects(part, result) == "");
        CHECK(result.rms == Catch::Approx(first.rms).epsilon(0.2)); // the sound depends on the rate
        if (rate == 48000.0) {
            CHECK(result.rms == first.rms);
            CHECK(result.peak == first.peak);
            CHECK(result.gain == first.gain);
        }
    }
}

TEST_CASE("The user can cancel each step of the check, and the check has a time limit", "[csound][check]") {
    // Two silent knobs, a page that fails and a lock: the check needs all of its steps.
    Part part = knobPageParts().at(3);
    part.code[1].text += "\naL = aL * (kK5 / 1.0 > 1e6 ? 1e9 : 1)";
    part.knobs[0].locked = true;
    for (const std::size_t knob : {2U, 9U}) {
        const std::string name = "K" + std::to_string(knob + 1);
        for (CodeSection& section : part.code)
            section.text = std::regex_replace(section.text, std::regex("\\b[ik]" + name + "\\b"), "(0.3)");
    }
    const auto secondsSince = [](auto start) {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    };
    const auto begin = std::chrono::steady_clock::now();
    const CheckResult complete = check(part);
    const double total = secondsSince(begin);
    INFO(complete.error);
    REQUIRE(complete.ok);
    REQUIRE(knobEffects(part, complete) == " s3 s10");

    constexpr int kSteps = 12;
    for (int i = 0; i < kSteps; ++i) {
        const double limit = total * i / kSteps;
        CAPTURE(i, limit);
        const auto start = std::chrono::steady_clock::now();
        const CheckResult late = csound::checkPart({.part = part}, limit);
        CHECK(secondsSince(start) < limit + 1.0);
        if (i < kSteps / 2) // the computer can be faster this time
            CHECK_THAT(late.error, ContainsSubstring("the check did not end in "));

        std::atomic<bool> cancelled{false};
        std::thread stopper([&] {
            std::this_thread::sleep_for(std::chrono::duration<double>(limit));
            cancelled = true;
        });
        const CheckResult stopped = backend().check({.part = part, .cancelled = &cancelled});
        stopper.join();
        CHECK((stopped.ok ? i >= kSteps / 2 : stopped.error == "The check was cancelled."));
    }
}

TEST_CASE("The check of the stored answers has the result of the method before F7", "[csound][check]") {
    // The method before F7 rendered both ends of each knob completely and compared them. These are its
    // results for the 50 answers of one model. All other answers were good, except number 46: its note is
    // longer than two bars, so the method before F7 did not hear the end of the room.
    const std::map<std::string, std::string> expected{
        {"12", "produced silence"}, {"23", "is not known"}, {"32", "too quiet"}, {"33", "too quiet"}, //
        {"34", " s2 s3"},           {"42", " s3"},          {"50", " s3"}};
    int count = 0;
    for (const auto& path : storedAnswers("claude-code-haiku")) {
        std::stringstream text;
        text << std::ifstream(path).rdbuf();
        const PartImportResult parsed = parsePart(text.str());
        REQUIRE(parsed.part);
        const CheckResult result = check(*parsed.part);
        const auto known = expected.find(path.stem().string());
        const std::string wanted = known != expected.end() ? known->second : "";
        INFO(path.filename() << " " << result.error);
        CHECK(result.ok == (wanted.empty() || wanted.starts_with(" s")));
        if (result.ok)
            CHECK(knobEffects(*parsed.part, result) == wanted);
        else
            CHECK_THAT(result.error, ContainsSubstring(wanted));
        ++count;
    }
    CHECK(count == 50);
}
