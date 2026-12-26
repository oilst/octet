// Proves that playback does not use the system allocator and does not lock (H7).
#include "../../backends/csound/src/ReferenceText.h"
#include "AllocationWatch.h"
#include "KnobPageParts.h"
#include "LockWatch.h"
#include "ModuleParts.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <cstdlib>
#include <span>

using namespace octet;
using namespace octet::test;

namespace {

struct Player {
    explicit Player(Instrument& target) : instrument(target) {}

    void play(std::span<const NoteEvent> notes) {
        block.notes = notes;
        block.left = left.data();
        block.right = right.data();
        block.numSamples = static_cast<int>(left.size());
        const AllocationWatch watch;
        instrument.render(block);
    }

    Instrument& instrument;
    RenderBlock block{};
    std::array<float, 256> left{};
    std::array<float, 256> right{};
};

/// Plays 20 bars: 5 bars of normal playback, then with knob moves, tempo changes and more and more notes.
void requireNoAllocation(const Part& part) {
    const auto instrument = load(part);
    REQUIRE(instrument);
    Player player(*instrument);
    player.block.knobs = startValues(part);

    constexpr int kBeats = 20 * 4;
    std::vector<NoteEvent> notes;
    notes.reserve(256);
    double beat = 0.0;
    std::size_t next = 0;
    int calls = 0;
    for (int i = 0; beat < kBeats; ++i) {
        const double phase = beat / kBeats;
        // The first quarter is normal playback. Then the knobs, the tempo and the notes change.
        player.block.tempo = phase < 0.25 ? 120.0 : 60.0 + 180.0 * std::abs(std::sin(phase * 30.0));
        if (phase >= 0.25)
            for (std::size_t knob = 0; knob < part.knobs.size(); ++knob)
                player.block.knobs[knob] =
                    part.knobs[knob].fromNormalised(0.5 + 0.5 * std::sin(i * 0.05 * (knob + 1.0)));
        const double samplesPerBeat = 60.0 / player.block.tempo * 48000.0;
        const double endBeat = beat + 256.0 / samplesPerBeat;
        notes.clear();
        const auto startOf = [&](std::size_t index) {
            const std::size_t count = part.notes.size();
            const auto repeats = static_cast<double>(index / count);
            return part.notes[index % count].start + repeats * part.lengthInBeats();
        };
        for (; startOf(next) < endBeat; ++next) {
            const Note& note = part.notes[next % part.notes.size()];
            const auto sample = static_cast<int>((startOf(next) - beat) * samplesPerBeat);
            const int offset = std::clamp(sample, 0, 255);
            notes.push_back({offset, note.pitch, static_cast<float>(note.velocity),
                             note.duration * 60.0 / player.block.tempo});
        }
        if (phase >= 0.5) // each block has more notes at pitches that the part does not contain
            for (int extra = 0; extra < (phase >= 0.75 ? 24 : 2); ++extra)
                notes.push_back({255, 24 + (i * 7 + extra * 5) % 80, 0.7F, 0.05 + extra * 0.2});
        player.play(notes);
        calls += AllocationWatch::calls();
        if (i % 200 == 199) {
            AllocationWatch watch;
            instrument->releaseNotes();
            watch.stop();
            calls += AllocationWatch::calls();
        }
        beat = endBeat;
    }
    CHECK(calls == 0);
    CHECK_FALSE(instrument->failed());
}

/// The examples of the app, and the code examples with a sound module (F8).
std::vector<Part> examplesAndModules() {
    std::vector<Part> parts;
    for (const TrackVersion& version : backend().examples())
        parts.push_back(version.part);
    for (const csound::Recipe& recipe : csound::techniqueExamples())
        if (recipe.usesModules)
            parts.push_back(recipe.part);
    REQUIRE(parts.size() > backend().examples().size());
    return parts;
}

} // namespace

TEST_CASE("The allocation watch sees malloc and free", "[csound][realtime]") {
    if (!AllocationWatch::kWorks)
        SKIP("This build has no hook in the system allocator.");
    AllocationWatch watch;
    void* volatile memory = std::malloc(100);
    std::free(memory);
    watch.stop();
    CHECK(AllocationWatch::calls() == 2);
}

