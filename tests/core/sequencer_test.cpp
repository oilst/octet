#include "octet/core/Sequencer.h"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

using namespace octet;

namespace {

Note note(double start, int pitch = 60, double duration = 0.25) {
    return {start, duration, pitch, 0.8};
}

Part makePart(int bars, std::vector<Note> notes) {
    Part part;
    part.bars = bars;
    part.notes = std::move(notes);
    return part;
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

TEST_CASE("A part that is shorter than the loop repeats") { // T6
    const auto pattern = buildPattern(makePart(1, {note(0.0), note(2.5)}), {}, 4);
    CHECK(pattern.loopBeats == 16.0);
    CHECK(beats(pattern) == std::vector<double>{0.0, 2.5, 4.0, 6.5, 8.0, 10.5, 12.0, 14.5});
}

TEST_CASE("A part that is longer than the loop is cut") { // T6
    const auto pattern =
        buildPattern(makePart(4, {note(0.0, 60, 16.0), note(3.75), note(4.0), note(12.0)}), {}, 1);
    CHECK(pattern.loopBeats == 4.0);
    CHECK(beats(pattern) == std::vector<double>{0.0, 3.75});
    CHECK(pattern.events[0].durationBeats == 4.0);
    CHECK(pattern.events[1].durationBeats == 0.25);
}

TEST_CASE("A part with the length of the loop keeps its notes") {
    const auto pattern = buildPattern(makePart(2, {note(0.0, 60, 9.0), note(7.9)}), {}, 2);
    CHECK(beats(pattern) == std::vector<double>{0.0, 7.9});
    CHECK(pattern.events[0].durationBeats == 9.0);
}

TEST_CASE("Muted steps do not play in any repeat") { // T8
    auto part = makePart(1, {note(0.0), note(0.2499999), note(0.49), note(1.0), note(1.1), note(3.99)});
    part.mutedSteps = {1, 4, 15};
    CHECK(beats(buildPattern(part, {}, 2)) == std::vector<double>{0.0, 4.0});
    part.mutedSteps = {};
    CHECK(buildPattern(part, {}, 2).events.size() == 12);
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
    CHECK(beats(pattern) == std::vector<double>{1.0, 1.0, 2.0, 5.0, 5.0, 6.0});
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
