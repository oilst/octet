// The edits of the step sequencer (F6), without a controller.
#include "octet/core/PatternEdit.h"
#include "octet/core/Sequencer.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace octet;

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
const Scale kCMinor{0, ScaleType::minor};

Note note(double start, int pitch = 60, double duration = 0.25, double velocity = 0.8) {
    return {start, duration, pitch, velocity};
}

PatternData makeData(int bars, std::vector<Note> notes) {
    PatternData data;
    data.bars = bars;
    data.steps = bars * kStepsPerBar;
    data.notes = std::move(notes);
    return data;
}

StepSettings shiftOf(int step, double shift) {
    StepSettings settings;
    settings.step = step;
    settings.shift = shift;
    return settings;
}

std::vector<int> pitchesIn(const PatternData& data, const Scale& sessionScale) {
    std::vector<int> pitches;
    for (const Note& n : data.notes)
        pitches.push_back(data.pitched ? remapNote(n.pitch, data.scale, sessionScale) : n.pitch);
    return pitches;
}

/// All notes are in the first bar.
std::vector<Note> manyNotes(int count) {
    std::vector<Note> notes;
    for (int i = 0; i < count; ++i)
        notes.push_back(note((i % 16) * 0.25, i % 128));
    std::stable_sort(notes.begin(), notes.end(),
                     [](const Note& a, const Note& b) { return a.start < b.start; });
    return notes;
}

} // namespace

TEST_CASE("The pattern of a version goes out and back without a loss") {
    TrackVersion version;
    version.part.title = "Lead";
    version.part.pitched = false;
    version.part.notes = {note(0.5)};
    version.part.bars = 2;
    version.part.steps = 20;
    version.part.scale = {3, ScaleType::blues};
    version.part.mutedSteps = {2};
    version.part.stepSettings = {shiftOf(1, 0.25)};
    version.modelNotes = NoteSet{{note(1.0)}, kCMinor, 1, 7};
    const TrackVersion before = version;
    const PatternData data = patternOf(version);
    version.part.notes.clear();
    version.part.pitched = true;
    version.part.bars = version.part.steps = 1;
    version.part.scale = {};
    version.part.mutedSteps.clear();
    version.part.stepSettings.clear();
    version.modelNotes.reset();
    setPattern(version, data);
    CHECK(version == before);
    CHECK(patternOf(version) == data);
}

// --- notes ---

TEST_CASE("A new note starts at its step and has one step and 80 percent") {
    PatternData data = makeData(1, {note(0.0), note(1.0)});
    data.mutedSteps = {2};
    CHECK(addNote(data, 2, 67, kCMinor).changed);
    CHECK(data.notes == std::vector<Note>{note(0.0), note(0.5, 67), note(1.0)});
    CHECK(data.mutedSteps == std::vector<int>{2});
    CHECK(addNote(data, 4, 200, kCMinor).changed);
    CHECK(data.notes.back() == note(1.0, 127)); // after the note that is already there
    const PatternData before = data;
    CHECK_FALSE(addNote(data, -1, 60, kCMinor).changed);
    CHECK_FALSE(addNote(data, 16, 60, kCMinor).changed);
    CHECK(data == before);
}

TEST_CASE("Note 401 does not get into the track, also if the notes are hidden") {
    PatternData data = makeData(1, manyNotes(399));
    data.steps = 1;
    CHECK(addNote(data, 0, 60, kCMinor).changed);
    REQUIRE(data.notes.size() == 400);
    const PatternData before = data;
    const PatternResult result = addNote(data, 0, 60, kCMinor);
    CHECK_FALSE(result.changed);
    CHECK(result.problem == "A track can have 400 notes at most. Remove a note, then add the new one.");
    CHECK(data == before);
}

TEST_CASE("A changed note keeps its start and its place") {
    PatternData data = makeData(1, {note(0.1), note(0.1, 62), note(2.0)});
    Note dragged = note(0.1);
    CHECK(changeNote(data, dragged, {3.0, 0.5, 65, 0.4}, kCMinor).changed);
    CHECK(dragged == Note{0.1, 0.5, 65, 0.4});
    CHECK(data.notes == std::vector<Note>{dragged, note(0.1, 62), note(2.0)});
    CHECK(changeNote(data, dragged, {0.1, 99.0, -3, 7.0}, kCMinor).changed); // the drag continues
    CHECK(dragged == Note{0.1, kMaxNoteBeats, 0, 1.0});
    CHECK(changeNote(data, dragged, {0.1, 0.0, 65, 0.0}, kCMinor).changed);
    CHECK(dragged == Note{0.1, kMinNoteBeats, 65, kMinVelocity});

    const PatternData before = data;
    CHECK_FALSE(changeNote(data, dragged, dragged, kCMinor).changed);
    CHECK_FALSE(changeNote(data, dragged, {0.1, kNan, 65, 0.5}, kCMinor).changed);
    CHECK_FALSE(changeNote(data, dragged, {0.1, 0.5, 65, kNan}, kCMinor).changed);
    Note old = note(0.1); // this value does not exist any more
    CHECK_FALSE(changeNote(data, old, note(0.1, 70), kCMinor).changed);
    CHECK(old == note(0.1));
    CHECK(data == before);
}

TEST_CASE("Two equal pitches in one step are two notes") {
    PatternData data = makeData(1, {note(0.25), note(0.25), note(0.3), note(0.3, 62), note(0.5)});
    PatternData one = data;
    Note first = note(0.25);
    CHECK(changeNote(one, first, note(0.25, 60, 0.5), kCMinor).changed);
    CHECK(one.notes ==
          std::vector<Note>{note(0.25, 60, 0.5), note(0.25), note(0.3), note(0.3, 62), note(0.5)});
    CHECK(removeNote(one, note(0.25), kCMinor).changed);
    CHECK_FALSE(removeNote(one, note(0.25), kCMinor).changed);
    CHECK(one.notes.size() == 4);

    CHECK(removeNotes(data, 1, 60, kCMinor).changed); // a click on the key
    CHECK(data.notes == std::vector<Note>{note(0.3, 62), note(0.5)});
    CHECK_FALSE(removeNotes(data, 1, 60, kCMinor).changed);
}

