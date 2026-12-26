#include "octet/core/Backend.h"
#include "octet/core/Model.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <iterator>
#include <limits>
#include <utility>

using namespace octet;
using Catch::Approx;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

Knob makeKnob(double min, double max, double value, std::string unit = {}) {
    return {"Knob", min, max, value, value, std::move(unit), false};
}

class NamedBackend : public Backend {
public:
    explicit NamedBackend(std::string id) : id_(std::move(id)) {}
    BackendInfo info() const override { return {id_, id_, "1", {}}; }
    std::string unavailableReason() const override { return {}; }
    std::string referenceText() const override { return {}; }
    std::vector<TrackVersion> examples() const override { return {}; }
    TrackCode withoutComments(const TrackCode& code) const override { return code; }
    CheckResult check(const CheckRequest&) override { return {}; }
    LoadResult load(const Part&, double, const PlaybackSettings&) override { return {}; }

private:
    std::string id_;
};

} // namespace

TEST_CASE("Only wide Hz and s knobs above zero are logarithmic") {
    CHECK(makeKnob(100, 800, 200, "Hz").isLogarithmic());
    CHECK(makeKnob(0.05, 2.5, 1, "s").isLogarithmic());
    CHECK_FALSE(makeKnob(100, 799, 200, "Hz").isLogarithmic());
    CHECK_FALSE(makeKnob(0, 800, 200, "Hz").isLogarithmic());
    CHECK_FALSE(makeKnob(0.1, 1, 0.5, "%").isLogarithmic());
}

TEST_CASE("Knob positions and values convert in both directions") {
    for (const Knob& knob :
         {makeKnob(150, 3000, 520, "Hz"), makeKnob(-12, 12, 0), makeKnob(0, 0.9, 0.45, "%")}) {
        CHECK(knob.fromNormalised(0.0) == Approx(knob.min));
        CHECK(knob.fromNormalised(1.0) == Approx(knob.max));
        for (double x = 0.0; x <= 1.0; x += 0.05)
            CHECK(knob.toNormalised(knob.fromNormalised(x)) == Approx(x).margin(1e-9));
    }
    CHECK(makeKnob(100, 10000, 100, "Hz").fromNormalised(0.5) == Approx(1000.0));
}

TEST_CASE("Knob conversion limits its input") {
    const Knob knob = makeKnob(150, 3000, 520, "Hz");
    CHECK(knob.fromNormalised(-1.0) == knob.min);
    CHECK(knob.fromNormalised(2.0) == knob.max);
    CHECK(knob.toNormalised(1.0) == 0.0);
    CHECK(knob.toNormalised(1e9) == Approx(1.0));
    CHECK(knob.fromNormalised(kNaN) == knob.min);
    CHECK(knob.toNormalised(kNaN) == 0.0);
    CHECK(makeKnob(1, 1, 1).toNormalised(1.0) == 0.0);
}

TEST_CASE("Knob values have readable text") {
    CHECK(makeKnob(150, 3000, 520, "Hz").displayValue() == "520 Hz");
    CHECK(makeKnob(150, 3000, 1200, "Hz").displayValue() == "1.2 kHz");
    CHECK(makeKnob(0.1, 20, 4.5, "Hz").displayValue() == "4.5 Hz");
    CHECK(makeKnob(0.05, 0.5, 0.16, "s").displayValue() == "160 ms");
    CHECK(makeKnob(0.05, 2.5, 1.25, "s").displayValue() == "1.25 s");
    CHECK(makeKnob(0, 1, 0.45, "%").displayValue() == "45 %");
    CHECK(makeKnob(0, 100, 45, "%").displayValue() == "45 %");
    CHECK(makeKnob(0.5, 2, 1, "x").displayValue() == "1.00 x");
    CHECK(makeKnob(0, 6, 2.4).displayValue() == "2.4");
}

TEST_CASE("The global length limits the played steps (T6)") {
    Part part;
    part.steps = 24;
    CHECK(playedSteps(part, 4) == 24);
    CHECK(playedSteps(part, 2) == 24);
    CHECK(playedSteps(part, 1) == 16);
    CHECK(part.lengthInBeats() == 6.0); // of the part, also in a shorter session
    part.steps = 128;
    CHECK(playedSteps(part, kLegacyBars) == 128);
    CHECK(playedSteps(part, 4) == 64);
    part.steps = -1;
    CHECK(playedSteps(part, 4) == 0);
}

TEST_CASE("Each note has a step") {
    Part part;
    part.bars = 1;
    const auto step = [&](double start) { return stepOf(part, {start, 0.25, 60, 0.8}); };
    CHECK(step(0.0) == 0);
    CHECK(step(0.2499999) == 1); // the step that the author meant
    CHECK(step(0.249) == 0);
    CHECK(step(1.1) == 4);
    CHECK(step(3.9999999) == 15); // starts before the end of the pages
    CHECK(step(4.0) == 16);
    CHECK(step(31.9) == 127);
    CHECK(step(1e300) > kMaxStoredSteps);
    CHECK(step(-0.1) == -1);
    CHECK(step(kNaN) == -1);
}

