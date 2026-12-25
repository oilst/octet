// The edits of the step sequencer (F6), without a controller.
#include "octet/core/PatternEdit.h"
#include "octet/core/Sequencer.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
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
    CHECK_FALSE(setStepValue(data, 2, 4, 1.0).changed);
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