TEST_CASE("Delete removes the notes of a step and nothing more") {
    PatternData data = makeData(1, {note(0.0), note(0.2499999), note(0.3), note(0.49)});
    data.mutedSteps = {1};
    data.stepSettings = {shiftOf(1, 0.1)};
    CHECK(removeNotes(data, 1).changed);
    CHECK(data.notes == std::vector<Note>{note(0.0)});
    CHECK(data.mutedSteps == std::vector<int>{1});
    CHECK(data.stepSettings.size() == 1);
    CHECK_FALSE(removeNotes(data, 1).changed);
    CHECK_FALSE(removeNotes(data, -1).changed);
}

TEST_CASE("A new pitch in a different scale does not move the other sounding pitches") { // T5
    std::vector<Note> all;
    for (int pitch = 36; pitch < 84; ++pitch) // also the notes that are not in the scale
        all.push_back(note((pitch - 36) * 0.0625, pitch));
    for (const Scale scale : {Scale{7, ScaleType::dorian}, Scale{9, ScaleType::minorPentatonic}}) {
        CAPTURE(displayName(scale));
        PatternData data = makeData(1, all);
        data.scale = kCMinor;
        auto expected = pitchesIn(data, scale);
        REQUIRE(expected != pitchesIn(data, kCMinor));

        PatternData added = data;
        CHECK(addNote(added, 15, 61, scale).changed);
        CHECK(added.scale == scale);
        auto withNew = expected;
        withNew.push_back(61); // the pitch that the user hears, also if it is not in the scale
        CHECK(pitchesIn(added, scale) == withNew);

        Note changed = data.notes[5];
        changed.pitch = expected[5];
        Note louder = changed;
        louder.velocity = 0.5;
        CHECK(changeNote(data, changed, louder, scale).changed);
        CHECK(data.scale == kCMinor); // only a change of a pitch needs the new scale
        CHECK(pitchesIn(data, scale) == expected);
        CHECK(changeNote(data, changed, {changed.start, 0.25, 61, 0.5}, scale).changed);
        expected[5] = 61;
        CHECK(data.scale == scale);
        CHECK(pitchesIn(data, scale) == expected);
        CHECK(removeNote(data, changed, scale).changed);
    }
}

TEST_CASE("A new drum does not move the other drums") { // T5
    PatternData data = makeData(1, {note(0.0, 36), note(1.0, 38)});
    data.pitched = false;
    data.scale = kCMinor;
    CHECK(addNote(data, 1, 39, {5, ScaleType::major}).changed);
    CHECK(data.notes == std::vector<Note>{note(0.0, 36), note(0.25, 39), note(1.0, 38)});
    CHECK(data.scale == kCMinor);
    CHECK(removeNotes(data, 0, 36, {5, ScaleType::major}).changed);
}

TEST_CASE("Reset notes brings back the notes with their scale and their length") {
    PatternData data = makeData(3, {note(5.0)});
    data.scale = {4, ScaleType::major};
    data.mutedSteps = {3};
    data.stepSettings = {shiftOf(20, 0.5)};
    CHECK_FALSE(resetNotes(data).changed);
    data.modelNotes = NoteSet{{note(0.0), note(3.5)}, kCMinor, 1, 12};
    CHECK(resetNotes(data).changed);
    CHECK(data.notes == std::vector<Note>{note(0.0), note(3.5)});
    CHECK(data.scale == kCMinor);
    CHECK(data.bars == 1);
    CHECK(data.steps == 12);
    CHECK(data.mutedSteps == std::vector<int>{3});
    CHECK(data.stepSettings.size() == 1);
    CHECK_FALSE(data.modelNotes);
}

TEST_CASE("The pitch for a new note comes from the nearest step before it") {
    PatternData data = makeData(2, {note(1.0, 67), note(1.1, 60), note(2.0, 64), note(5.0, 72)});
    data.scale = kCMinor;
    CHECK(proposePitch(data, 5, kCMinor, 4) == 60);
    CHECK(proposePitch(data, 8, kCMinor, 4) == 60); // the notes of the step itself come last
    CHECK(proposePitch(data, 9, kCMinor, 4) == 64);
    CHECK(proposePitch(data, 2, kCMinor, 4) == 72);  // across the start
    CHECK(proposePitch(data, 2, kCMinor, 1) == 64);  // the last step that plays
    CHECK(proposePitch(data, 25, kCMinor, 4) == 72);
    CHECK(proposePitch(data, 5, {2, ScaleType::minor}, 4) == 62); // the pitch that the user hears
    data.steps = 6;
    CHECK(proposePitch(data, 2, kCMinor, 4) == 60);
    CHECK(proposePitch(data, 12, kCMinor, 4) == 64); // the step is after the end

    PatternData empty = makeData(1, {});
    CHECK(proposePitch(empty, 3, {9, ScaleType::minor}, 4) == 57);
    empty.pitched = false;
    CHECK(proposePitch(empty, 3, {9, ScaleType::minor}, 4) == 36);
}

// --- steps ---

