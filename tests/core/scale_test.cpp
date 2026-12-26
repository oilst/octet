#include "octet/core/Scale.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <climits>

using namespace octet;

namespace {

constexpr Scale kCMinor{0, ScaleType::minor};
constexpr Scale kCMajor{0, ScaleType::major};

bool contains(const Scale& scale, int note) {
    const int step = (((note - scale.root) % 12) + 12) % 12;
    const auto steps = intervals(scale.type);
    return std::find(steps.begin(), steps.end(), step) != steps.end();
}

template <typename Function> void forEachScale(Function function) {
    for (int type = 0; type < kScaleTypeCount; ++type)
        for (int root = 0; root < 12; ++root)
            function(Scale{root, static_cast<ScaleType>(type)});
}

} // namespace

TEST_CASE("Each scale type has a unique name and correct intervals (T4)") {
    for (int i = 0; i < kScaleTypeCount; ++i) {
        const auto type = static_cast<ScaleType>(i);
        const auto steps = intervals(type);
        REQUIRE(scaleTypeFromName(name(type)) == type);
        REQUIRE(steps.front() == 0);
        REQUIRE(steps.back() < 12);
        REQUIRE(std::adjacent_find(steps.begin(), steps.end(), std::greater_equal<>()) == steps.end());
    }
    CHECK(name(ScaleType::harmonicMinor) == "harmonic minor");
    CHECK_FALSE(scaleTypeFromName("Minor"));
    CHECK_FALSE(scaleTypeFromName(""));
}

TEST_CASE("Note names wrap for any integer") {
    CHECK(noteName(0) == "C");
    CHECK(noteName(11) == "B");
    CHECK(noteName(12) == "C");
    CHECK(noteName(-1) == "B");
    CHECK(noteName(INT_MIN) == noteName(INT_MIN + 12));
    CHECK(noteName(INT_MAX) == noteName(INT_MAX - 12));
    CHECK(displayName({3, ScaleType::minorPentatonic}) == "D# minor pentatonic");
}

TEST_CASE("E flat in C minor becomes E in C major (T5)") {
    CHECK(remapNote(63, kCMinor, kCMajor) == 64);
    CHECK(remapNote(64, kCMajor, kCMinor) == 63);
    CHECK(remapNote(51, kCMinor, kCMajor) == 52);
}

TEST_CASE("The scale degree stays if both scales have the same number of notes (T5)") {
    CHECK(remapNote(60, kCMinor, kCMajor) == 60);
    CHECK(remapNote(68, kCMinor, kCMajor) == 69);
    CHECK(remapNote(70, kCMinor, kCMajor) == 71);
    // D minor to G major: the fifth A becomes the fifth D.
    CHECK(remapNote(57, {2, ScaleType::minor}, {7, ScaleType::major}) == 62);
    // The two pentatonic scales have five notes each.
    CHECK(remapNote(63, {0, ScaleType::minorPentatonic}, {0, ScaleType::majorPentatonic}) == 62);
}

TEST_CASE("A note snaps to the nearest scale note if the scales have different lengths (T5)") {
    constexpr Scale pentatonic{0, ScaleType::minorPentatonic};
    CHECK(remapNote(63, kCMinor, pentatonic) == 63);
    CHECK(remapNote(68, kCMinor, pentatonic) == 67);
    // D is two semitones from C and one semitone from E flat.
    CHECK(remapNote(62, kCMinor, pentatonic) == 63);
    // F sharp is equally near to F and G in C minor: the lower note is used.
    CHECK(remapNote(66, {0, ScaleType::blues}, kCMinor) == 65);
}

TEST_CASE("A note outside the source scale snaps to the target scale (T5)") {
    CHECK(remapNote(61, kCMinor, kCMajor) == 60);
    CHECK(remapNote(66, kCMinor, kCMajor) == 65);
}

TEST_CASE("The root moves by the shortest way, from -6 to +5 semitones") {
    for (int root = 0; root < 12; ++root) {
        const int moved = remapNote(60, kCMinor, {root, ScaleType::minor});
        CHECK(moved == 60 + (root < 6 ? root : root - 12));
    }
}

TEST_CASE("The same scale does not move a note") {
    for (int note = 0; note <= 127; ++note)
        REQUIRE(remapNote(note, kCMinor, kCMinor) == note);
}

TEST_CASE("Each remapped note is a MIDI note of the new scale") {
    int outside = 0;
    int wrong = 0;
    forEachScale([&](const Scale& from) {
        forEachScale([&](const Scale& to) {
            if (from == to)
                return;
            for (int note = 0; note <= 127; ++note) {
                const int moved = remapNote(note, from, to);
                outside += moved < 0 || moved > 127;
                // The limit to 0..127 can give a note outside the scale at the two ends.
                wrong += moved > 0 && moved < 127 && !contains(to, moved);
            }
        });
    });
    CHECK(outside == 0);
    CHECK(wrong == 0);
}

TEST_CASE("Notes that are not MIDI notes are limited") {
    CHECK(remapNote(-5, kCMinor, kCMinor) == 0);
    CHECK(remapNote(500, kCMinor, kCMinor) == 127);
    CHECK(remapNote(127, {0, ScaleType::minor}, {5, ScaleType::minor}) == 127);
    CHECK(remapNote(0, {0, ScaleType::minor}, {6, ScaleType::minor}) == 0);
}

TEST_CASE("The nearest scale note is the lower one if two are equally near (F5)") {
    const std::vector<int> expected{60, 60, 62, 63, 63, 65, 65, 67, 68, 68, 70, 70};
    for (int i = 0; i < 12; ++i)
        CHECK(nearestScaleNote(60 + i, kCMinor) == expected[static_cast<std::size_t>(i)]);
}

TEST_CASE("The nearest scale note is always a MIDI note of the scale (F5)") {
    int wrong = 0;
    forEachScale([&](const Scale& scale) {
        for (int note = -3; note <= 130; ++note) {
            const int nearest = nearestScaleNote(note, scale);
            wrong += nearest < 0 || nearest > 127 || !contains(scale, nearest);
            wrong += note >= 0 && note <= 127 && contains(scale, note) && nearest != note;
        }
    });
    CHECK(wrong == 0);
}
