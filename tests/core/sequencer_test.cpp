#include "octet/core/Sequencer.h"
#include <algorithm>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <utility>
#include <vector>

using namespace octet;

namespace {

Note note(double start, int pitch = 60, double duration = 0.25) {
    return {start, duration, pitch, 0.8};
}

Part makePart(int bars, std::vector<Note> notes) {
    Part part;
    part.bars = bars;
    part.steps = bars * kStepsPerBar;
    part.notes = std::move(notes);
    return part;
}

StepSettings settingsOf(int step, double shift, std::optional<Retrig> retrig = {}) {
    StepSettings settings;
    settings.step = step;
    settings.shift = shift;
    settings.retrig = retrig;
    return settings;
}

std::vector<double> beats(const Pattern& pattern) {
    std::vector<double> result;
    for (const auto& event : pattern.events)
        result.push_back(event.beat);
    return result;
}

Pattern makePattern(double loopBeats, std::vector<double> starts) {
    Pattern pattern;
    pattern.loopBeats = loopBeats;
    int pitch = 0;
    for (double start : starts)
        pattern.events.push_back({start, 0.25, pitch++, 0.5f});
    return pattern;
}

/// The function of the time before each track had its own length, with the old length of a part.
Pattern buildOldPattern(const Part& part, const Scale& sessionScale, int sessionBars) {
    const auto isMuted = [&](double start) {
        const int step = std::min(static_cast<int>(start * 4.0 + 1e-6), part.bars * kStepsPerBar - 1);
        return std::find(part.mutedSteps.begin(), part.mutedSteps.end(), step) != part.mutedSteps.end();
    };
    Pattern pattern;
    pattern.loopBeats = sessionBars * kBeatsPerBar;
    const double partBeats = part.bars * kBeatsPerBar;
    const bool cut = partBeats > pattern.loopBeats;
    for (double offset = 0.0; offset < pattern.loopBeats; offset += partBeats) {
        for (const Note& note : part.notes) {
            const double beat = offset + note.start;
            if (!(note.start >= 0.0 && note.start < partBeats && beat < pattern.loopBeats) ||
                isMuted(note.start))
                continue;
            Pattern::Event event;
            event.beat = beat;
            event.durationBeats = cut ? std::min(note.duration, pattern.loopBeats - beat) : note.duration;
            event.pitch = part.pitched ? remapNote(note.pitch, part.scale, sessionScale) : note.pitch;
            event.velocity = static_cast<float>(note.velocity);
            pattern.events.push_back(event);
        }
    }
    std::stable_sort(pattern.events.begin(), pattern.events.end(),
                     [](const auto& a, const auto& b) { return a.beat < b.beat; });
    return pattern;
}

/// All notes from beat 0, at 120 beats per minute and 48 kHz.
std::vector<NoteEvent> notesUntil(const Pattern& pattern, int numBeats) {
    std::vector<NoteEvent> notes;
    notes.reserve(100'000);
    collectNotes(pattern, 0.0, 1.0 / 24000.0, 120.0, 0, numBeats * 24000, notes);
    REQUIRE(notes.size() < notes.capacity());
    return notes;
}

/// Sixteenth notes, triplets and some notes that are not on a grid.
Pattern densePattern(double loopBeats) {
    std::vector<double> starts;
    for (double beat = 0.0; beat < loopBeats; beat += 0.25)
        starts.push_back(beat);
    for (int i = 0; i / 3.0 < loopBeats; ++i)
        starts.push_back(i / 3.0);
    std::mt19937 random(7);
    std::uniform_real_distribution<double> anywhere(0.0, loopBeats);
    for (int i = 0; i < 20; ++i)
        starts.push_back(std::min(anywhere(random), loopBeats * 0.999999));
    std::sort(starts.begin(), starts.end());
    return makePattern(loopBeats, starts);
}

struct Placed {
    std::int64_t sample = 0;
    int pitch = 0;
    bool operator==(const Placed&) const = default;
};

template <typename NextBlock>
std::vector<Placed> play(const Pattern& pattern, double startBeat, double tempo, double sampleRate, int total,
                         NextBlock nextBlock) {
    const double beatsPerSample = tempo / (60.0 * sampleRate);
    std::vector<Placed> placed;
    std::vector<NoteEvent> notes;
    notes.reserve(4096);
    for (int done = 0; done < total;) {
        const int block = std::min(nextBlock(), total - done);
        notes.clear();
        // The host calculates the start of each block again, with the usual rounding.
        collectNotes(pattern, startBeat + done * beatsPerSample, beatsPerSample, tempo, 0, block, notes);
        int last = 0;
        for (const NoteEvent& event : notes) {
            REQUIRE(event.sampleOffset >= last);
            REQUIRE(event.sampleOffset < block);
            last = event.sampleOffset;
            placed.push_back({done + event.sampleOffset, event.pitch});
        }
        done += block;
    }
    return placed;
}

} // namespace

TEST_CASE("A track repeats its own length and not the length of the session") { // T6
    const auto pattern = buildPattern(makePart(1, {note(0.0), note(2.5)}), {}, 4);
    CHECK(pattern.loopBeats == 4.0);
    CHECK(beats(pattern) == std::vector<double>{0.0, 2.5});
}

TEST_CASE("The global length limits a track, and the track keeps its data") { // T6
    const Part part = makePart(4, {note(0.0, 60, 16.0), note(3.75), note(4.0), note(12.0)});
    const auto pattern = buildPattern(part, {}, 1);
    CHECK(pattern.loopBeats == 4.0);
    CHECK(beats(pattern) == std::vector<double>{0.0, 3.75});
    CHECK(pattern.events[0].durationBeats == 4.0);
    CHECK(pattern.events[1].durationBeats == 0.25);
    CHECK(buildPattern(part, {}, 4).events.size() == 4);
    CHECK(buildPattern(part, {}, 3).loopBeats == 12.0);
}

TEST_CASE("A track that ends before its last bar does not play the notes after its end") { // T6
    Part part = makePart(1, {note(0.0, 60, 9.0), note(2.9999999), note(2.75, 61, 0.5), note(3.5)});
    part.steps = 12;
    const auto pattern = buildPattern(part, {}, 4);
    CHECK(pattern.loopBeats == 3.0);
    CHECK(beats(pattern) == std::vector<double>{0.0, 2.75});
    CHECK(pattern.events[0].durationBeats == 3.0); // a long note does not overlap itself
    CHECK(pattern.events[1].durationBeats == 0.25);
}

TEST_CASE("A long note is cut only if the track has notes or steps after its end") { // T6
    Part part = makePart(1, {note(0.0, 60, 9.0)});
    CHECK(buildPattern(part, {}, 1).events[0].durationBeats == 9.0);
    part.notes.push_back(note(4.0)); // on a page that the user removed
    CHECK(buildPattern(part, {}, 1).events.size() == 1);
    CHECK(buildPattern(part, {}, 1).events[0].durationBeats == 4.0);
}

TEST_CASE("Each length repeats without a break for 20 cycles") { // T6, H2
    std::mt19937 random(5);
    std::vector<Note> notes; // on a grid of 1/96 beats, which is 250 samples
    for (int i = 0; i < 100; ++i)
        notes.push_back(note(static_cast<int>(random() % (16 * 96)) / 96.0, i));
    std::stable_sort(notes.begin(), notes.end(),
                     [](const auto& a, const auto& b) { return a.start < b.start; });
    notes.insert(notes.begin(), note(0.0, 100));
    Part part = makePart(4, notes);
    part.pitched = false;
    for (const int steps : {1, 12, 24, 48, 63}) {
        CAPTURE(steps);
        part.steps = steps;
        const int cycleSamples = steps * 6000;
        std::vector<Placed> expected;
        for (int cycle = 0; cycle < 20; ++cycle)
            for (const Note& n : notes)
                if (const auto sample = std::llround(n.start * 24000.0); sample < cycleSamples)
                    expected.push_back({cycle * cycleSamples + sample, n.pitch});
        REQUIRE(expected.size() >= 20);
        std::uniform_int_distribution<int> anySize(1, 3000);
        CHECK(play(buildPattern(part, {}, 4), 0.0, 120.0, 48000.0, 20 * cycleSamples,
                   [&] { return anySize(random); }) == expected);
    }
}

TEST_CASE("Parts from before the track length sound the same") { // T6
    std::mt19937 random(23);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    for (const int partBars : {1, 2, 4, 8})
        for (const int sessionBars : {1, 2, 4, 8}) {
            CAPTURE(partBars, sessionBars);
            Part part = makePart(partBars, {});
            part.scale = {0, ScaleType::minor};
            for (int i = 0; i < 60; ++i)
                part.notes.push_back({partBars * 4.0 * unit(random), 0.02 + 20.0 * unit(random),
                                      static_cast<int>(random() % 128), unit(random)});
            part.mutedSteps = {1, 6, 15};
            const Scale scale{7, ScaleType::dorian};
            const auto old = notesUntil(buildOldPattern(part, scale, sessionBars), 64);
            part.steps = std::min(partBars, sessionBars) * kStepsPerBar; // as the reader of version 1 does
            const auto now = notesUntil(buildPattern(part, scale, sessionBars), 64);
            REQUIRE(now.size() == old.size());
            bool isEqual = !now.empty();
            for (std::size_t i = 0; i < now.size(); ++i)
                isEqual = isEqual && now[i].sampleOffset == old[i].sampleOffset &&
                          now[i].pitch == old[i].pitch && now[i].velocity == old[i].velocity &&
                          now[i].durationSeconds == Catch::Approx(old[i].durationSeconds);
            CHECK(isEqual);
        }
}

TEST_CASE("A note cycle is one pass of the track as the user hears it") {
    Part part = makePart(1, {note(2.0, 63), note(1.0, 67), note(1.0, 60), note(3.5, 60)});
    part.scale = {0, ScaleType::minor};
    const Scale cMajor{0, ScaleType::major};
    auto cycle = makeNoteCycle(part, cMajor, 4);
    CHECK(cycle.lengthBeats == 4.0);
    // Notes with the same start keep their order.
    CHECK(cycle.notes == std::vector<Note>{note(1.0, 67), note(1.0, 60), note(2.0, 64), note(3.5, 60)});

    part.steps = 12;
    part.mutedSteps = {4};
    cycle = makeNoteCycle(part, cMajor, 4);
    CHECK(cycle.lengthBeats == 3.0);
    CHECK(cycle.notes == std::vector<Note>{note(2.0, 64)});
    part.pitched = false;
    CHECK(makeNoteCycle(part, cMajor, 4).notes == std::vector<Note>{note(2.0, 63)});

    const auto cut = makeNoteCycle(makePart(4, {note(1.0, 60, 9.0), note(4.0)}), {}, 1);
    CHECK(cut.lengthBeats == 4.0);
    CHECK(cut.notes == std::vector<Note>{note(1.0, 60, 3.0)});

    const auto empty = makeNoteCycle(makePart(0, {note(0.0)}), {}, 4);
    CHECK(empty.notes.empty());
    CHECK(empty.lengthBeats == 0.0);
}

TEST_CASE("A shift moves the notes of a step, also across the start of the track") { // H2
    Part part = makePart(1, {note(0.0, 1), note(0.125, 2), note(1.0, 3), note(3.75, 4), note(3.96875, 5)});
    part.stepSettings = {settingsOf(0, -0.25), settingsOf(4, 0.5), settingsOf(15, 0.5)};
    const auto pattern = buildPattern(part, {}, 4);
    CHECK(beats(pattern) == std::vector<double>{0.0625, 0.09375, 1.125, 3.875, 3.9375});
    std::vector<int> offsets;
    for (const auto& event : pattern.events)
        offsets.push_back(event.cycleOffset);
    CHECK(offsets == std::vector<int>{0, -1, 0, 0, 1});

    std::vector<Placed> heard;
    for (const NoteEvent& event : notesUntil(pattern, 8))
        heard.push_back({event.sampleOffset, event.pitch});
    // The note 1 cannot sound before beat 0. The note 5 of the first cycle sounds in the second pass.
    CHECK(heard == std::vector<Placed>{{1500, 2},
                                       {27000, 3},
                                       {93000, 4},
                                       {94500, 1},
                                       {97500, 2},
                                       {98250, 5},
                                       {123000, 3},
                                       {189000, 4},
                                       {190500, 1}});
}

TEST_CASE("Shifts and retrigs repeat without a break and do not depend on the blocks") { // H2
    std::mt19937 random(17);
    const std::array<double, 5> shifts{-0.5, -0.25, 0.0, 0.25, 0.5};
    const std::array<std::pair<RetrigRate, int>, 8> samplesOf{{{RetrigRate::r8, 12000},
                                                               {RetrigRate::r8t, 8000},
                                                               {RetrigRate::r16, 6000},
                                                               {RetrigRate::r16t, 4000},
                                                               {RetrigRate::r32, 3000},
                                                               {RetrigRate::r32t, 2000},
                                                               {RetrigRate::r64, 1500},
                                                               {RetrigRate::r64t, 1000}}};
    for (const int steps : {1, 7, 16, 23}) {
        CAPTURE(steps);
        Part part = makePart(2, {});
        part.pitched = false;
        part.steps = steps;
        const int cycleSamples = steps * 6000;
        constexpr int kCycles = 12;
        std::vector<Placed> expected;
        for (int step = 0; step < steps; ++step) {
            const double shift = shifts[random() % shifts.size()];
            const auto [rate, interval] = samplesOf[random() % samplesOf.size()];
            const Retrig retrig{rate, 1 + static_cast<int>(random() % 5), 0.0};
            const int late = static_cast<int>(random() % 24); // of 24 places in the step
            part.notes.push_back(note(step * 0.25 + late / 96.0, step));
            part.stepSettings.push_back(settingsOf(step, shift, retrig));
            const int start = step * 6000 + late * 250 + static_cast<int>(shift * 6000.0);
            for (int hit = 0; hit * interval < retrig.length * 6000; ++hit) {
                if (hit > 0 && start + hit * interval >= cycleSamples)
                    break;
                // Step 0 of the cycle after the last one can start before the end.
                for (int cycle = 0; cycle <= kCycles; ++cycle)
                    expected.push_back({cycle * cycleSamples + start + hit * interval, step});
            }
        }
        std::erase_if(expected, [&](const Placed& p) {
            return p.sample < 0 || p.sample >= kCycles * cycleSamples;
        });
        const auto order = [](const Placed& a, const Placed& b) {
            return a.sample != b.sample ? a.sample < b.sample : a.pitch < b.pitch;
        };
        std::sort(expected.begin(), expected.end(), order);
        std::uniform_int_distribution<int> anySize(1, 3000);
        auto heard = play(buildPattern(part, {}, 4), 0.0, 120.0, 48000.0, kCycles * cycleSamples,
                          [&] { return anySize(random); });
        std::sort(heard.begin(), heard.end(), order);
        CHECK(heard == expected);
    }
}

TEST_CASE("A retrig repeats the notes of its step at each rate") {
    const std::array<double, 8> steps{2.0,       4.0 / 3.0, 1.0,       2.0 / 3.0,
                                      1.0 / 2.0, 1.0 / 3.0, 1.0 / 4.0, 1.0 / 6.0};
    for (std::size_t i = 0; i < kRetrigRates.size(); ++i) {
        CAPTURE(name(kRetrigRates[i]));
        const double interval = steps[i] * 0.25;
        Part part = makePart(1, {note(1.0, 60, 9.0), note(1.0625, 64, 0.03)});
        part.stepSettings = {settingsOf(4, 0.0, Retrig{kRetrigRates[i], 8, 0.0})};
        const auto pattern = buildPattern(part, {}, 1);
        const int numHits = static_cast<int>(std::lround(8.0 / steps[i]));
        REQUIRE(pattern.events.size() == static_cast<std::size_t>(2 * numHits));
        std::array<int, 2> hits{};
        for (const auto& event : pattern.events) {
            const bool isFirstNote = event.pitch == 60;
            const int hit = hits[isFirstNote ? 0 : 1]++;
            CHECK(event.beat == Catch::Approx((isFirstNote ? 1.0 : 1.0625) + hit * interval));
            CHECK(event.durationBeats == Catch::Approx(isFirstNote ? interval : std::min(0.03, interval)));
            CHECK(event.velocity == 0.8f);
            CHECK(event.cycleOffset == 0);
        }
        CHECK(hits == std::array{numHits, numHits});
    }
}

TEST_CASE("The repeats of a retrig stop at the end of the track, but the first hit always sounds") {
    for (const RetrigRate rate : kRetrigRates) {
        CAPTURE(name(rate));
        Part part = makePart(4, {});
        for (int step = 0; step < 64; ++step) {
            CAPTURE(step);
            part.notes = {note(step * 0.25)};
            part.stepSettings = {settingsOf(step, 0.0, Retrig{rate, 64, 0.0})};
            const auto numEvents = buildPattern(part, {}, 4).events.size();
            CHECK(static_cast<int>(numEvents) == countHits({rate, 64 - step, 0.0}));
        }
        part = makePart(1, {});
        part.notes = {note(3.9)};
        part.stepSettings = {settingsOf(15, 0.5, Retrig{rate, 64, 0.0})};
        const auto pattern = buildPattern(part, {}, 4);
        REQUIRE(pattern.events.size() == 1);
        CHECK(pattern.events[0].beat == Catch::Approx(0.025));
        CHECK(pattern.events[0].cycleOffset == -1);
    }
    // The second hit is at the end of the track, but its position has a rounding error to the lower side.
    Part part = makePart(1, {note(0.25 + 1.0 / 6.0)});
    part.steps = 2;
    part.stepSettings = {settingsOf(1, 0.0, Retrig{RetrigRate::r32t, 64, 0.0})};
    CHECK(buildPattern(part, {}, 4).events.size() == 1);

    // The first hit of a note before beat 0 is silent, but the others sound.
    part = makePart(1, {note(0.0)});
    part.stepSettings = {settingsOf(0, -0.5, Retrig{RetrigRate::r32, 2, 0.0})};
    const auto pattern = buildPattern(part, {}, 4);
    CHECK(beats(pattern) == std::vector<double>{0.0, 0.125, 0.25, 3.875});
    CHECK(notesUntil(pattern, 2).size() == 3);
}

TEST_CASE("The fade of a retrig changes the velocity from the first to the last hit") {
    const auto velocities = [](double fade, int length = 2) {
        Part part = makePart(1, {note(0.0)});
        part.stepSettings = {settingsOf(0, 0.0, Retrig{RetrigRate::r32, length, fade})};
        std::vector<double> result;
        for (const auto& event : buildPattern(part, {}, 1).events)
            result.push_back(std::round(static_cast<double>(event.velocity) * 1000.0) / 1000.0);
        return result;
    };
    CHECK(velocities(0.0) == std::vector{0.8, 0.8, 0.8, 0.8});
    CHECK(velocities(-0.75) == std::vector{0.8, 0.6, 0.4, 0.2});
    CHECK(velocities(0.75) == std::vector{0.2, 0.4, 0.6, 0.8});
    CHECK(velocities(-1.0).back() == 0.02);
    CHECK(velocities(1.0).front() == 0.02);
    CHECK(velocities(0.75, 17).size() == 32); // the end of the track does not change the fade
    CHECK(velocities(0.75, 17).back() < 0.8);

    // One hit is not a repeat: the note stays as it is.
    Part part = makePart(1, {note(0.0, 60, 2.0)});
    part.stepSettings = {settingsOf(0, 0.0, Retrig{RetrigRate::r16, 1, 1.0})};
    const auto pattern = buildPattern(part, {}, 1);
    REQUIRE(pattern.events.size() == 1);
    CHECK(pattern.events[0].velocity == 0.8f);
    CHECK(pattern.events[0].durationBeats == 2.0);
}

TEST_CASE("A muted step has no retrig") { // T8
    Part part = makePart(1, {note(0.0), note(1.0)});
    part.stepSettings = {settingsOf(0, 0.0, Retrig{})};
    CHECK(buildPattern(part, {}, 1).events.size() == 3);
    part.mutedSteps = {0};
    CHECK(beats(buildPattern(part, {}, 1)) == std::vector<double>{1.0});
}

TEST_CASE("A pattern has 4096 events at most, and each note has its first hit") {
    Part part = makePart(4, {});
    for (int i = 0; i < 400; ++i)
        part.notes.push_back(note((i % 64) * 0.25, i % 128));
    std::stable_sort(part.notes.begin(), part.notes.end(),
                     [](const auto& a, const auto& b) { return a.start < b.start; });
    for (int step = 0; step < 64; ++step)
        part.stepSettings.push_back(settingsOf(step, 0.0, Retrig{RetrigRate::r64t, 64, -1.0}));
    const auto pattern = buildPattern(part, {}, 4);
    CHECK(pattern.events.size() == 4096);
    int firstHits = 0;
    for (const auto& event : pattern.events)
        firstHits += event.velocity == 0.8f;
    CHECK(firstHits == 400);
    CHECK(std::is_sorted(pattern.events.begin(), pattern.events.end(),
                         [](const auto& a, const auto& b) { return a.beat < b.beat; }));
}

TEST_CASE("A note cycle has the shifts and the steps with a condition, but no repeats") {
    Part part = makePart(1, {note(0.0, 1), note(1.0, 2), note(3.9375, 3)});
    part.stepSettings = {settingsOf(0, -0.5), settingsOf(4, 0.25, Retrig{}), settingsOf(15, 0.5)};
    part.stepSettings[1].condition = StepCondition{StepCondition::Kind::probability, 1};
    CHECK(makeNoteCycle(part, {}, 4).notes ==
          std::vector<Note>{note(0.0625, 3), note(1.0625, 2), note(3.875, 1)});
}

TEST_CASE("A part with the length of the session keeps its notes") {
    const auto pattern = buildPattern(makePart(2, {note(0.0, 60, 9.0), note(7.9)}), {}, 2);
    CHECK(beats(pattern) == std::vector<double>{0.0, 7.9});
    CHECK(pattern.events[0].durationBeats == 9.0);
}

TEST_CASE("Muted steps do not play") { // T8
    auto part = makePart(1, {note(0.0), note(0.2499999), note(0.49), note(1.0), note(1.1), note(3.99)});
    part.mutedSteps = {1, 4, 15};
    CHECK(beats(buildPattern(part, {}, 2)) == std::vector<double>{0.0});
    part.mutedSteps = {};
    CHECK(buildPattern(part, {}, 2).events.size() == 6);
}

TEST_CASE("Pitched notes move to the session scale and drums do not") { // T4, T5
    auto part = makePart(1, {note(0.0, 63)});
    part.scale = {0, ScaleType::minor};
    const Scale cMajor{0, ScaleType::major};
    CHECK(buildPattern(part, cMajor, 1).events[0].pitch == 64);
    part.pitched = false;
    CHECK(buildPattern(part, cMajor, 1).events[0].pitch == 63);
}

TEST_CASE("Notes outside the part and parts without length give no events") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(beats(buildPattern(makePart(1, {note(-1.0), note(1.0), note(4.0), note(nan)}), {}, 1)) ==
          std::vector<double>{1.0});
    CHECK(buildPattern(makePart(0, {note(0.0)}), {}, 4).events.empty());
}