TEST_CASE("A step gets a mute and loses it") { // T8
    PatternData data = makeData(1, {});
    for (const int step : {5, 0, 15})
        CHECK(setStepMuted(data, step, true).changed);
    CHECK(data.mutedSteps == std::vector<int>{0, 5, 15});
    CHECK(isMuted(data, 5));
    CHECK_FALSE(setStepMuted(data, 5, true).changed);
    CHECK(setStepMuted(data, 5, false).changed);
    CHECK_FALSE(isMuted(data, 5));
    CHECK_FALSE(setStepMuted(data, 5, false).changed);
    CHECK_FALSE(setStepMuted(data, 16, true).changed);
    CHECK_FALSE(setStepMuted(data, -1, true).changed);
    CHECK(data.mutedSteps == std::vector<int>{0, 15});
}

TEST_CASE("A step with only a mute is empty") {
    PatternData data = makeData(2, {note(0.3), note(7.99999999)});
    data.mutedSteps = {2};
    data.stepSettings = {shiftOf(3, 0.25)};
    CHECK_FALSE(isStepEmpty(data, 1)); // the note is late in its step
    CHECK(isStepEmpty(data, 0));
    CHECK(isStepEmpty(data, 2));
    CHECK_FALSE(isStepEmpty(data, 3));
    CHECK_FALSE(isStepEmpty(data, 31)); // stepOf() keeps the note in the last step
}

TEST_CASE("Two steps exchange their notes, their mute and their settings") {
    PatternData data = makeData(2, {note(0.0, 1), note(0.25, 2), note(0.375, 3), note(4.5, 4), note(5.0, 5)});
    data.mutedSteps = {1, 3};
    data.stepSettings = {shiftOf(1, 0.1), shiftOf(2, 0.2), shiftOf(18, 0.3)};
    CHECK(exchangeSteps(data, 1, 18).changed);
    CHECK(data.notes ==
          std::vector<Note>{note(0.0, 1), note(0.25, 4), note(4.5, 2), note(4.625, 3), note(5.0, 5)});
    CHECK(data.mutedSteps == std::vector<int>{3, 18});
    CHECK(data.stepSettings == std::vector<StepSettings>{shiftOf(1, 0.3), shiftOf(2, 0.2), shiftOf(18, 0.1)});

    CHECK(exchangeSteps(data, 18, 7).changed); // an empty step: the content moves
    CHECK(data.mutedSteps == std::vector<int>{3, 7});
    CHECK(data.stepSettings.back() == shiftOf(7, 0.1));
    const PatternData before = data;
    CHECK_FALSE(exchangeSteps(data, 7, 7).changed);
    CHECK_FALSE(exchangeSteps(data, 10, 11).changed);
    CHECK_FALSE(exchangeSteps(data, 7, 32).changed);
    CHECK_FALSE(exchangeSteps(data, -1, 7).changed);
    CHECK(data == before);
}

TEST_CASE("A note at the edge of its step gets into the correct step") {
    PatternData data = makeData(1, {note(0.2499999, 1), note(3.9999999, 2)});
    CHECK(exchangeSteps(data, 1, 0).changed); // the start would be below 0
    CHECK(data.notes[0] == note(0.0, 1));
    CHECK(exchangeSteps(data, 15, 4).changed); // the start would be in step 5
    CHECK(stepOf(data.bars, data.notes[1]) == 4);
    CHECK(data.notes[1].start > 1.2499);
}

TEST_CASE("The settings of a step have limits and go away with their last value") {
    PatternData data = makeData(1, {});
    CHECK(setShift(data, 4, -3.0).changed);
    CHECK(setShift(data, 2, 0.25).changed);
    CHECK(data.stepSettings == std::vector<StepSettings>{shiftOf(2, 0.25), shiftOf(4, -0.5)});
    CHECK_FALSE(setShift(data, 2, 0.25).changed);
    CHECK_FALSE(setShift(data, 2, kNan).changed);
    CHECK_FALSE(setShift(data, 16, 0.25).changed);
    CHECK_FALSE(setShift(data, 7, 0.0).changed);

    CHECK(setRetrig(data, 2, Retrig{RetrigRate::r8t, 99, -4.0}).changed);
    CHECK(data.stepSettings[0].retrig == Retrig{RetrigRate::r8t, 64, -1.0});
    CHECK_FALSE(setRetrig(data, 2, Retrig{RetrigRate::r8t, 1, kNan}).changed);
    CHECK_FALSE(setRetrig(data, 16, Retrig{}).changed);
    CHECK(setRetrig(data, 2, std::nullopt).changed);
    CHECK(data.stepSettings[0] == shiftOf(2, 0.25));

    using Kind = StepCondition::Kind;
    CHECK(setCondition(data, 2, StepCondition{Kind::ratio, 7, 9, 12, true}).changed);
    CHECK(data.stepSettings[0].condition == StepCondition{Kind::ratio, 50, 8, 8, true});
    CHECK(setCondition(data, 2, StepCondition{Kind::ratio, 50, 0, 1, false}).changed);
    CHECK(data.stepSettings[0].condition == StepCondition{Kind::ratio, 50, 1, 2, false});
    CHECK(setCondition(data, 2, StepCondition{Kind::probability, 100, 3, 4, false}).changed);
    CHECK(data.stepSettings[0].condition == StepCondition{Kind::probability, 99, 1, 2, false});
    CHECK(setCondition(data, 2, StepCondition{Kind::first, 10, 3, 4, true}).changed);
    CHECK(data.stepSettings[0].condition == StepCondition{Kind::first, 50, 1, 2, true});
    CHECK(setCondition(data, 2, std::nullopt).changed);

    CHECK(setStepValue(data, 2, 3, 440.0).changed);
    CHECK(setStepValue(data, 2, 0, 1.5).changed);
    CHECK_FALSE(setStepValue(data, 2, 0, kNan).changed);
    CHECK_FALSE(setStepValue(data, 2, kKnobCount, 1.0).changed);
    CHECK_FALSE(setStepValue(data, 2, -1, 1.0).changed);
    CHECK(setStepValue(data, 2, 0, std::nullopt).changed);
    CHECK(data.stepSettings[0].values ==
          std::array<std::optional<double>, kKnobCount>{std::nullopt, std::nullopt, std::nullopt, 440.0});
    CHECK(clearStepValues(data, 2).changed);
    CHECK_FALSE(clearStepValues(data, 2).changed);
    CHECK(setShift(data, 2, 0.0).changed);
    CHECK(data.stepSettings == std::vector<StepSettings>{shiftOf(4, -0.5)});
}

