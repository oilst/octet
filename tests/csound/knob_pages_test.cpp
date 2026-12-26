// Tests of sounds with 16 knobs (F7).
#include "KnobPageParts.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

using namespace octet;
using namespace octet::test;

namespace {

StepValues valueOf(std::size_t knob, double value) {
    StepValues values;
    values.value[knob] = value;
    values.mask = static_cast<std::uint16_t>(1U << knob);
    return values;
}

/// A different value for each knob. A float has it exactly.
double valueFor(std::size_t knob) {
    return static_cast<double>(knob + 1) / 32.0;
}

} // namespace

TEST_CASE("The parts with 16 knobs pass the check, and each knob is audible", "[csound][knob-pages]") { // K7
    const std::size_t index = GENERATE(range(0U, 5U));
    const Part& part = knobPageParts().at(index);
    const CheckResult result = backend().check({.part = part});
    INFO(part.title << ": " << result.error);
    REQUIRE(part.knobs.hasPages());
    CHECK(result.ok);
    CHECK(knobEffects(part, result) == "");
}

TEST_CASE("The parts with 16 knobs have the usual order of the knobs", "[csound][knob-pages]") {
    for (const Part& part : knobPageParts()) {
        INFO(part.title);
        const KnobList& knobs = part.knobs;
        CHECK(knobs[8].label == (part.title == "Pad 16" ? "Chorus" : "Drive"));
        CHECK(knobs[12].label == "Cutoff");
        CHECK(knobs[13].label == "Reso");
        if (part.pitched)
            CHECK(knobs[4].label == "Attack");
        for (const Knob& knob : knobs) {
            INFO(knob.label);
            CHECK_FALSE(knob.label.empty());
            CHECK(knob.min < knob.max);
            CHECK(knob.min <= knob.value);
            CHECK(knob.value <= knob.max);
        }
    }
}

TEST_CASE("A fast change of a knob gives no click in the parts with 16 knobs", "[csound][knob-pages]") { // F6
    Part part = knobPageParts().at(GENERATE(range(0U, 5U)));
    for (const CodeSection& section : part.code)
        CHECK(movingFilters(section.text) == 0);
    for (const int pitch : {36, 60}) { // see the same test of the examples
        if (part.pitched)
            part.notes = {{0.0, 1.0, pitch, 0.9},
                          {1.0, 1.0, pitch, 0.9},
                          {2.0, 1.0, pitch, 0.9},
                          {3.0, 1.0, pitch, 0.9}};
        else if (pitch != 36)
            continue;
        for (std::size_t knob = 0; knob < part.knobs.size(); ++knob) {
            INFO(part.title << ", " << part.knobs[knob].label << ", MIDI " << pitch);
            CHECK(clickFactor(part, knob) < 3.5);
        }
    }
}

namespace {

/// Renders the part with these values of the knobs, for example {"Wave", 1.0}.
Stereo renderWith(const Part& part, const std::vector<std::pair<std::string, double>>& values, int length) {
    auto knobs = startValues(part);
    for (const auto& [label, value] : values) {
        const auto found = std::ranges::find(part.knobs, label, &Knob::label);
        REQUIRE(found != part.knobs.end());
        knobs[static_cast<std::size_t>(found - part.knobs.begin())] = value;
    }
    const auto instrument = load(part);
    REQUIRE(instrument);
    return render(*instrument, eventsOf(part), length, {512}, knobs);
}

double levelOf(const std::vector<float>& audio, int start, int length) {
    double sum = 0.0;
    for (int i = start; i < start + length; ++i)
        sum += std::pow(audio[static_cast<std::size_t>(i)], 2.0);
    return std::sqrt(sum / length);
}

/// The energy at one frequency in Hz, with a Hann window.
double energyAt(const std::vector<float>& audio, double frequency) {
    double real = 0.0;
    double imaginary = 0.0;
    const double size = static_cast<double>(audio.size());
    for (std::size_t i = 0; i < audio.size(); ++i) {
        const double position = static_cast<double>(i);
        const double sample = audio[i] * (0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * position / size));
        const double angle = 2.0 * std::numbers::pi * frequency * position / 48000.0;
        real += sample * std::cos(angle);
        imaginary += sample * std::sin(angle);
    }
    return real * real + imaginary * imaginary;
}

} // namespace

TEST_CASE("The first note of the synth in fx has the same attack as the note after a loop",
          "[csound][knob-pages]") {
    Part part = knobPageParts().at(2);
    REQUIRE(part.title == "Glide");
    part.notes = {{0.0, 0.5, 60, 0.8}, {2.0, 0.5, 60, 0.8}};
    const Stereo audio = renderWith(
        part, {{"Attack", 0.1}, {"Decay", 1.0}, {"Release", 0.01}, {"Echo", 0.0}, {"Room", 0.0}}, 72000);
    const double first = levelOf(audio.left, 0, 480); // 10 ms
    const double second = levelOf(audio.left, 48000, 480);
    CHECK(first > 0.7 * second);
    CHECK(first < 1.4 * second);
    CHECK(first < 0.7 * levelOf(audio.left, 1440, 480)); // the attack is audible
}