TEST_CASE("Events are in the sequence of their beats") {
    const auto pattern = buildPattern(makePart(1, {note(2.0, 1), note(1.0, 2), note(1.0, 3)}), {}, 2);
    CHECK(beats(pattern) == std::vector<double>{1.0, 1.0, 2.0});
    CHECK(pattern.events[0].pitch == 2);
    CHECK(pattern.events[1].pitch == 3);
}

TEST_CASE("A note gets the nearest sample and its length in seconds") {
    // 120 BPM at 48 kHz: 24000 samples for each beat.
    const auto pattern = makePattern(4.0, {0.0, 0.25, 1.00001});
    std::vector<NoteEvent> notes;
    notes.reserve(8);
    collectNotes(pattern, 0.0, 1.0 / 24000.0, 120.0, 100, 24001, notes);
    REQUIRE(notes.size() == 3);
    CHECK(notes[0].sampleOffset == 100);
    CHECK(notes[1].sampleOffset == 6100);
    CHECK(notes[2].sampleOffset == 24100);
    CHECK(notes[0].velocity == 0.5f);
    CHECK(notes[0].durationSeconds == Catch::Approx(0.125));
}

TEST_CASE("A block that starts exactly on a note plays it at once") {
    for (double sampleRate : {44100.0, 48000.0, 96000.0})
        for (double tempo : {60.0, 97.3, 120.0, 173.0})
            for (double beat : {0.0, 0.25, 1.0 / 3.0, 7.0, 15.9}) {
                std::vector<NoteEvent> notes;
                notes.reserve(8);
                collectNotes(makePattern(16.0, {beat}), beat + 32.0, tempo / 60.0 / sampleRate, tempo, 0, 1,
                             notes);
                REQUIRE(notes.size() == 1);
                CHECK(notes[0].sampleOffset == 0);
            }
}