TEST_CASE("The number of notes is without the notes after the end") {
    Part part;
    part.steps = 12;
    part.notes = {{0.0, 1.0, 60, 0.8}, {2.75, 1.0, 60, 0.8}, {3.0, 1.0, 60, 0.8}, {20.0, 1.0, 60, 0.8}};
    part.mutedSteps = {0};
    CHECK(countNotes(part) == 2);
}

TEST_CASE("A new knob keeps the step values only if it has the same meaning") {
    Part part;
    part.knobs[1] = makeKnob(100, 800, 200, "Hz");
    StepSettings onlyValue;
    onlyValue.step = 2;
    onlyValue.values[1] = 300.0;
    StepSettings more = onlyValue;
    more.step = 5;
    more.shift = 0.25;
    more.values[0] = 0.5;
    part.stepSettings = {onlyValue, more};

    Knob knob = part.knobs[1];
    knob.value = knob.def = 700.0;
    knob.locked = true;
    replaceKnob(part, 1, knob);
    CHECK(part.knobs[1] == knob);
    CHECK(part.stepSettings == std::vector{onlyValue, more});

    SECTION("a different label") { knob.label = "Other"; }
    SECTION("a different unit") { knob.unit = "s"; }
    SECTION("a different minimum") { knob.min = 101; }
    SECTION("a different maximum") { knob.max = 799; }
    replaceKnob(part, 1, knob);
    CHECK(part.knobs[1] == knob);
    more.values[1].reset();
    CHECK(part.stepSettings == std::vector{more}); // the other step has no setting any more
}

TEST_CASE("A list has 4 or 16 knobs, and the memory is always for 16 (F7)") {
    CHECK(KnobList().size() == 4);
    CHECK(Part().knobs.size() == 4);
    for (const auto& [asked, size] : {std::pair{-1, 4U}, {0, 4U}, {4, 4U}, {5, 16U}, {16, 16U}, {99, 16U}}) {
        CAPTURE(asked);
        const KnobList knobs(asked);
        CHECK(knobs.size() == size);
        CHECK(knobs.hasPages() == (size == 16));
        CHECK(std::distance(knobs.begin(), knobs.end()) == static_cast<std::ptrdiff_t>(size));
    }
    const Knob knob = makeKnob(1, 2, 1.5);
    const KnobList two{knob, knob};
    CHECK(two.size() == 4);
    CHECK(two[1] == knob);
    CHECK(two[2] == Knob{});
    CHECK(KnobList{knob, knob, knob, knob, knob}.size() == 16);

    // The loops change only the knobs of the part. An index of 15 is safe in a list of 4.
    KnobList old;
    for (Knob& entry : old)
        entry = knob;
    CHECK(old[3] == knob);
    CHECK(old[4] == Knob{});
    CHECK(old[15] == Knob{});
}

TEST_CASE("Two lists are equal if they have the same knobs and the same size (F7)") {
    CHECK(KnobList(4) == KnobList(4));
    CHECK(KnobList(16) == KnobList(16));
    CHECK(KnobList(4) != KnobList(16));
    KnobList current(16);
    current[15].label = "Low cut";
    CHECK(current != KnobList(16));
    KnobList old(4);
    old[15].label = "Low cut"; // the list does not have this place
    CHECK(old == KnobList(4));
}

TEST_CASE("The place of a knob gives its knob page (F7)") {
    for (int knob = 0; knob < kKnobCount; ++knob)
        CHECK(static_cast<int>(pageOfKnob(knob)) == knob / 4);
    CHECK(name(pageOfKnob(3)) == "Texture");
    CHECK(name(pageOfKnob(4)) == "Shape");
    CHECK(name(pageOfKnob(11)) == "Effects");
    CHECK(name(pageOfKnob(15)) == "Filter");
}

TEST_CASE("A new knob at a place that the part does not have changes nothing (F7)") {
    Part part;
    const Part before = part;
    replaceKnob(part, 4, makeKnob(1, 2, 1.5));
    replaceKnob(part, 15, makeKnob(1, 2, 1.5));
    CHECK(part == before);
    CHECK(part.knobs[4] == Knob{});
    part.knobs = KnobList(16);
    replaceKnob(part, 15, makeKnob(1, 2, 1.5));
    CHECK(part.knobs[15] == makeKnob(1, 2, 1.5));
}

TEST_CASE("A length has a text in bars or in steps") {
    CHECK(displayLength(16) == "1 bar");
    CHECK(displayLength(64) == "4 bars");
    CHECK(displayLength(12) == "12 steps");
    CHECK(displayLength(1) == "1 step");
}

TEST_CASE("A new part has the global length, but 4 bars at most") {
    Session session;
    for (const int bars : {1, 2, 3, 4}) {
        session.bars = bars;
        CHECK(newPartBars(session) == bars);
    }
    session.bars = kLegacyBars;
    CHECK(newPartBars(session) == 4);
}

TEST_CASE("codeSection finds a section or gives an empty text") {
    const TrackCode code{{"voice", "a"}, {"fx", "b"}};
    CHECK(codeSection(code, "fx") == "b");
    CHECK(codeSection(code, "other").empty());
    CHECK(codeSection({}, "voice").empty());
}