TEST_CASE("Playback of House kit does not allocate", "[csound][realtime]") {
    requireNoAllocation(example("House kit"));
}
TEST_CASE("Playback of Disco bass does not allocate", "[csound][realtime]") {
    requireNoAllocation(example("Disco bass"));
}
TEST_CASE("Playback of Dub chords does not allocate", "[csound][realtime]") {
    requireNoAllocation(example("Dub chords"));
}
TEST_CASE("Playback of Glass bells does not allocate", "[csound][realtime]") {
    requireNoAllocation(example("Glass bells"));
}
TEST_CASE("Playback of Grain cloud does not allocate", "[csound][realtime]") {
    requireNoAllocation(example("Grain cloud"));
}
TEST_CASE("Playback of Wood harp does not allocate", "[csound][realtime]") {
    requireNoAllocation(example("Wood harp"));
}

/// In parts, because each module needs two seconds and the tests run at the same time.
template <std::size_t part, std::size_t parts>
void requireNoAllocationInModules() {
    const auto usages = moduleUsages();
    for (std::size_t i = part; i < usages.size(); i += parts) {
        INFO(usages[i].name);
        requireNoAllocation(modulePart(usages[i]));
    }
}
#define OCTET_MODULE_PART(number)                                                                             \
    TEST_CASE("Playback of the sound modules does not allocate, part " #number, "[csound][realtime]") {       \
        requireNoAllocationInModules<(number)-1, 12>();                                                       \
    }
OCTET_MODULE_PART(1) // F8
OCTET_MODULE_PART(2)
OCTET_MODULE_PART(3)
OCTET_MODULE_PART(4)
OCTET_MODULE_PART(5)
OCTET_MODULE_PART(6)
OCTET_MODULE_PART(7)
OCTET_MODULE_PART(8)
OCTET_MODULE_PART(9)
OCTET_MODULE_PART(10)
OCTET_MODULE_PART(11)
OCTET_MODULE_PART(12)

template <std::size_t part, std::size_t parts>
void requireNoAllocationInRecipes() {
    std::size_t number = 0;
    for (const csound::Recipe& recipe : csound::techniqueExamples())
        if (recipe.usesModules && number++ % parts == part) {
            INFO(recipe.part.title);
            requireNoAllocation(recipe.part);
        }
}
#define OCTET_RECIPE_PART(number)                                                                             \
    TEST_CASE("Playback of the module recipes does not allocate, part " #number, "[csound][realtime]") {      \
        requireNoAllocationInRecipes<(number)-1, 6>();                                                        \
    }
OCTET_RECIPE_PART(1)
OCTET_RECIPE_PART(2)
OCTET_RECIPE_PART(3)
OCTET_RECIPE_PART(4)
OCTET_RECIPE_PART(5)
OCTET_RECIPE_PART(6)

TEST_CASE("The first sound of a module does not allocate or lock during the playback", "[csound][realtime]") { // H7
    // The branch does not run while the part loads, so the first sound of the module is on the audio thread.
    const Part part = makeTestPart("aL = 0\nif kK1 > 0.6 then\naL syn_pluck 0.5, iFreq, 0.3, 0.5, 0.5\nendif\naR = aL");
    const auto instrument = load(part);
    REQUIRE(instrument);
    Player player(*instrument);
    player.block.knobs = {1.0, 0.5, 0.5, 0.5};
    const NoteEvent note{0, 60, 0.8F, 1.0};
    int calls = 0;
    for (int i = 0; i < 40; ++i) {
        player.play({&note, i == 0 ? 1U : 0U});
        calls += AllocationWatch::calls();
    }
    CHECK(calls == 0);
}

TEST_CASE("Playback of a part with 16 knobs does not allocate",
          "[csound][realtime][knob-pages]") { // H7, F7
    requireNoAllocation(knobPageParts().at(GENERATE(range(0U, 5U))));
}