TEST_CASE("A retrig cannot make too many events") {
    const std::string problem = "This retrig gives too many notes. Use a slower rate or a shorter length.";
    PatternData data = makeData(1, std::vector<Note>(10, note(0.0)));
    const Retrig longest{RetrigRate::r64t, 64, 0.0}; // 384 hits for each note
    CHECK(setRetrig(data, 0, longest).changed);
    CHECK(countEvents(data) == 3840);
    PatternData before = data;
    PatternResult result = addNote(data, 0, 60, kCMinor);
    CHECK_FALSE(result.changed);
    CHECK(result.problem == problem);
    CHECK(data == before);
    for (int step = 1; step < 16; ++step) // 256 events fit
        REQUIRE(addNote(data, step, 60, kCMinor).changed);
    before = data;
    result = setRetrig(data, 1, longest);
    CHECK_FALSE(result.changed);
    CHECK(result.problem == problem);
    CHECK(data == before);

    // Neither the end of the track, nor a mute, nor a different place changes the number.
    CHECK(countEvents(data) == 3855);
    CHECK(setStepMuted(data, 0, true).changed);
    CHECK(exchangeSteps(data, 0, 9).changed);
    CHECK(setSteps(data, 2, 4).changed);
    CHECK(countEvents(data) == 3855);

    // A file can have more. The user can then make them fewer.
    data.notes.insert(data.notes.end(), 10, note(2.25));
    REQUIRE(countEvents(data) > kMaxPatternEvents);
    CHECK(setRetrig(data, 9, Retrig{RetrigRate::r64t, 60, 0.0}).changed);
    CHECK(countEvents(data) > kMaxPatternEvents);
    CHECK_FALSE(setRetrig(data, 9, longest).changed);
    CHECK(setRetrig(data, 9, std::nullopt).changed);
}

TEST_CASE("The number of hits is exact for each rate") {
    const std::array<int, 8> hitsInOneStep{1, 1, 1, 2, 2, 3, 4, 6};
    const std::array<int, 8> hitsInFourSteps{2, 3, 4, 6, 8, 12, 16, 24};
    const std::array<int, 8> hitsInAllSteps{32, 48, 64, 96, 128, 192, 256, 384};
    for (std::size_t i = 0; i < kRetrigRates.size(); ++i) {
        CAPTURE(name(kRetrigRates[i]));
        CHECK(countHits({kRetrigRates[i], 1, 0.0}) == hitsInOneStep[i]);
        CHECK(countHits({kRetrigRates[i], 4, 0.0}) == hitsInFourSteps[i]);
        CHECK(countHits({kRetrigRates[i], 64, 0.0}) == hitsInAllSteps[i]);
    }
}

// --- copy and paste of a step ---

namespace {

std::vector<Knob> makeKnobs() {
    std::vector<Knob> knobs;
    for (int i = 0; i < kKnobCount; ++i) {
        Knob knob;
        knob.label = "Knob " + std::to_string(i);
        knob.unit = "Hz";
        knob.min = 10.0;
        knob.max = 1000.0 + i;
        knobs.push_back(knob);
    }
    return knobs;
}

/// A step with all settings and a value for each knob.
StepSettings fullSettings(int step) {
    StepSettings settings = shiftOf(step, -0.25);
    settings.retrig = Retrig{RetrigRate::r16t, 3, 0.5};
    settings.condition = StepCondition{StepCondition::Kind::ratio, 50, 2, 5, true};
    for (std::size_t i = 0; i < settings.values.size(); ++i)
        settings.values[i] = 100.0 + static_cast<double>(i);
    return settings;
}

StepCopy copyOf(const PatternData& data, int step) {
    const auto copy = copyStep(data, step, makeKnobs());
    REQUIRE(copy);
    return *copy;
}

} // namespace

TEST_CASE("A pasted step has the complete content of the copied step") { // F6
    PatternData data = makeData(2, {note(0.3, 60, 0.7, 0.4), note(0.3, 63), note(5.0, 70), note(6.0, 72)});
    data.mutedSteps = {1};
    data.stepSettings = {fullSettings(1), shiftOf(20, 0.5)};
    const PatternData before = data;
    const StepCopy copy = copyOf(data, 1);
    // A later change of the source does not change the copy.
    removeNotes(data, 1);
    setStepMuted(data, 1, false);
    setShift(data, 1, 0.0);
    data = before;

    const PasteResult result = pasteStep(data, 20, copy, makeKnobs(), kCMinor);
    CHECK(result.isPasted);
    CHECK(result.edit.changed);
    CHECK(result.edit.problem.empty());
    // The note keeps its small distance from the start of the step.
    REQUIRE(data.notes.size() == 5);
    CHECK(data.notes[2].start == 5.0 + (0.3 - 0.25));
    CHECK(data.notes[2].duration == 0.7);
    CHECK(data.notes[2].velocity == 0.4);
    CHECK(pitchesIn(data, kCMinor) == std::vector<int>{60, 63, 60, 63, 72});
    CHECK(data.mutedSteps == std::vector<int>{1, 20});
    CHECK(data.stepSettings == std::vector<StepSettings>{fullSettings(1), fullSettings(20)});
    CHECK(data.steps == before.steps);
    CHECK_FALSE(data.modelNotes); // editPattern() makes them
}