TEST_CASE("Adjacent blocks do not lose or repeat a note") {
    std::mt19937 random(11);
    for (double sampleRate : {44100.0, 48000.0})
        for (double tempo : {60.0, 97.3, 120.0, 133.333, 180.0})
            for (double loopBeats : {4.0, 16.0})
                for (double startBeat : {0.0, 8.0, 5.1234567}) {
                    CAPTURE(sampleRate, tempo, loopBeats, startBeat);
                    const auto pattern = densePattern(loopBeats);
                    const int total = static_cast<int>(sampleRate * 60.0 / tempo * loopBeats * 2.0);
                    const auto whole =
                        play(pattern, startBeat, tempo, sampleRate, total, [&] { return total; });
                    CHECK(whole.size() == pattern.events.size() * 2);
                    for (int block : {17, 64, 511, 4096})
                        CHECK(play(pattern, startBeat, tempo, sampleRate, total, [&] { return block; }) ==
                              whole);
                    std::uniform_int_distribution<int> anySize(1, 1500);
                    CHECK(play(pattern, startBeat, tempo, sampleRate, total,
                               [&] { return anySize(random); }) == whole);
                }
}

TEST_CASE("Blocks of one sample do not lose or repeat a note") {
    const auto pattern = densePattern(4.0);
    const int total = 44100 * 4;
    const auto whole = play(pattern, 100.0, 120.0, 44100.0, total, [&] { return total; });
    CHECK(whole.size() == pattern.events.size() * 2);
    CHECK(play(pattern, 100.0, 120.0, 44100.0, total, [] { return 1; }) == whole);
}