TEST_CASE("64 voices with a step value for each of 16 knobs do not allocate and do not lock a mutex",
          "[csound][realtime][knob-pages]") { // H7, F7
    const std::size_t index = GENERATE(range(0U, 11U)); // five recipes and six examples
    const Part part = index < 5 ? knobPageParts().at(index) : backend().examples().at(index - 5).part;
    INFO(part.title);
    const auto instrument = load(part);
    REQUIRE(instrument);
    Player player(*instrument);
    player.block.knobs = startValues(part);
    std::vector<NoteEvent> chord;
    for (int i = 0; i < 64; ++i)
        chord.push_back({i * 4, 24 + i, 0.7F, 10.0});
    StepValues low;
    StepValues high;
    low.mask = high.mask = 0xFFFF;
    for (std::size_t i = 0; i < part.knobs.size(); ++i) {
        low.value[i] = part.knobs[i].min;
        high.value[i] = part.knobs[i].max;
    }
    int calls = 0;
    const LockWatch watch;
    for (int i = 0; i < 300; ++i) { // all voices sound, then dense repeats replace them
        const std::array changes{StepValueEvent{i % 256, i % 2 == 0 ? high : low}};
        player.block.stepValueEvents = changes;
        const bool hasNotes = i == 0 || i >= 150;
        player.play({chord.data(), hasNotes ? chord.size() : 0});
        player.block.stepValues = changes[0].values;
        calls += AllocationWatch::calls();
    }
    CHECK(calls == 0);
    CHECK(LockWatch::locks() == 0); // always 0 in a build without the hook
    CHECK_FALSE(instrument->failed());
}

TEST_CASE("A part without notes plays new notes without the system allocator", "[csound][realtime]") { // H7
    // The user can add any notes to an instrument that has none. "Grain cloud" needs the most memory.
    for (const TrackVersion& version : backend().examples()) {
        INFO(version.part.title);
        Part part = version.part;
        part.notes.clear();
        const auto instrument = load(part);
        REQUIRE(instrument);
        Player player(*instrument);
        player.block.knobs = startValues(part);
        std::vector<NoteEvent> chord;
        for (int i = 0; i < 64; ++i)
            chord.push_back({i * 4, 24 + i, 0.7F, 10.0});
        int calls = 0;
        for (int i = 0; i < 400; ++i) { // all voices sound, then dense repeats replace them
            player.block.stepValues = {{part.knobs[0].min, 0.0, 0.0, part.knobs[3].max}, 0b1001};
            const std::array changes{StepValueEvent{i % 256, {}}};
            player.block.stepValueEvents = changes;
            const bool hasNotes = i == 0 || i >= 200;
            player.play({chord.data(), hasNotes ? chord.size() : 0});
            calls += AllocationWatch::calls();
        }
        CHECK(calls == 0);
        CHECK_FALSE(instrument->failed());
    }
}

TEST_CASE("Playback does not allocate for code that takes new memory in each note", "[csound][realtime]") {
    // The size of the delay line depends on the pitch. The branches use opcodes that the first notes do
    // not use.
    const Part part = makeTestPart("aL = 0\n"
                                   "if iNote > 64 then\n"
                                   "a1 vco2 0.1, iFreq\n"
                                   "aL delay a1, 1 / iFreq\n"
                                   "elseif iNote > 50 then\n"
                                   "a1 wgbow 0.1, iFreq, 3, 0.127, 5, 0.01\n"
                                   "aL comb a1, 1, 2 / iFreq\n"
                                   "else\n"
                                   "i1 ftgenonce 0, 0, 1024, 20, 2, 1\n"
                                   "aL grain 0.1, iFreq, 40, 0, 0, 0.05, -1, i1, 0.1\n"
                                   "endif\n"
                                   "aR = aL");
    const auto instrument = load(part);
    REQUIRE(instrument);
    Player player(*instrument);
    int calls = 0;
    for (int i = 0; i < 4000; ++i) {
        const NoteEvent note{i % 256, 24 + (i * 7) % 90, 0.7F, 0.02 + (i % 13) * 0.05};
        player.play({&note, i % 3 == 0 ? 1U : 0U});
        calls += AllocationWatch::calls();
    }
    CHECK(calls == 0);
    CHECK_FALSE(instrument->failed());
}

