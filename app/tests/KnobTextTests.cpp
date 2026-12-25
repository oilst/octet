#include "plugin/KnobText.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using octet::Knob;
using octet::parseKnobPosition;

namespace {

Knob makeKnob(double min, double max, const char* unit) {
    Knob knob;
    knob.min = min;
    knob.max = max;
    knob.unit = unit;
    return knob;
}

double typed(const Knob& knob, const char* text) {
    const auto position = parseKnobPosition(knob, text);
    REQUIRE(position.has_value());
    return knob.fromNormalised(*position);
}

} // namespace

TEST_CASE("Typed frequencies accept Hz and kHz") {
    const auto cutoff = makeKnob(150.0, 3000.0, "Hz");
    CHECK(typed(cutoff, "520") == Approx(520.0));
    CHECK(typed(cutoff, "1.2 kHz") == Approx(1200.0));
    CHECK(typed(cutoff, "1,2k") == Approx(1200.0));
    CHECK(typed(cutoff, "1.5") == Approx(1500.0));
    CHECK(typed(cutoff, "160 Hz") == Approx(160.0));
}

TEST_CASE("Typed times accept s and ms") {
    const auto decay = makeKnob(0.05, 0.5, "s");
    CHECK(typed(decay, "160 ms") == Approx(0.16));
    CHECK(typed(decay, "160") == Approx(0.16));
    CHECK(typed(decay, "0.2") == Approx(0.2));
    CHECK(typed(decay, "0.2 s") == Approx(0.2));
}

TEST_CASE("Typed percentages use the scale that the knob shows") {
    CHECK(typed(makeKnob(0.0, 0.9, "%"), "45") == Approx(0.45));
    CHECK(typed(makeKnob(0.0, 0.9, "%"), "45 %") == Approx(0.45));
    CHECK(typed(makeKnob(0.0, 100.0, "%"), "45 %") == Approx(45.0));
}

TEST_CASE("Typed values stay in the range of the knob") {
    const auto knob = makeKnob(-2.0, 2.0, "");
    CHECK(typed(knob, "-1.5") == Approx(-1.5));
    CHECK(typed(knob, "99") == Approx(2.0));
    CHECK(typed(knob, "-99") == Approx(-2.0));
}

TEST_CASE("Text without a number is refused") {
    const auto knob = makeKnob(0.0, 1.0, "");
    CHECK_FALSE(parseKnobPosition(knob, "").has_value());
    CHECK_FALSE(parseKnobPosition(knob, "loud").has_value());
    CHECK_FALSE(parseKnobPosition(knob, "-").has_value());
}

TEST_CASE("The shown text can be typed again") {
    const auto cutoff = makeKnob(20.0, 18000.0, "Hz");
    const auto text = octet::knobTextAt(cutoff, 0.7);
    CHECK(typed(cutoff, text.c_str()) == Approx(cutoff.fromNormalised(0.7)).epsilon(0.05));
}