TEST_CASE("One block can contain many repeats of a short loop") {
    // The loop has 2400 samples.
    const auto pattern = makePattern(0.1, {0.0, 0.05});
    std::vector<NoteEvent> notes;
    notes.reserve(64);
    collectNotes(pattern, 0.0, 1.0 / 24000.0, 120.0, 0, 24000, notes);
    REQUIRE(notes.size() == 20);
    for (std::size_t i = 0; i < notes.size(); ++i) {
        CHECK(notes[i].sampleOffset == static_cast<int>(i) * 1200);
        CHECK(notes[i].pitch == static_cast<int>(i % 2));
    }
}

TEST_CASE("A loop that is shorter than a sample stops at the capacity") {
    std::vector<NoteEvent> notes;
    notes.reserve(16);
    const auto capacity = notes.capacity();
    collectNotes(makePattern(1e-7, {0.0}), 0.0, 1.0 / 24000.0, 120.0, 0, 512, notes);
    CHECK(notes.size() == capacity);
    CHECK(notes.capacity() == capacity);
}

TEST_CASE("collectNotes adds to the notes that are already in the list") {
    std::vector<NoteEvent> notes;
    notes.reserve(4);
    notes.push_back({});
    collectNotes(makePattern(4.0, {0.0}), 0.0, 1.0 / 24000.0, 120.0, 7, 64, notes);
    REQUIRE(notes.size() == 2);
    CHECK(notes[1].sampleOffset == 7);
}