TEST_CASE("A copy of an empty step makes the target empty") { // F6
    PatternData data = makeData(1, {note(0.0), note(1.0), note(1.0, 63)});
    data.mutedSteps = {4};
    data.stepSettings = {fullSettings(4)};
    CHECK(pasteStep(data, 4, copyOf(data, 9), makeKnobs(), kCMinor).edit.changed);
    CHECK(data == makeData(1, {note(0.0)}));
    data.mutedSteps = {9}; // a mute without content is also a part of the copy
    CHECK(pasteStep(data, 0, copyOf(data, 9), makeKnobs(), kCMinor).edit.changed);
    CHECK(data.notes.empty());
    CHECK(data.mutedSteps == std::vector<int>{0, 9});
}

TEST_CASE("A paste of equal content changes nothing") { // F6
    const Scale session{2, ScaleType::minorPentatonic};
    PatternData data = makeData(1, {note(0.85, 60), note(0.85, 63), note(0.9, 67), note(2.0, 65)});
    data.mutedSteps = {3};
    data.stepSettings = {fullSettings(3)};
    PatternData before = data;
    SECTION("on the same step, also if the part has a different scale") {
        const PasteResult result = pasteStep(data, 3, copyOf(data, 3), makeKnobs(), session);
        CHECK(result.isPasted);
        CHECK_FALSE(result.edit.changed);
    }
    SECTION("a second time on a different step") {
        const StepCopy copy = copyOf(data, 3);
        REQUIRE(pasteStep(data, 7, copy, makeKnobs(), kCMinor).edit.changed);
        before = data;
        CHECK_FALSE(pasteStep(data, 7, copy, makeKnobs(), kCMinor).edit.changed);
    }
    SECTION("with a different order of the chord") {
        StepCopy copy = copyOf(data, 3);
        std::swap(copy.notes[0], copy.notes[1]);
        CHECK_FALSE(pasteStep(data, 3, copy, makeKnobs(), kCMinor).edit.changed);
    }
    CHECK(data == before);
}

TEST_CASE("A pasted note keeps its sounding pitch in a part with a different scale") { // F6, T5
    PatternData source = makeData(1, {note(0.0, 61), note(0.0, 65)});
    source.scale = {1, ScaleType::major};
    PatternData target = makeData(1, {note(1.0, 63), note(2.0, 62), note(3.0, 70)});
    target.scale = {7, ScaleType::minorPentatonic};
    const Scale session{4, ScaleType::dorian};
    const auto copied = pitchesIn(source, session);
    auto expected = pitchesIn(target, session);
    expected.erase(expected.begin());
    expected.insert(expected.begin(), copied.begin(), copied.end());
    CHECK(pasteStep(target, 4, copyOf(source, 0), makeKnobs(), session).edit.changed);
    CHECK(pitchesIn(target, session) == expected);
    CHECK(target.scale == session);
}

TEST_CASE("A copy moves with the scale of the session") { // F6, T5
    PatternData data = makeData(1, {note(0.0, 63)});
    const StepCopy copy = copyOf(data, 0);
    const Scale later{2, ScaleType::major};
    CHECK(pasteStep(data, 5, copy, makeKnobs(), later).edit.changed);
    const int moved = remapNote(63, kCMinor, later);
    REQUIRE(moved != 63);
    CHECK(pitchesIn(data, later) == std::vector<int>{moved, moved}); // as the note of the source
    PatternData drums = makeData(1, {note(0.0, 42)});
    drums.pitched = false;
    CHECK(pasteStep(drums, 5, copyOf(drums, 0), makeKnobs(), later).edit.changed);
    CHECK(pitchesIn(drums, later) == std::vector<int>{42, 42}); // drums never move
}

TEST_CASE("A copy does not depend on the scale of the session at its time") { // F6, T5
    // In a scale of 5 notes, two notes can have the same sound. The copy must not lose their difference.
    PatternData data = makeData(1, {note(0.0, 62), note(0.0, 63), note(0.0, 68)});
    const StepCopy copy = copyOf(data, 0);
    CHECK(copy.scale == data.scale);
    for (const Scale session : {Scale{0, ScaleType::minorPentatonic}, kCMinor, Scale{2, ScaleType::major}}) {
        PatternData pasted = data;
        CHECK_FALSE(pasteStep(pasted, 0, copy, makeKnobs(), session).edit.changed); // its own source
        CHECK(pasteStep(pasted, 4, copy, makeKnobs(), session).edit.changed);
        auto expected = pitchesIn(data, session);
        expected.insert(expected.end(), expected.begin(), expected.end());
        CHECK(pitchesIn(pasted, session) == expected);
    }
    CHECK(pitchesIn(data, kCMinor) == std::vector<int>{62, 63, 68});
}

TEST_CASE("Notes do not go between a part with pitches and a part without pitches") { // F6
    PatternData pitched = makeData(1, {note(0.0, 60)});
    pitched.stepSettings = {fullSettings(3)};
    PatternData drums = makeData(1, {note(0.0, 36), note(1.0, 38)});
    drums.pitched = false;
    for (auto [source, target] : {std::pair(pitched, drums), std::pair(drums, pitched)}) {
        const PatternData before = target;
        const PasteResult result = pasteStep(target, 4, copyOf(source, 0), makeKnobs(), kCMinor);
        CHECK_FALSE(result.isPasted);
        CHECK_FALSE(result.edit.changed);
        CHECK(result.edit.problem ==
              "This step does not fit here. One track plays pitches, and the other one plays drums.");
        CHECK(target == before);
    }
    // A step without notes has no such limit.
    CHECK(pasteStep(drums, 4, copyOf(pitched, 3), makeKnobs(), kCMinor).edit.changed);
    CHECK(drums.notes == std::vector<Note>{note(0.0, 36)});
    CHECK(drums.stepSettings == std::vector<StepSettings>{fullSettings(4)});
}

