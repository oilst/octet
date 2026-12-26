// The copy of the notes and the steps from one version to a different one, with a private header (F4).
#include "../../core/src/composition.h"
#include "SixteenKnobs.h"
#include "octet/core/Sequencer.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <vector>

using namespace octet;
using namespace octet::test;

namespace {

StepSettings makeSettings(int step, std::array<std::optional<double>, kKnobCount> values) {
    StepSettings settings;
    settings.step = step;
    settings.values = values;
    return settings;
}

/// 12 of 16 steps, with a hidden note, a mute, two shifts and saved notes of the model.
TrackVersion makeSource() {
    TrackVersion version;
    version.number = 2;
    Part& part = version.part;
    part.pitched = false;
    part.scale = {3, ScaleType::dorian};
    part.notes = {{0.0, 0.5, 48, 0.9}, {1.0 / 3.0, 0.25, 51, 0.7}, {3.5, 0.25, 53, 0.6}};
    part.bars = 1;
    part.steps = 12;
    part.mutedSteps = {2, 14};
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        part.knobs[i] = {"Knob " + std::to_string(i), 0.0, 10.0, 5.0, 5.0, "Hz", false};
    StepSettings all = makeSettings(0, {1.0, 2.0, 3.0, 4.0});
    all.shift = 0.25;
    all.retrig = {RetrigRate::r32, 2, -0.5};
    all.condition = {StepCondition::Kind::probability, 30, 1, 2, true};
    StepSettings hidden;
    hidden.step = 13;
    hidden.shift = -0.25;
    part.stepSettings = {all, makeSettings(4, {std::nullopt, 7.0, std::nullopt, std::nullopt}), hidden};
    version.modelNotes = NoteSet{{{0.0, 0.5, 48, 0.9}}, {1, ScaleType::major}, 1, 16};
    return version;
}

/// A different sound with the knobs of the source and its own notes.
TrackVersion makeTarget() {
    TrackVersion version;
    version.part.title = "Target";
    version.part.notes = {{1.0, 0.5, 60, 0.5}};
    version.part.knobs = makeSource().part.knobs;
    return version;
}

} // namespace

TEST_CASE("The copy of a composition is complete (F4)") {
    const TrackVersion source = makeSource();
    TrackVersion target = makeTarget();
    CHECK(copyComposition(target, source));
    CHECK(patternOf(target) == patternOf(source));
    CHECK(target.part.title == "Target");
    CHECK(target.number == 1);
    CHECK_FALSE(copyComposition(target, source)); // equal now
}

TEST_CASE("A step value stays only if its knob has the same meaning (F4)") {
    const TrackVersion source = makeSource();
    TrackVersion target = makeTarget();
    target.part.knobs[0].value = 9.0; // the position does not count
    const auto hasValues = [&](std::size_t knob) {
        copyComposition(target, source);
        REQUIRE_FALSE(target.part.stepSettings.empty());
        return target.part.stepSettings[0].values[knob].has_value();
    };
    CHECK(hasValues(0));
    CHECK(hasValues(1));
    SECTION("label") {
        target.part.knobs[1].label = "Other";
    }
    SECTION("unit") {
        target.part.knobs[1].unit = "s";
    }
    SECTION("minimum") {
        target.part.knobs[1].min = -1.0;
    }
    SECTION("maximum") {
        target.part.knobs[1].max = 11.0;
    }
    CHECK_FALSE(hasValues(1));
    CHECK(hasValues(0));
    CHECK(hasValues(2));
    REQUIRE(target.part.stepSettings.size() == 2); // step 4 had only a value of this knob
    CHECK(target.part.stepSettings[0].shift == 0.25);
    CHECK(target.part.stepSettings[0].retrig == source.part.stepSettings[0].retrig);
    CHECK(target.part.stepSettings[1].step == 13);
}

TEST_CASE("A sound with 16 knobs keeps the step values of each knob page (F4, F7)") {
    TrackVersion source = makeSource();
    source.part.knobs = makeSixteenKnobs();
    source.part.stepSettings.clear();
    for (std::size_t i = 0; i < source.part.knobs.size(); ++i)
        source.part.stepSettings.push_back(makeStepValue(static_cast<int>(i), i, source.part.knobs[i].max));
    TrackVersion target = makeTarget();
    target.part.knobs = makeSixteenKnobs();
    copyComposition(target, source);
    CHECK(target.part.stepSettings == source.part.stepSettings);
    target.part.knobs[12].label = "Tone";
    copyComposition(target, source);
    auto expected = source.part.stepSettings;
    expected.erase(expected.begin() + 12);
    CHECK(target.part.stepSettings == expected);
    std::swap(target.part.knobs[0], target.part.knobs[15]); // the place counts, not only the label
    copyComposition(target, source);
    CHECK(target.part.stepSettings.size() == 13);
}