TEST_CASE("Beats below zero are silent") {
    std::vector<NoteEvent> notes;
    notes.reserve(16);
    collectNotes(makePattern(1.0, {0.0, 0.5}), -2.0, 1.0 / 24000.0, 120.0, 0, 48001, notes);
    REQUIRE(notes.size() == 1);
    CHECK(notes[0].sampleOffset == 48000);
}

TEST_CASE("Invalid positions, tempos and loops give no notes") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinite = std::numeric_limits<double>::infinity();
    const double bps = 1.0 / 24000.0;
    const auto pattern = makePattern(4.0, {0.0});
    std::vector<NoteEvent> notes;
    notes.reserve(16);
    collectNotes(pattern, nan, bps, 120.0, 0, 64, notes);
    collectNotes(pattern, infinite, bps, 120.0, 0, 64, notes);
    collectNotes(pattern, 1e300, bps, 120.0, 0, 64, notes);
    collectNotes(pattern, 0.0, 0.0, 120.0, 0, 64, notes);
    collectNotes(pattern, 0.0, nan, 120.0, 0, 64, notes);
    collectNotes(pattern, 0.0, -bps, 120.0, 0, 64, notes);
    collectNotes(pattern, 0.0, bps, 0.0, 0, 64, notes);
    collectNotes(pattern, 0.0, bps, nan, 0, 64, notes);
    collectNotes(pattern, 0.0, bps, 120.0, 0, 0, notes);
    collectNotes(pattern, 0.0, bps, 120.0, 0, -5, notes);
    collectNotes(makePattern(0.0, {0.0}), 0.0, bps, 120.0, 0, 64, notes);
    collectNotes(makePattern(nan, {0.0}), 0.0, bps, 120.0, 0, 64, notes);
    collectNotes(makePattern(4.0, {}), 0.0, bps, 120.0, 0, 64, notes);
    CHECK(notes.empty());
}