TEST_CASE("A step value goes with the copy only if its knob has the same meaning") { // F6
    PatternData data = makeData(1, {note(0.0)});
    data.stepSettings = {fullSettings(0)};
    const StepCopy copy = copyOf(data, 0);
    auto knobs = makeKnobs();
    StepSettings expected = fullSettings(4);
    std::string problem;
    SECTION("the values and the lock of the knob are not important") {
        knobs[0].value = knobs[0].def = 77.0;
        knobs[0].locked = true;
    }
    SECTION("one knob is different") {
        problem = "The step is pasted, but some knob values are missing, because this track has different "
                  "knobs.";
        expected.values[1].reset();
        SECTION("the label") { knobs[1].label = "Other"; }
        SECTION("the unit") { knobs[1].unit = "s"; }
        SECTION("the smallest value") { knobs[1].min = 11.0; }
        SECTION("the largest value") { knobs[1].max = 1.0e4; }
    }
    SECTION("no knob fits") {
        problem = "The step is pasted without its knob values, because this track has different knobs.";
        expected.values = {};
        SECTION("because all are different") {
            for (Knob& knob : knobs)
                knob.label += " B";
        }
        SECTION("because the target has fewer knobs") { knobs.pop_back(); }
        SECTION("because the target has more knobs") { knobs.push_back(knobs.back()); }
        SECTION("because the target has no knobs") { knobs.clear(); }
    }
    const PasteResult result = pasteStep(data, 4, copy, knobs, kCMinor);
    CHECK(result.isPasted);
    CHECK(result.edit.changed);
    CHECK(result.edit.problem == problem);
    CHECK(data.stepSettings == std::vector<StepSettings>{fullSettings(0), expected});
}

TEST_CASE("A step value does not go between a track with 4 knobs and a track with 16 knobs") { // F6, F7
    KnobList few, many(kKnobCount); // each knob has the same meaning
    PatternData data = makeData(1, {note(0.0)});
    data.stepSettings = {fullSettings(0)};
    StepSettings expected = fullSettings(4);
    expected.values = {};
    for (const auto& [from, to] : {std::pair(few, many), std::pair(many, few)}) {
        PatternData target = makeData(1, {note(0.0)});
        const PasteResult result = pasteStep(target, 4, *copyStep(data, 0, from), to, kCMinor);
        CHECK(result.edit.changed);
        CHECK(result.edit.problem ==
              "The step is pasted without its knob values, because this track has different knobs.");
        CHECK(target.stepSettings == std::vector<StepSettings>{expected});
        CHECK(target.notes.size() == 2);
    }
    data.stepSettings[0].values[15] = 0.25;
    PatternData target = makeData(1, {note(0.0)});
    CHECK(pasteStep(target, 4, *copyStep(data, 0, many), many, kCMinor).edit.problem.empty());
    CHECK(target.stepSettings.at(0).values[15] == 0.25);
}

TEST_CASE("Different knobs give no message if the step has no value") { // F6
    PatternData data = makeData(1, {note(0.0)});
    const StepCopy copy = copyOf(data, 0);
    CHECK(pasteStep(data, 4, copy, {}, kCMinor).edit.problem.empty());
    CHECK(data.stepSettings.empty());
}

TEST_CASE("A paste gives the track 400 notes at most") { // F6
    auto notes = manyNotes(398); // 25 notes on step 0, and 24 on the last step
    PatternData data = makeData(1, notes);
    data.steps = 8; // the notes after the end count also
    PatternData source = makeData(1, std::vector<Note>(26, note(0.0)));
    PatternData before = data;
    REQUIRE(pasteStep(data, 15, copyOf(source, 0), makeKnobs(), kCMinor).edit.changed);
    CHECK(data.notes.size() == 400); // the notes of the target go away first
    data = before;
    source.notes.push_back(note(0.0));
    const PasteResult result = pasteStep(data, 15, copyOf(source, 0), makeKnobs(), kCMinor);
    CHECK_FALSE(result.isPasted);
    CHECK_FALSE(result.edit.changed);
    CHECK(result.edit.problem ==
          "A track can have 400 notes at most. Remove a note, then add the new one.");
    CHECK(data == before);
}

TEST_CASE("A paste cannot make too many events") { // F6
    PatternData data = makeData(1, std::vector<Note>(8, note(0.0)));
    REQUIRE(setRetrig(data, 0, Retrig{RetrigRate::r64t, 64, 0.0}).changed); // 3072 events
    PatternData before = data;
    const StepCopy copy = copyOf(data, 0);
    const PasteResult result = pasteStep(data, 5, copy, makeKnobs(), kCMinor);
    CHECK_FALSE(result.isPasted);
    CHECK(result.edit.problem ==
          "This retrig gives too many notes. Use a slower rate or a shorter length.");
    CHECK(data == before);
    // A part from a file can have more events already. A paste can then make them fewer.
    data.notes.insert(data.notes.end(), 8, note(0.0));
    REQUIRE(countEvents(data) > 4096);
    REQUIRE(pasteStep(data, 0, copy, makeKnobs(), kCMinor).edit.changed);
    CHECK(data == before);
}