TEST_CASE("An error during playback does not allocate and does not lock a mutex", "[csound][realtime]") {
    const auto part =
        GENERATE(makeTestPart("i1 ftgenonce 0, 0, 1024, 10, 1\n" // an error at the start of a note
                              "aL table a(0.5), (iK1 > 0.9 ? 9999 : i1), 1\n"
                              "aR = aL"),
                 makeTestPart("aL = 0\naR = 0", kGrainError)); // an error in a frame
    const auto instrument = load(part);
    REQUIRE(instrument);
    Player player(*instrument);
    player.block.knobs = {1.0, 0.0, 0.0, 0.0};
    const NoteEvent note{0, 60, 0.7F, 0.5};
    int calls = 0;
    const LockWatch watch;
    for (int i = 0; i < 100 && !instrument->failed(); ++i) {
        player.play({&note, 1});
        calls += AllocationWatch::calls();
    }
    CHECK(LockWatch::locks() == 0); // always 0 in a build without the hook
    CHECK(instrument->failed());
    CHECK(calls == 0);
}

TEST_CASE("Playback, release and reset do not lock a mutex", "[csound][realtime]") {
    // This test needs a Csound library with cmake/PatchCsound.cmake.
    if (!LockWatch::works())
        SKIP("This build has no hook in the mutex functions.");
    for (const Part& part : examplesAndModules()) {
        INFO(part.title);
        const auto instrument = load(part);
        REQUIRE(instrument);
        const std::vector<NoteEvent> events = eventsOf(part);
        std::array<float, 256> left{};
        std::array<float, 256> right{};
        RenderBlock block;
        block.knobs = startValues(part);
        block.left = left.data();
        block.right = right.data();
        block.numSamples = 256;
        const LockWatch watch;
        for (std::size_t i = 0; i < 500; ++i) {
            block.notes = {&events[i % events.size()], 1};
            instrument->render(block);
            if (i % 100 == 50)
                instrument->releaseNotes();
            if (i % 200 == 150)
                instrument->reset();
        }
        CHECK(LockWatch::locks() == 0);
    }
}

TEST_CASE("A reset does not allocate", "[csound][realtime]") {
    for (const Part& part : examplesAndModules()) {
        INFO(part.title);
        const auto instrument = load(part);
        REQUIRE(instrument);
        Player player(*instrument);
        player.block.knobs = startValues(part);
        const std::vector<NoteEvent> chord(20, NoteEvent{0, 60, 0.7F, 10.0});
        int calls = 0;
        for (int i = 0; i < 20; ++i) {
            player.play(chord);
            calls += AllocationWatch::calls();
            AllocationWatch watch;
            instrument->reset();
            watch.stop();
            calls += AllocationWatch::calls();
        }
        CHECK(calls == 0);
        CHECK_FALSE(instrument->failed());
    }
}

TEST_CASE("Too much memory during playback stops the instrument without the system allocator",
          "[csound][realtime]") {
    std::string voice = "aL = 0.1\naR = 0.1\n";
    for (int i = 0; i < 4; ++i)
        voice += "a1 delay aL, 1.9 + iVel * 0.1\n"; // the guard does not know the length
    const auto instrument = load(makeTestPart(voice));
    REQUIRE(instrument);
    Player player(*instrument);
    const std::vector<NoteEvent> chord(8, NoteEvent{0, 60, 0.7F, 10.0});
    int calls = 0;
    for (int i = 0; i < 10; ++i) {
        player.play(chord);
        calls += AllocationWatch::calls();
    }
    CHECK(instrument->failed());
    CHECK(calls == 0);
    CHECK(std::ranges::all_of(player.left, [](float sample) { return sample == 0.0F; }));
    // The instance is damaged after this error, so a reset does not start it again.
    instrument->reset();
    player.play(chord);
    CHECK(instrument->failed());
    CHECK(std::ranges::all_of(player.left, [](float sample) { return sample == 0.0F; }));
    CHECK(load(example("House kit")) != nullptr);
}