// --- conditions ---

namespace {

StepCondition probability(int percent, bool inverted = false) {
    return {StepCondition::Kind::probability, percent, 1, 2, inverted};
}
StepCondition ratio(int a, int b, bool inverted = false) {
    return {StepCondition::Kind::ratio, 50, a, b, inverted};
}
StepCondition firstCycle(bool inverted = false) {
    return {StepCondition::Kind::first, 50, 1, 2, inverted};
}

StepSettings withCondition(int step, StepCondition condition, double shift = 0.0,
                           std::optional<Retrig> retrig = {}) {
    StepSettings settings = settingsOf(step, shift, retrig);
    settings.condition = condition;
    return settings;
}

StepSettings withValue(int step, double value, std::optional<StepCondition> condition = {},
                       double shift = 0.0) {
    StepSettings settings = settingsOf(step, shift);
    settings.condition = condition;
    settings.values[0] = value;
    return settings;
}

StepValues knobOne(double value) {
    return {{value, 0.0, 0.0, 0.0}, 1};
}

StepValues valuesOf(const StepSettings& settings) {
    return settings.values[0] ? knobOne(*settings.values[0]) : StepValues{};
}

/// The cycles from 0 to 15 in which a step plays. Its track has one bar.
std::vector<int> cyclesOf(const Part& part, std::uint64_t trackId = 0) {
    std::vector<int> cycles;
    for (const NoteEvent& event : notesUntil(buildPattern(part, {}, 1, trackId), 64))
        cycles.push_back(event.sampleOffset / 96000);
    return cycles;
}

} // namespace

TEST_CASE("The numbers of a probability never change") { // H3
    const std::array<int, 8> numbers{84, 91, 92, 35, 92, 51, 18, 80}; // for the track 3 and the step 4
    for (int cycle = 0; cycle < 8; ++cycle) {
        CAPTURE(cycle);
        const int number = numbers[static_cast<std::size_t>(cycle)];
        CHECK_FALSE(isTrue(probability(number), 3, 4, cycle));
        CHECK(isTrue(probability(number + 1), 3, 4, cycle));
    }
    Part part = makePart(1, {note(1.0)});
    part.stepSettings = {withCondition(4, probability(50))};
    const std::vector<int> cycles = cyclesOf(part, 3);
    CHECK(std::vector<int>(cycles.begin(), cycles.begin() + 2) == std::vector<int>{3, 6});
    CHECK(cyclesOf(part, 4) != cycles); // each track has its own sequence
}

TEST_CASE("A ratio and the first cycle are true in the correct cycles") {
    for (int b = 2; b <= 8; ++b)
        for (int a = 1; a <= b; ++a)
            for (int cycle = 0; cycle < 16; ++cycle)
                REQUIRE(isTrue(ratio(a, b), 7, 3, cycle) == (cycle % b == a - 1));
    for (int cycle = 0; cycle < 16; ++cycle)
        CHECK(isTrue(firstCycle(), 7, 3, cycle) == (cycle == 0));

    Part part = makePart(1, {note(1.0)});
    const auto cyclesWith = [&](StepCondition condition, double shift = 0.0) {
        part.stepSettings = {withCondition(4, condition, shift)};
        return cyclesOf(part);
    };
    CHECK(cyclesWith(ratio(3, 7)) == std::vector<int>{2, 9});
    CHECK(cyclesWith(ratio(1, 4, true)) == std::vector<int>{1, 2, 3, 5, 6, 7, 9, 10, 11, 13, 14, 15});
    CHECK(cyclesWith(firstCycle()) == std::vector<int>{0});
    CHECK(cyclesWith(firstCycle(true)).size() == 15);
}

TEST_CASE("An inverted condition is the opposite") {
    for (int cycle = 0; cycle < 100; ++cycle)
        for (int step = 0; step < 16; ++step) {
            REQUIRE(isTrue(probability(30, true), 5, step, cycle) !=
                    isTrue(probability(30), 5, step, cycle));
            REQUIRE(isTrue(ratio(2, 3, true), 5, step, cycle) != isTrue(ratio(2, 3), 5, step, cycle));
            REQUIRE(isTrue(firstCycle(true), 5, step, cycle) != isTrue(firstCycle(), 5, step, cycle));
        }
}

TEST_CASE("A probability of 25 percent plays about each fourth step") {
    int hits = 0;
    for (std::uint64_t track = 1; track <= 16; ++track)
        for (int step = 0; step < 64; ++step)
            for (int cycle = 0; cycle < 64; ++cycle)
                hits += isTrue(probability(25), track, step, cycle);
    const double percent = 100.0 * hits / (16 * 64 * 64);
    CHECK(percent > 24.0);
    CHECK(percent < 26.5);
}

TEST_CASE("A condition acts on all notes and all repeats of its step, and on no other step") {
    Part part = makePart(1, {note(0.0, 1), note(1.0, 2), note(1.125, 3), note(2.0, 4)});
    part.stepSettings = {withCondition(4, ratio(2, 3), 0.0, Retrig{RetrigRate::r16, 2, 0.0}),
                         withCondition(8, probability(1, true))};
    const auto pattern = buildPattern(part, {}, 1);
    CHECK(pattern.rules.size() == 2);
    std::vector<Placed> heard;
    for (const NoteEvent& event : notesUntil(pattern, 12))
        if (event.pitch != 4)
            heard.push_back({event.sampleOffset, event.pitch});
    CHECK(heard == std::vector<Placed>{{0, 1},
                                       {96000, 1},
                                       {120000, 2},
                                       {123000, 3},
                                       {126000, 2},
                                       {129000, 3},
                                       {192000, 1}});
}