TEST_CASE("A copied note at the edge of its step gets into the correct step") { // F6
    // The first note is a little before its step, and the second one is directly before the end.
    PatternData data = makeData(1, {note(1.25 - 1e-7), note(3.99999999, 62)});
    for (const int source : {5, 15})
        for (int target = 0; target < 16; ++target) {
            CAPTURE(source, target);
            PatternData copy = data;
            REQUIRE(pasteStep(copy, target, copyOf(data, source), makeKnobs(), kCMinor).isPasted);
            const int pitch = source == 5 ? 60 : 62;
            CHECK(std::count_if(copy.notes.begin(), copy.notes.end(), [&](const Note& n) {
                      return stepOf(copy.bars, n) == target && n.pitch == pitch && n.start >= 0.0;
                  }) == 1);
        }
}

TEST_CASE("A step that goes to a different step and back is equal to its source") { // F6
    // Not each of these starts has an exact sum with the start of a step. The last three are at the edge.
    for (const double start : {0.25, 0.28, 0.3, 0.333, 0.35, 0.4, 1.25 - 1e-7, 1.5 - 1e-8, 15.9999999}) {
        PatternData data = makeData(4, {note(start, 60, 0.7), note(start, 63), note(start, 67)});
        const int source = stepOf(data.bars, data.notes[0]);
        for (int target = 0; target < 64; ++target) {
            if (target == source)
                continue;
            CAPTURE(start, target);
            PatternData there = data;
            REQUIRE(pasteStep(there, target, copyOf(there, source), makeKnobs(), kCMinor).edit.changed);
            const PatternData before = there;
            const PasteResult back = pasteStep(there, source, copyOf(there, target), makeKnobs(), kCMinor);
            CHECK(back.isPasted);
            CHECK_FALSE(back.edit.changed);
            CHECK(there == before);
        }
    }
}

TEST_CASE("A small difference between two notes is a change") { // F6
    const PatternData data = makeData(1, {note(0.0), note(1.0)});
    PatternData other = data;
    SECTION("the start") { other.notes[1].start += 1e-5; }
    SECTION("the length") { other.notes[1].duration += 1e-9; }
    SECTION("the velocity") { other.notes[1].velocity += 1e-9; }
    SECTION("the pitch") { other.notes[1].pitch += 2; }
    SECTION("the number of equal notes") { other.notes.push_back(other.notes[1]); }
    CHECK(pasteStep(other, 4, copyOf(data, 0), makeKnobs(), kCMinor).edit.changed);
    CHECK(pasteStep(other, 0, copyOf(makeData(1, {note(0.0), note(0.0)}), 0), makeKnobs(), kCMinor)
              .edit.changed);
}

TEST_CASE("Only a step of the pages can be copied or pasted") { // F6
    PatternData data = makeData(1, {note(0.0)});
    CHECK_FALSE(copyStep(data, -1, makeKnobs()));
    CHECK_FALSE(copyStep(data, 16, makeKnobs()));
    const PatternData before = data;
    for (const int step : {-1, 16}) {
        const PasteResult result = pasteStep(data, step, copyOf(data, 0), makeKnobs(), kCMinor);
        CHECK_FALSE(result.isPasted);
        CHECK(result.edit.problem.empty());
    }
    CHECK(data == before);
}

// --- length ---

TEST_CASE("A shorter track and the way back lose nothing") { // T6
    PatternData data = makeData(1, {note(0.0), note(3.5)});
    data.mutedSteps = {14};
    data.stepSettings = {shiftOf(15, 0.5)};
    const PatternData before = data;
    CHECK(setSteps(data, 12, 4).changed);
    CHECK(data.steps == 12);
    CHECK(data.bars == 1);
    CHECK_FALSE(setSteps(data, 12, 4).changed);
    CHECK(setSteps(data, 99, 4).changed);
    CHECK(data == before);
    CHECK(setSteps(data, -5, 4).changed);
    CHECK(data.steps == 1);
}

TEST_CASE("New pages that are empty get a copy of the pages before") { // T6
    PatternData data = makeData(1, {note(0.0, 60), note(3.5, 62)});
    data.mutedSteps = {14};
    data.stepSettings = {shiftOf(15, 0.5)};
    SECTION("from 1 to 2 pages") {
        CHECK(setPages(data, 2, 4).problem.empty());
        CHECK(data.bars == 2);
        CHECK(data.steps == 32);
        CHECK(data.notes == std::vector<Note>{note(0.0, 60), note(3.5, 62), note(4.0, 60), note(7.5, 62)});
        CHECK(data.mutedSteps == std::vector<int>{14, 30});
        CHECK(data.stepSettings == std::vector<StepSettings>{shiftOf(15, 0.5), shiftOf(31, 0.5)});
    }
    SECTION("from 1 to 4 pages") {
        CHECK(setPages(data, 4, 4).changed);
        CHECK(data.notes.size() == 8);
        CHECK(data.notes.back() == note(15.5, 62));
        CHECK(data.mutedSteps == std::vector<int>{14, 30, 46, 62});
        CHECK(data.stepSettings.size() == 4);
    }
    SECTION("from 2 to 3 and 4 pages") {
        data = makeData(2, {note(1.0, 60), note(5.0, 62)});
        CHECK(setPages(data, 4, 4).changed);
        CHECK(data.notes == std::vector<Note>{note(1.0, 60), note(5.0, 62), note(9.0, 60), note(13.0, 62)});
        data = makeData(2, {note(1.0, 60), note(5.0, 62)});
        CHECK(setPages(data, 3, 4).changed);
        CHECK(data.notes == std::vector<Note>{note(1.0, 60), note(5.0, 62), note(9.0, 60)});
    }
    SECTION("a shorter length stays") {
        data.steps = 12;
        CHECK(setPages(data, 2, 4).changed);
        CHECK(data.steps == 12);
        CHECK(data.notes.size() == 4);
        CHECK(setSteps(data, 20, 4).changed);
        CHECK(setPages(data, 1, 4).changed);
        CHECK(data.steps == 16);
    }
    SECTION("not a page with content") {
        CHECK(setPages(data, 2, 4).changed);
        CHECK(removeNotes(data, 16).changed);
        const PatternData before = data;
        CHECK(setPages(data, 1, 4).changed);
        CHECK(data.notes == before.notes);
        CHECK(setPages(data, 2, 4).changed);
        CHECK(data == before);

        CHECK(removeNotes(data, 30).changed);
        CHECK(setStepMuted(data, 30, false).changed); // only the shift is on this page
        CHECK(setPages(data, 1, 4).changed);
        CHECK(setPages(data, 2, 4).changed);
        CHECK(data.notes.size() == 2);
        CHECK(setShift(data, 31, 0.0).changed);
        CHECK(setPages(data, 1, 4).changed);
        CHECK(setPages(data, 2, 4).changed);
        CHECK(data.notes.size() == 4);
    }
    SECTION("not more pages than the global length") {
        const PatternData before = data;
        for (const int pages : {-1, 0, 1, 3, 4, 8})
            CHECK_FALSE(setPages(data, pages, 2).changed);
        CHECK(data == before);
    }
}