TEST_CASE("Between 4 and 16 knobs, only the step values go away (F4, F7)") {
    const bool toPages = GENERATE(false, true);
    CAPTURE(toPages);
    KnobList pages = makeSixteenKnobs();
    std::copy_n(makeSource().part.knobs.begin(), 4, pages.begin()); // equal first places
    TrackVersion source = makeSource();
    TrackVersion target = makeTarget();
    (toPages ? target : source).part.knobs = pages;
    if (!toPages)
        source.part.stepSettings[0].values[9] = 0.5;
    CHECK(copyComposition(target, source));
    PatternData expected = patternOf(source);
    REQUIRE(expected.stepSettings.size() == 3);
    expected.stepSettings.erase(expected.stepSettings.begin() + 1); // it had only a value
    expected.stepSettings[0].values = {};
    CHECK(patternOf(target) == expected);
    CHECK_FALSE(copyComposition(target, source));
}

TEST_CASE("The copy tells only a change of the composition (F4)") {
    TrackVersion source = makeSource();
    TrackVersion target = makeTarget();
    copyComposition(target, source);
    source.part.stepSettings[0].values[0] = 8.0;
    source.part.stepSettings.erase(source.part.stepSettings.begin() + 1); // only a step value
    CHECK_FALSE(copyComposition(target, source));
    CHECK(target.part.stepSettings == source.part.stepSettings); // but the values are there
    source.modelNotes.reset();
    CHECK_FALSE(copyComposition(target, source));
    CHECK_FALSE(target.modelNotes);

    SECTION("note") {
        source.part.notes[0].velocity = 0.8;
    }
    SECTION("mute") {
        source.part.mutedSteps.clear();
    }
    SECTION("length") {
        source.part.steps = 13;
    }
    SECTION("shift") {
        source.part.stepSettings[0].shift = 0.0;
    }
    SECTION("scale") {
        source.part.scale.root = 4;
    }
    SECTION("pitched") {
        source.part.pitched = true;
    }
    CHECK(copyComposition(target, source));
    CHECK(patternOf(target) == patternOf(source));
}

TEST_CASE("Repeated notes are the same notes (F4)") {
    const std::vector<Note> notes{{0.0, 4.0, 48, 0.7}, {0.0, 4.0, 55, 0.6}, {1.0 / 3.0, 0.5, 51, 0.8}};
    CHECK(hasSameNotes(notes, notes));
    CHECK(hasSameNotes({}, {}));
    CHECK(hasSameNotes(notes, {notes[2], notes[1], notes[0]}));
    // The rounding changes the order of the starts in a chord.
    CHECK(hasSameNotes(notes, {{0.01, 3.99, 48, 0.71}, {0.0, 4.0, 55, 0.6}, {0.33, 0.5, 51, 0.8}}));

    const auto differs = [&](std::size_t index, auto change) {
        std::vector<Note> other = notes;
        change(other[index]);
        return !hasSameNotes(notes, other);
    };
    CHECK(differs(0, [](Note& note) { note.start = 0.02; }));
    CHECK(differs(1, [](Note& note) { note.duration = 3.9; }));
    CHECK(differs(1, [](Note& note) { note.velocity = 0.62; }));
    CHECK(differs(2, [](Note& note) { note.pitch = 52; }));
    CHECK_FALSE(hasSameNotes(notes, {notes[0], notes[1]}));
    CHECK_FALSE(hasSameNotes({}, notes));
}

TEST_CASE("The test pattern has one bar that plays all its notes (F4)") {
    const Scale scale{9, ScaleType::dorian};
    for (const bool pitched : {true, false}) {
        const PatternData pattern = makeTestPattern(pitched, scale);
        TrackVersion version = makeSource();
        setPattern(version, pattern);
        CHECK(version.part.pitched == pitched);
        CHECK(version.part.bars == 1);
        CHECK(version.part.steps == 16);
        CHECK(version.part.mutedSteps.empty());
        CHECK(version.part.stepSettings.empty());
        CHECK_FALSE(version.modelNotes);
        CHECK(countNotes(version.part) == static_cast<int>(pattern.notes.size()));
        CHECK(makeNoteCycle(version.part, scale, 1).notes == pattern.notes); // the scale changes nothing
    }
    const PatternData pitched = makeTestPattern(true, scale);
    REQUIRE(pitched.notes.size() == 4);
    CHECK(pitched.notes[0] == Note{0.0, 0.9, 57, 0.9});
    CHECK(pitched.notes[2] == Note{2.0, 0.9, 69, 0.9});
    CHECK(makeTestPattern(false, scale).notes.size() == 12);
}