TEST_CASE("A step that a shift moves across the start of the track keeps the condition of its own cycle") {
    const auto beatsOf = [](const Part& part) {
        std::vector<double> result;
        for (const NoteEvent& event : notesUntil(buildPattern(part, {}, 1), 64))
            result.push_back(event.sampleOffset / 24000.0);
        return result;
    };
    Part part = makePart(1, {note(0.0)});
    part.stepSettings = {withCondition(0, ratio(1, 4), -0.5)}; // the cycles 0, 4, 8 and 12
    // Cycle 0 is before the song.
    CHECK(beatsOf(part) == std::vector<double>{15.875, 31.875, 47.875, 63.875});
    part.stepSettings = {withCondition(0, firstCycle(), -0.5)};
    CHECK(beatsOf(part).empty());
    part.stepSettings[0].retrig = Retrig{RetrigRate::r32, 1, 0.0};
    CHECK(beatsOf(part) == std::vector<double>{0.0});
    part.notes = {note(3.875)};
    part.stepSettings = {withCondition(15, firstCycle(), 0.5)};
    CHECK(beatsOf(part) == std::vector<double>{4.0});
}

TEST_CASE("Conditions play the same notes for all block sizes and from each position") { // H2
    std::mt19937 random(41);
    Part part = makePart(2, {});
    part.pitched = false;
    part.steps = 23;
    for (int step = 0; step < 23; ++step) {
        part.notes.push_back(note(step * 0.25, step));
        const std::array conditions{probability(40), ratio(2, 5), ratio(3, 8, true), probability(70, true)};
        part.stepSettings.push_back(withCondition(step, conditions[random() % conditions.size()]));
    }
    std::vector<Placed> expected;
    for (int cycle = 0; cycle < 20; ++cycle)
        for (int step = 0; step < 23; ++step)
            if (isTrue(*part.stepSettings[static_cast<std::size_t>(step)].condition, 9, step, cycle))
                expected.push_back({(cycle * 23 + step) * 6000, step});
    const auto pattern = buildPattern(part, {}, 4, 9);
    const int total = 20 * 23 * 6000;
    std::uniform_int_distribution<int> anySize(1, 3000);
    CHECK(play(pattern, 0.0, 120.0, 48000.0, total, [&] { return anySize(random); }) == expected);
    // From the middle of the song
    const int start = 7 * 23 * 6000 + 9 * 6000;
    std::erase_if(expected, [&](const Placed& placed) { return placed.sample < start; });
    for (Placed& placed : expected)
        placed.sample -= start;
    CHECK(play(pattern, start / 24000.0, 120.0, 48000.0, total - start, [] { return 512; }) == expected);
}

// --- step values ---

TEST_CASE("A step value acts until the next step that is active") {
    Part part = makePart(1, {note(0.0), note(1.0), note(2.0)});
    part.stepSettings = {withValue(0, 0.1), withValue(6, 0.2), withValue(9, 0.3)};
    part.mutedSteps = {9}; // fully off: it does not end the values before it
    part.steps = 12;
    const auto pattern = buildPattern(part, {}, 1);
    CHECK(pattern.changes.size() == 4);
    const auto at = [&](double beat) { return stepValuesAt(pattern, beat); };
    for (const double pass : {0.0, 3.0, 300.0}) {
        CAPTURE(pass);
        CHECK(at(pass) == knobOne(0.1));
        CHECK(at(pass + 0.9999) == knobOne(0.1));
        CHECK(at(pass + 1.0) == StepValues{}); // a note without values uses the normal values
        CHECK(at(pass + 1.5) == knobOne(0.2)); // a step without a note
        CHECK(at(pass + 2.0) == StepValues{});
        CHECK(at(pass + 2.9999) == StepValues{});
    }
    CHECK(at(-0.001) == StepValues{});
    CHECK(at(std::numeric_limits<double>::quiet_NaN()) == StepValues{});
    CHECK(at(1e300) == StepValues{});

    part.mutedSteps = {0, 6, 9};
    CHECK(buildPattern(part, {}, 1).changes.empty());
    part.mutedSteps = {};
    part.steps = 6; // 0.2 and 0.3 are after the end
    CHECK(buildPattern(part, {}, 1).changes.size() == 2);
}

TEST_CASE("A step value covers only its own knobs") {
    Part part = makePart(1, {note(0.0)});
    StepSettings settings = withValue(4, 5.0);
    settings.values = {std::nullopt, 2.0, std::nullopt, 4.0};
    part.stepSettings = {settings, withValue(8, 1.0)};
    const auto pattern = buildPattern(part, {}, 1);
    CHECK(stepValuesAt(pattern, 1.0) == StepValues{{0.0, 2.0, 0.0, 4.0}, 0b1010});
    CHECK(stepValuesAt(pattern, 1.0).has(1));
    CHECK_FALSE(stepValuesAt(pattern, 1.0).has(0));
    CHECK(stepValuesAt(pattern, 2.0) == knobOne(1.0)); // the step before does not continue
}

TEST_CASE("Each of 16 knobs can have a step value (F7)") {
    Part part = makePart(1, {note(0.0)});
    part.knobs = KnobList(kKnobCount);
    for (int step = 0; step < 16; ++step) {
        StepSettings settings;
        settings.step = step;
        settings.values[static_cast<std::size_t>(step)] = step + 0.5;
        part.stepSettings.push_back(settings);
    }
    const auto pattern = buildPattern(part, {}, 1);
    for (int step = 0; step < 16; ++step) {
        const auto knob = static_cast<std::size_t>(step);
        StepValues expected;
        expected.value[knob] = step + 0.5;
        expected.mask = static_cast<std::uint16_t>(1U << step);
        CAPTURE(step);
        CHECK(stepValuesAt(pattern, step * 0.25) == expected);
        CHECK(expected.has(knob));
    }
}