TEST_CASE("A new number of pages does not move a note to a different step") { // T6
    // The start is so near to the end of a page that stepOf() uses the number of pages.
    SECTION("more pages") {
        PatternData data = makeData(1, {note(0.0), note(3.99999995), note(3.9999995)});
        data.mutedSteps = {15};
        REQUIRE(stepOf(data.bars, data.notes[1]) == 15);
        REQUIRE(setPages(data, 2, 4).changed);
        std::vector<int> steps;
        for (const Note& n : data.notes)
            steps.push_back(stepOf(data.bars, n));
        CHECK(steps == std::vector<int>{0, 15, 15, 16, 31, 31});
        CHECK(std::is_sorted(data.notes.begin(), data.notes.end(),
                             [](const Note& a, const Note& b) { return a.start < b.start; }));
        CHECK(data.mutedSteps == std::vector<int>{15, 31});
    }
    SECTION("more pages without a copy") {
        PatternData data = makeData(1, {note(3.9999995), note(3.99999995), note(5.0)});
        REQUIRE(setPages(data, 2, 4).changed);
        REQUIRE(data.notes.size() == 3);
        CHECK(stepOf(data.bars, data.notes[0]) == 15);
        CHECK(stepOf(data.bars, data.notes[1]) == 15);
        CHECK(data.notes[0].start <= data.notes[1].start);
    }
    SECTION("fewer pages") {
        PatternData data = makeData(4, {note(3.99999995)});
        REQUIRE(stepOf(data.bars, data.notes[0]) == 16);
        SECTION("with the number of pages") {
            REQUIRE(setPages(data, 1, 4).changed);
        }
        SECTION("with the number of steps in a shorter session") {
            REQUIRE(setSteps(data, 12, 1).changed);
        }
        REQUIRE(data.bars == 1);
        CHECK(stepOf(data.bars, data.notes[0]) == 16);
    }
}

TEST_CASE("A page that does not fit stays empty") {
    PatternData data = makeData(1, manyNotes(150));
    data.mutedSteps = {3};
    PatternResult result = setPages(data, 3, 4);
    CHECK(result.changed);
    CHECK(result.problem == "Page 3 stays empty, because the track would have too many notes.");
    CHECK(data.bars == 3);
    CHECK(data.steps == 48);
    CHECK(data.notes.size() == 300);
    CHECK(data.mutedSteps == std::vector<int>{3, 19});

    data = makeData(1, manyNotes(150));
    CHECK(setPages(data, 4, 4).problem ==
          "Pages 3 and 4 stay empty, because the track would have too many notes.");
    data = makeData(1, manyNotes(201));
    CHECK(setPages(data, 4, 4).problem ==
          "Pages 2, 3 and 4 stay empty, because the track would have too many notes.");
    CHECK(data.notes.size() == 201);

    data = makeData(1, std::vector<Note>(8, note(0.0))); // 3072 events
    REQUIRE(setRetrig(data, 0, Retrig{RetrigRate::r64t, 64, 0.0}).changed);
    result = setPages(data, 2, 4);
    CHECK(result.problem == "Page 2 stays empty, because the track would have too many notes.");
    CHECK(data.stepSettings.size() == 1);
}

TEST_CASE("A change of a limited length writes both values") { // T6
    PatternData data = makeData(4, {note(0.0), note(5.0), note(9.0)});
    const auto notes = data.notes;
    CHECK_FALSE(setSteps(data, 32, 2).changed); // the interface shows 32 / 32
    CHECK_FALSE(setPages(data, 2, 2).changed);
    CHECK(data.bars == 4);
    SECTION("the steps that play") {
        CHECK(setSteps(data, 20, 2).changed);
        CHECK(data.bars == 2);
        CHECK(data.steps == 20);
    }
    SECTION("the pages") {
        CHECK(setPages(data, 1, 2).changed);
        CHECK(data.bars == 1);
        CHECK(data.steps == 16);
    }
    CHECK(data.notes == notes);
}

TEST_CASE("An old track with 8 pages has 4 pages after a change of its length") { // T6
    const PatternData old = makeData(8, {note(0.0), note(20.0)});
    PatternData data = old;
    CHECK_FALSE(setSteps(data, 128, 8).changed);
    CHECK_FALSE(setPages(data, 8, 8).changed);
    CHECK(setSteps(data, 100, 8).changed);
    CHECK(data.bars == 4);
    CHECK(data.steps == 64);
    CHECK(data.notes == old.notes);
    data = old;
    CHECK(setPages(data, 4, 8).changed);
    CHECK(data.bars == 4);
    CHECK(data.steps == 64);
    CHECK(data.notes == old.notes);
}
