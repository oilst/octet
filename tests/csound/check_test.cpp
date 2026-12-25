// The offline check: levels, errors, knobs, speed and cancellation.
#include "CsoundTestSupport.h"
#include <atomic>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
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
    CHECK(result.knobAudible == std::array{true, true, true, true});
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
    float peak = 0.0F;
    for (const float sample : audio.left)
        peak = std::max(peak, std::abs(sample));
    CHECK(static_cast<double>(peak) == result.peak);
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
    CHECK(result.knobAudible == std::array{true, false, true, true});
}

TEST_CASE("Random opcodes do not hide a knob that does nothing", "[csound][check]") {
    const CheckResult result = check(makeTestPart("aL rand 0.3\naR pinkish 0.3", "aL = aL * (0.2 + kK1)"));
    CHECK(result.knobAudible == std::array{true, false, false, false});
}

TEST_CASE("The threshold for an audible knob is about 1 dB", "[csound][check]") {
    const auto isAudible = [](const std::string& range) {
        return check(makeTestPart("aL vco2 0.3, iFreq\naR = aL",
                                  "aL = aL * (1 - kK1 * " + range + ")\naR = aR * (1 - kK1 * " + range + ")"))
            .knobAudible[0];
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
    CHECK(result.knobAudible == std::array{true, true, true, true});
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