TEST_CASE("A shift moves the step values, also across the start of the track") {
    Part part = makePart(1, {note(0.0), note(0.2499999)});
    part.stepSettings = {withValue(0, 0.1, {}, -0.5), withValue(8, 0.2, {}, 0.5),
                         withValue(15, 0.3, {}, 0.5)};
    const auto pattern = buildPattern(part, {}, 1);
    CHECK(stepValuesAt(pattern, -0.1) == StepValues{});
    CHECK(stepValuesAt(pattern, 0.0) == knobOne(0.1)); // it starts before the song and acts from beat 0
    CHECK(stepValuesAt(pattern, 0.2499) == knobOne(0.1));
    CHECK(stepValuesAt(pattern, 0.25) == StepValues{}); // the note of step 1 starts a little early
    CHECK(stepValuesAt(pattern, 2.12) == StepValues{});
    CHECK(stepValuesAt(pattern, 2.125) == knobOne(0.2));
    CHECK(stepValuesAt(pattern, 3.87) == knobOne(0.2));
    // Step 15 and step 0 of the next cycle are at the same position. The later step wins.
    CHECK(stepValuesAt(pattern, 3.875) == knobOne(0.1));
    part.stepSettings[0].shift = 0.0;
    part.stepSettings[2].shift = 0.25;
    CHECK(stepValuesAt(buildPattern(part, {}, 1), 3.9) == knobOne(0.3));
}

TEST_CASE("A note that starts a very small time before its step gets the values of this step") {
    Part part = makePart(1, {note(0.2499999)});
    part.stepSettings = {withValue(1, 0.4)};
    CHECK(stepValuesAt(buildPattern(part, {}, 1), 0.2499999) == knobOne(0.4));
}

TEST_CASE("Two steps at one position across the start of the track: the later step wins") {
    Part part = makePart(1, {});
    part.steps = 2;
    part.stepSettings = {withValue(0, 0.1, {}, -0.5), withValue(1, 0.2, {}, 0.5)};
    const auto pattern = buildPattern(part, {}, 1);
    REQUIRE(pattern.changes.size() == 2);
    CHECK(pattern.changes[0].beat == pattern.changes[1].beat);
    for (const double pass : {0.0, 0.5, 1.0, 7.5}) {
        CAPTURE(pass);
        CHECK(stepValuesAt(pattern, pass) == knobOne(0.1)); // the change of step 1 is hidden
        CHECK(stepValuesAt(pattern, pass + 0.375) == knobOne(0.1));
    }
}

TEST_CASE("The search for the last active step goes back through 8 cycles") {
    Part part = makePart(1, {});
    part.steps = 12;
    part.stepSettings = {withValue(4, 0.7, ratio(1, 8))};
    auto pattern = buildPattern(part, {}, 1);
    for (int step = 0; step < 40 * 12; ++step) {
        CAPTURE(step);
        CHECK(stepValuesAt(pattern, step * 0.25) == (step < 4 ? StepValues{} : knobOne(0.7)));
    }
    part.stepSettings = {withValue(4, 0.7, firstCycle())};
    pattern = buildPattern(part, {}, 1);
    CHECK(stepValuesAt(pattern, 1.0) == knobOne(0.7));
    CHECK(stepValuesAt(pattern, 8 * 3.0 + 0.999) == knobOne(0.7));
    CHECK(stepValuesAt(pattern, 8 * 3.0 + 1.0) == StepValues{});
    CHECK(stepValuesAt(pattern, 1000.0) == StepValues{});
}

TEST_CASE("The step values at each position are those of continuous playback") { // H2
    std::mt19937 random(29);
    for (int run = 0; run < 30; ++run) {
        CAPTURE(run);
        Part part = makePart(4, {});
        const int steps = 1 + static_cast<int>(random() % 40);
        part.steps = steps;
        struct Active {
            double position; // in steps, from the start of the cycle
            StepValues values;
            std::optional<StepCondition> condition;
            int step;
        };
        std::vector<Active> all;
        for (int step = 0; step < steps; ++step) {
            const bool hasNote = random() % 3 == 0;
            const bool isMuted = random() % 5 == 0;
            if (hasNote)
                part.notes.push_back(note(step * 0.25));
            if (isMuted)
                part.mutedSteps.push_back(step);
            StepSettings settings = settingsOf(step, (static_cast<int>(random() % 9) - 4) / 8.0);
            const std::array<std::optional<StepCondition>, 5> conditions{
                std::nullopt, probability(30), ratio(2, 6), ratio(1, 3, true), firstCycle()};
            settings.condition = conditions[random() % conditions.size()];
            if (random() % 3 == 0)
                settings.values[0] = step + 1.0;
            if (!settings.isEmpty())
                part.stepSettings.push_back(settings);
            if (!isMuted && (hasNote || settings.values[0]))
                all.push_back({step + settings.shift, valuesOf(settings), settings.condition, step});
        }
        // Continuous playback: each step replaces the values. They end after 8 cycles without a step.
        struct State {
            double position;
            StepValues values;
        };
        std::vector<State> states;
        const bool hasValues =
            std::any_of(all.begin(), all.end(), [](const Active& a) { return a.values.mask != 0; });
        std::size_t inactive = 0;
        StepValues now;
        for (int cycle = 0; cycle < 21 && hasValues; ++cycle)
            for (const Active& active : all) {
                if (!active.condition || isTrue(*active.condition, 6, active.step, cycle)) {
                    now = active.values;
                    inactive = 0;
                } else if (++inactive >= 8 * all.size()) {
                    now = {};
                }
                states.push_back({cycle * steps + active.position, now});
            }
        const auto pattern = buildPattern(part, {}, 4, 6);
        for (int step = 0; step < 20 * steps; ++step) {
            StepValues expected;
            for (const State& state : states)
                if (state.position <= step)
                    expected = state.values;
            CAPTURE(step);
            REQUIRE(stepValuesAt(pattern, step * 0.25) == expected);
        }
    }
}