TEST_CASE("The recipe Bass keeps its pitch at all values of Wave and Detune", "[csound][knob-pages]") {
    Part part = knobPageParts().at(0);
    REQUIRE(part.title == "Bass 16");
    part.notes = {{0.0, 8.0, 45, 0.9}}; // 110 Hz
    const double wave = GENERATE(0.0, 0.5, 1.0);
    CAPTURE(wave);
    const Stereo audio = renderWith(part,
                                    {{"Wave", wave},
                                     {"Detune", 1.0},
                                     {"Sub", 0.0},
                                     {"Growl", 0.0},
                                     {"Sustain", 1.0},
                                     {"Chorus", 0.0},
                                     {"Echo", 0.0},
                                     {"Room", 0.0},
                                     {"Drive", 0.0}},
                                    4 * 48000);
    double below = 0.0;
    double above = 0.0;
    for (double distance = 0.5; distance < 6.0; distance += 0.25) {
        below += energyAt(audio.left, 110.0 - distance);
        above += energyAt(audio.left, 110.0 + distance);
    }
    CHECK(above < 1.3 * below);
    CHECK(below < 1.3 * above);
}

TEST_CASE("The pulse and Growl give no constant offset in the recipes", "[csound][knob-pages]") {
    Part part = knobPageParts().at(GENERATE(0U, 2U));
    INFO(part.title);
    part.notes = {{0.0, 4.0, 45, 0.9}};
    const bool isPulse = GENERATE(true, false); // false: Growl
    CAPTURE(isPulse);
    const Stereo audio = renderWith(part, {{"Wave", isPulse ? 1.0 : 0.0}, {"Growl", isPulse ? 0.0 : 1.0},
                                           {"Sub", 0.0}, {"Drive", 0.0}, {"Echo", 0.0}, {"Room", 0.0}},
                                    96000);
    double sum = 0.0;
    for (const float sample : audio.left)
        sum += sample;
    const double ratio = std::abs(sum / 96000.0) / levelOf(audio.left, 0, 96000);
    CAPTURE(ratio);
    CHECK(ratio < 0.05);
}

TEST_CASE("Each of 16 knobs has its own variables with the exact value", "[csound][knob-pages]") { // K2
    std::array<double, kKnobCount> knobs{};
    for (std::size_t i = 0; i < knobs.size(); ++i)
        knobs[i] = valueFor(i);
    for (std::size_t i = 0; i < knobs.size(); ++i) {
        const std::string number = std::to_string(i + 1);
        INFO("Knob " << number);
        const std::string live = "a(kK" + number + ")";
        const auto instrument =
            load(makeTestPart16("aL = iK" + number + "\naR = " + live, "aR = aR + " + live));
        REQUIRE(instrument);
        const auto expected = static_cast<float>(valueFor(i));
        Stereo audio = render(*instrument, {{0, 60, 0.8F, 0.05}}, 1024, {512}, knobs);
        CHECK(audio.left[1000] == expected);
        CHECK(audio.right[1000] == 2.0F * expected);

        // A step value for only this knob. The other knobs keep their normal values.
        instrument->reset();
        audio = render(*instrument, {{0, 60, 0.8F, 0.05}}, 1024, {512}, knobs, {{0, valueOf(i, 0.75)}});
        CHECK(audio.left[1000] == 0.75F);
        CHECK(audio.right[1000] == 1.5F);
        instrument->reset();
        const std::size_t other = (i + 8) % knobs.size();
        audio = render(*instrument, {{0, 60, 0.8F, 0.05}}, 1024, {512}, knobs, {{0, valueOf(other, 0.75)}});
        CHECK(audio.left[1000] == expected);
        CHECK(audio.right[1000] == 2.0F * expected);
    }
}

TEST_CASE("The length of a beat comes after the knobs in a sound with 4 and with 16 knobs",
          "[csound][knob-pages]") {
    const std::string voice = "aL = iBeat\naR = a(kBeat)";
    for (const Part& part : {makeTestPart(voice), makeTestPart16(voice)}) {
        const auto instrument = load(part);
        REQUIRE(instrument);
        const Stereo audio = render(*instrument, {{0, 60, 0.8F, 0.05}}, 1024, {512}, startValues(part));
        CHECK(audio.left[1000] == 0.5F);
        CHECK(audio.right[1000] == 0.5F);
    }
}

TEST_CASE("An old sound does not know the knobs 5 to 16", "[csound][knob-pages]") {
    const LoadResult result = backend().load(makeTestPart("aL = kK5\naR = aL"), 120.0, {});
    CHECK(result.instrument == nullptr);
    CHECK(result.error.find("kK5") != std::string::npos);
}

TEST_CASE("The parts with 16 knobs do not depend on the block size, and a reset is equal to a new load",
          "[csound][knob-pages]") { // H3
    const Part& part = knobPageParts().at(GENERATE(range(0U, 5U)));
    INFO(part.title);
    std::vector<StepValueEvent> values;
    for (int step = 0; step < 16; ++step) {
        StepValues next;
        next.mask = static_cast<std::uint16_t>(step % 5 == 4 ? 0 : 0x8421U << (step % 4));
        for (std::size_t i = 0; i < part.knobs.size(); ++i)
            if (next.has(i))
                next.value[i] = step % 2 == 0 ? part.knobs[i].min : part.knobs[i].max;
        values.push_back({step * 6000 + step * 7 % 32, next});
    }
    const auto knobs = startValues(part);
    const Stereo reference = render(*load(part), eventsOf(part), 96000, {512}, knobs, values);
    CHECK_FALSE(reference == render(*load(part), eventsOf(part), 96000, {512}, knobs));
    CHECK(reference == render(*load(part), eventsOf(part), 96000, {1, 7, 64, 513, 31, 33}, knobs, values));
    CHECK(resetEqualsLoad(part, 50003));
}