TEST_CASE("The current version is null if the index is out of range") {
    Track track;
    CHECK(track.current() == nullptr);
    track.versions.resize(2);
    track.versions[1].number = 2;
    track.currentVersion = 1;
    REQUIRE(track.current() != nullptr);
    CHECK(track.current()->number == 2);
    track.currentVersion = 2;
    CHECK(track.current() == nullptr);
}

TEST_CASE("A track is audible as in the mixer: mute, solo and volume 0 (F2)") {
    Session session = makeNewSession("csound"); // the first track is empty
    session.tracks.resize(3);
    const auto audible = [&] {
        std::vector<bool> result;
        for (const Track& track : session.tracks)
            result.push_back(isAudible(session, track));
        return result;
    };
    CHECK(audible() == std::vector<bool>{true, true, true});
    session.tracks[1].volume = 0.0;
    CHECK(audible() == std::vector<bool>{true, false, true});
    session.tracks[1].volume = 0.001;
    session.tracks[2].mute = true;
    CHECK(audible() == std::vector<bool>{true, true, false});
    session.tracks[2].solo = true; // a muted track with solo silences all tracks
    CHECK(audible() == std::vector<bool>{false, false, false});
    session.tracks[1].solo = true;
    CHECK(audible() == std::vector<bool>{false, true, false});
    session.tracks[1].solo = session.tracks[2].solo = false;
    session.tracks[0].solo = true;
    CHECK(audible() == std::vector<bool>{true, false, false});
}

TEST_CASE("Nobody examined the texts of an imported version or of a preset (G2)") {
    TrackVersion version;
    for (const auto& [origin, isExamined] :
         {std::pair(VersionOrigin::example, true), std::pair(VersionOrigin::imported, false),
          std::pair(VersionOrigin::preset, false),
          std::pair(VersionOrigin::generated, true), std::pair(VersionOrigin::repaired, true)}) {
        version.origin = origin;
        CHECK(hasExaminedText(version) == isExamined);
    }
}

TEST_CASE("Adapt needs a version of the backend of the session (F4)") {
    Session session = makeNewSession("one");
    Track& track = session.tracks.front();
    track.adapt = true;
    CHECK_FALSE(canAdapt(session, track)); // no version
    CHECK_FALSE(isAdaptOn(session, track));

    track.versions.emplace_back().backendId = "two";
    track.currentVersion = 0;
    CHECK_FALSE(canAdapt(session, track));
    CHECK_FALSE(isAdaptOn(session, track));

    track.versions.front().backendId = "one"; // also for an example
    CHECK(canAdapt(session, track));
    CHECK(isAdaptOn(session, track));
    track.adapt = false;
    CHECK(canAdapt(session, track));
    CHECK_FALSE(isAdaptOn(session, track));
    track.adapt.reset();
    CHECK(canAdapt(session, track));
    CHECK_FALSE(isAdaptOn(session, track));

    track.adapt = true;
    track.currentVersion = -1; // the backend changed (S3)
    CHECK_FALSE(canAdapt(session, track));
}

TEST_CASE("A new session has one empty track (T1)") {
    const Session session = makeNewSession("csound");
    REQUIRE(session.tracks.size() == 1);
    CHECK(session.backendId == "csound");
    CHECK(session.tracks[0].current() == nullptr);
    CHECK(session.tracks[0].id != 0);
    CHECK(session.nextTrackId > session.tracks[0].id);
    CHECK(session.find(session.tracks[0].id) == &session.tracks[0]);
    CHECK(session.find(999) == nullptr);
}

TEST_CASE("freeSlot gives the lowest free slot") {
    Session session;
    CHECK(session.freeSlot() == 0);
    for (int slot = 0; slot < kMaxTracks; ++slot) {
        Track track;
        track.slot = kMaxTracks - 1 - slot;
        session.tracks.push_back(track);
    }
    CHECK(session.freeSlot() == -1);
    session.tracks.erase(session.tracks.begin() + 3); // slot 12
    session.tracks.erase(session.tracks.begin());     // slot 15
    CHECK(session.freeSlot() == 12);
}

TEST_CASE("The registry finds backends by id and keeps their order (S5, S6)") {
    BackendRegistry registry;
    CHECK(registry.all().empty());
    CHECK(registry.find("a") == nullptr);
    registry.add(std::make_unique<NamedBackend>("b"));
    registry.add(std::make_unique<NamedBackend>("a"));
    REQUIRE(registry.all().size() == 2);
    CHECK(registry.all()[0]->info().id == "b");
    CHECK(registry.find("a") == registry.all()[1]);
    CHECK(registry.find("missing") == nullptr);
}

TEST_CASE("The registry ignores a null backend and a second backend with the same id") {
    BackendRegistry registry;
    registry.add(std::make_unique<NamedBackend>("a"));
    Backend* const first = registry.find("a");
    registry.add(std::make_unique<NamedBackend>("a"));
    registry.add(nullptr);
    CHECK(registry.all().size() == 1);
    CHECK(registry.find("a") == first);
}
