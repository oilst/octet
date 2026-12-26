#include "SixteenKnobs.h"
#include "octet/core/PartJson.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>
#include <random>

using namespace octet;
using namespace octet::test;
using Json = nlohmann::json;

namespace {

Json makeTrack() {
    return Json::parse(R"({
        "title": "Disco bass", "pitched": true, "voice": "aL = 0\naR = 0", "fx": "aL = aL * 0.5",
        "notes": [{"t": 0, "dur": 0.5, "note": 48, "vel": 0.9},
                  {"t": 1.5, "dur": 0.25, "note": 51, "vel": 0.7}],
        "knobs": [{"label": "Cutoff", "min": 150, "max": 3000, "value": 520, "unit": "Hz"},
                  {"label": "Reso", "min": 0, "max": 0.9, "value": 0.45, "unit": "%"},
                  {"label": "Decay", "min": 0.05, "max": 0.5, "value": 0.16, "unit": "s"},
                  {"label": "Drive", "min": 0, "max": 1, "value": 0.25, "unit": "%"}]})");
}

/// The track with 16 knobs, as the text of "Copy track" has them (F7).
Json makeTrack16() {
    Json track = makeTrack();
    track["knobs"] = Json::array();
    for (const Knob& knob : makeSixteenKnobs())
        track["knobs"].push_back({{"label", knob.label},
                                  {"min", knob.min},
                                  {"max", knob.max},
                                  {"def", knob.def},
                                  {"value", knob.value},
                                  {"unit", knob.unit.empty() ? "none" : knob.unit}});
    return track;
}

/// The same knobs as an object with four knob pages.
Json makeTrackWithPages() {
    Json track = makeTrack16();
    const Json list = std::exchange(track["knobs"], Json::object());
    std::size_t index = 0;
    for (const char* page : {"texture", "shape", "effects", "filter"})
        for (const char* knob : {"knob1", "knob2", "knob3", "knob4"})
            track["knobs"][page][knob] = list[index++];
    return track;
}

Part parseValid(const Json& track, const PartImportOptions& options = {}) {
    const auto result = parsePart(track.dump(), options);
    INFO(result.error);
    REQUIRE(result.part);
    CHECK(result.error.empty());
    return *result.part;
}

Part parseWith(const char* member, const Json& value, const PartImportOptions& options = {}) {
    Json track = makeTrack();
    track[member] = value;
    return parseValid(track, options);
}

/// Puts the members into the first knob, which is complete and has the range 0 to 1.
Knob parseKnob(const Json& members) {
    Json track = makeTrack();
    Json& knob = track["knobs"][0];
    knob = {{"label", "Knob"}, {"min", 0}, {"max", 1}, {"value", 0.5}};
    knob.update(members);
    return parseValid(track).knobs[0];
}

void requireFailure(std::string_view text) {
    const auto result = parsePart(text);
    REQUIRE_FALSE(result.part);
    REQUIRE_FALSE(result.error.empty());
}

bool settingsAreSafe(const Part& part) {
    int last = -1;
    for (const StepSettings& s : part.stepSettings) {
        bool safe = s.step > last && s.step < kMaxStoredSteps && !s.isEmpty() && std::abs(s.shift) <= 0.5;
        if (s.retrig)
            safe = safe && s.retrig->length >= 1 && s.retrig->length <= kMaxSteps &&
                   std::abs(s.retrig->fade) <= 1.0;
        if (const auto& c = s.condition)
            safe = safe && c->percent >= 1 && c->percent <= 99 && c->a >= 1 && c->a <= c->b && c->b >= 2 &&
                   c->b <= 8;
        for (std::size_t i = 0; i < part.knobs.size(); ++i)
            if (s.values[i])
                safe = safe && *s.values[i] >= part.knobs[i].min && *s.values[i] <= part.knobs[i].max;
        if (!safe)
            return false;
        last = s.step;
    }
    return true;
}

StepSettings randomSettings(std::mt19937_64& random, int step, const KnobList& knobs) {
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    const auto oneOf = [&](int count) { return static_cast<int>(random() % static_cast<unsigned>(count)); };
    StepSettings settings;
    settings.step = step;
    if (oneOf(2) == 0)
        settings.shift = unit(random) - 0.5;
    if (oneOf(2) == 0)
        settings.retrig = {kRetrigRates[random() % kRetrigRates.size()], 1 + oneOf(kMaxSteps),
                           oneOf(3) == 0 ? 0.0 : 2.0 * unit(random) - 1.0};
    if (oneOf(2) == 0) {
        StepCondition condition;
        condition.kind = static_cast<StepCondition::Kind>(oneOf(3));
        if (condition.kind == StepCondition::Kind::probability)
            condition.percent = 1 + oneOf(99);
        if (condition.kind == StepCondition::Kind::ratio) {
            condition.b = 2 + oneOf(7);
            condition.a = 1 + oneOf(condition.b);
        }
        condition.inverted = oneOf(2) == 0;
        settings.condition = condition;
    }
    for (std::size_t i = 0; i < knobs.size(); ++i)
        if (oneOf(3) == 0)
            settings.values[i] = knobs[i].fromNormalised(unit(random));
    if (settings.isEmpty())
        settings.shift = 0.5;
    return settings;
}

/// The properties that the audio engine trusts.
bool isSafe(const Part& part) {
    const auto noteIsSafe = [&](const Note& n) {
        return n.start >= 0.0 && n.start < 32.0 && n.duration >= 0.02 && n.duration <= 32.0 &&
               n.pitch >= 0 && n.pitch <= 127 && n.velocity >= 0.05 && n.velocity <= 1.0;
    };
    const auto knobIsSafe = [](const Knob& k) {
        bool safe = std::isfinite(k.min) && std::isfinite(k.max) && k.min < k.max && k.def >= k.min &&
                    k.def <= k.max && k.value >= k.min && k.value <= k.max;
        for (const double x : {0.0, 0.5, 1.0})
            safe = safe && std::isfinite(k.fromNormalised(x)) && std::isfinite(k.toNormalised(k.value));
        return safe;
    };
    const auto& steps = part.mutedSteps;
    return !part.notes.empty() && part.notes.size() <= 400 &&
           std::all_of(part.notes.begin(), part.notes.end(), noteIsSafe) &&
           std::is_sorted(part.notes.begin(), part.notes.end(),
                          [](const Note& a, const Note& b) { return a.start < b.start; }) &&
           std::all_of(part.knobs.begin(), part.knobs.end(), knobIsSafe) &&
           std::adjacent_find(steps.begin(), steps.end(), std::greater_equal<>()) == steps.end() &&
           (steps.empty() || (steps.front() >= 0 && steps.back() < kMaxStoredSteps)) &&
           part.steps >= 1 && part.steps <= part.bars * kStepsPerBar && settingsAreSafe(part) &&
           part.gain >= kMinPartGain && part.gain <= kMaxPartGain;
}

} // namespace

TEST_CASE("A model answer becomes a part") {
    const Part part = parseValid(makeTrack());
    CHECK(part.title == "Disco bass");
    CHECK(part.pitched);
    CHECK(part.bars == 4);
    CHECK(part.steps == 64);
    CHECK(codeSection(part.code, "voice") == "aL = 0\naR = 0");
    CHECK(codeSection(part.code, "fx") == "aL = aL * 0.5");
    REQUIRE(part.notes.size() == 2);
    CHECK(part.notes[0] == Note{0.0, 0.5, 48, 0.9});
    CHECK(part.knobs[0] == Knob{"Cutoff", 150, 3000, 520, 520, "Hz", false});
    CHECK(part.mutedSteps.empty());
    CHECK(isSafe(part));
}

TEST_CASE("Text around the JSON object is ignored") {
    const std::string json = makeTrack().dump();
    CHECK(parsePart("Here is the track:\n```json\n" + json + "\n```\nEnjoy it.").part);
    CHECK(parsePart("caf\xE9 " + json + " \xFF").part);
}

TEST_CASE("Text that is not a track fails with a message") {
    for (const char* text :
         {"", "no JSON", "}{", "[1, 2]", "{", "{}", "null", "{\"voice\": }", "{\"voice\": NaN}"})
        requireFailure(text);
    Json track = makeTrack();
    track["voice"] = " \n\t ";
    requireFailure(track.dump());
    track["voice"] = 5;
    requireFailure(track.dump());
    track = makeTrack();
    track["notes"] = Json::array();
    requireFailure(track.dump());
    track["notes"] = "C E G";
    requireFailure(track.dump());
}

TEST_CASE("A JSON error message has the line number") {
    const auto result = parsePart("Text\n{\n\"title\": \"x\",\n\"voice\" 5\n}");
    CHECK(result.error.find("line 4") != std::string::npos);
}

TEST_CASE("Bad notes are removed, and numbers go into their ranges") {
    const Json notes = Json::parse(R"([
        {"t": 15.99, "dur": 100, "note": 127, "vel": 7}, {"t": 16, "note": 60}, {"t": -0.1, "note": 60},
        {"t": 2, "note": 128}, {"t": 2, "note": -1}, {"t": "2", "note": 60}, {"t": 2}, 5, null, [], {},
        {"t": 1, "dur": -1, "note": 59.6, "vel": 0}, {"t": 1, "note": 36}, {"t": 1e300, "note": 1e300}])");
    Json track = makeTrack();
    track["notes"] = notes;
    track["bars"] = 4;
    const Part part = parseValid(track);
    REQUIRE(part.notes.size() == 3);
    CHECK(part.notes[0] == Note{1.0, 0.02, 60, 0.05});
    CHECK(part.notes[1] == Note{1.0, 0.25, 36, 0.8});
    CHECK(part.notes[2] == Note{15.99, 32.0, 127, 1.0});
}

TEST_CASE("Notes must be inside the bars of the part") {
    Json track = makeTrack();
    track["notes"] = Json::parse(
        R"([{"t": 3.9, "note": 60}, {"t": 4, "note": 60}, {"t": 31, "note": 60}, {"t": 32, "note": 60}])");
    for (const auto& [bars, notes] : {std::pair{1, 1}, {2, 2}, {3, 2}, {4, 2}, {8, 3}}) {
        track["bars"] = bars;
        const auto result = parsePart(track.dump());
        REQUIRE(result.part);
        CHECK(result.part->bars == bars);
        CHECK(result.part->steps == bars * 16);
        CHECK(static_cast<int>(result.part->notes.size()) == notes);
        CHECK(result.removedNotes == 4 - notes);
    }
}

TEST_CASE("Without \"bars\" the part is long enough for all its notes (T6)") {
    const auto barsFor = [](double lastStart, int defaultBars) {
        Json track = makeTrack();
        track["notes"] = {
            {{"t", lastStart}, {"note", 60}}, {{"t", 0}, {"note", 60}}, {{"t", 16}, {"note", 60}}};
        PartImportOptions options;
        options.defaultBars = defaultBars;
        const auto result = parsePart(track.dump(), options);
        REQUIRE(result.part);
        CHECK(result.part->notes.size() == 2);
        CHECK(result.removedNotes == 1); // no new part has the note at beat 16
        track["bars"] = 5;               // the same as no value
        CHECK(parsePart(track.dump(), options).part == result.part);
        return result.part->bars;
    };
    CHECK(barsFor(3.99, 1) == 1);
    CHECK(barsFor(4.0, 1) == 2);
    CHECK(barsFor(8.0, 1) == 3);
    CHECK(barsFor(12.0, 1) == 4);
    CHECK(barsFor(15.9, 2) == 4);
    CHECK(barsFor(1.0, 2) == 2); // not shorter than the session
    CHECK(barsFor(5.0, 8) == 4); // only an old session has 8 bars
}

TEST_CASE("Each lost note counts, also after the longest part (T6)") {
    Json track = makeTrack();
    PartImportOptions options;
    options.defaultBars = 1;
    const auto import = [&](std::initializer_list<double> starts) {
        track["notes"] = Json::array();
        for (const double start : starts)
            track["notes"].push_back({{"t", start}, {"note", 60}});
        return parsePart(track.dump(), options);
    };
    track.erase("bars");
    const auto withoutBars = import({0, 33, 40});
    REQUIRE(withoutBars.part);
    CHECK(withoutBars.part->bars == 1);
    CHECK(withoutBars.part->notes.size() == 1);
    CHECK(withoutBars.removedNotes == 2);
    track["bars"] = 4;
    const auto withBars = import({0, 20, 40});
    REQUIRE(withBars.part);
    CHECK(withBars.part->notes.size() == 1);
    CHECK(withBars.removedNotes == 2);
    CHECK(withBars.lastBar == withBars.part->bars);
    CHECK(import({0, 15.9}).removedNotes == 0);
}

TEST_CASE("A part has at most 400 notes") {
    Json notes = Json::array();
    for (int i = 0; i < 1000; ++i)
        notes.push_back({{"t", 0}, {"note", 60}});
    CHECK(parseWith("notes", notes).notes.size() == 400);
}

TEST_CASE("The result tells if the text has more than 400 notes") {
    for (const int count : {400, 401}) {
        Json track = makeTrack();
        track["notes"] = Json::array();
        for (int i = 0; i < count; ++i)
            track["notes"].push_back({{"t", 0}, {"note", 60}});
        const auto result = parsePart(track.dump());
        REQUIRE(result.part);
        CHECK(result.part->notes.size() == 400);
        CHECK(result.hasTooManyNotes == (count > 400));
        CHECK(result.removedNotes == 0);
    }
}

TEST_CASE("Texts are cut at their limits") {
    CHECK(codeSection(parseWith("voice", std::string(9000, 'v')).code, "voice").size() == 8000);
    CHECK(codeSection(parseWith("fx", std::string(9000, 'f')).code, "fx").size() == 6000);
    CHECK(parseWith("title", "123456789012345678X").title == "123456789012345678");
    const Knob knob = parseKnob({{"label", "123456789012X"}, {"unit", "semi"}});
    CHECK(knob.label == "123456789012");
    CHECK(knob.unit == "sem");
    CHECK(parseKnob({{"label", "A"}, {"unit", "none"}}).unit.empty());
}

TEST_CASE("Texts are cut between characters") {
    std::string title;
    for (int i = 0; i < 20; ++i)
        title += "\xF0\x9D\x84\x9E"; // a character with four bytes
    CHECK(parseWith("title", title).title == title.substr(0, 18 * 4));
    std::string label = "ab";
    for (int i = 0; i < 10; ++i)
        label += "\xC3\xA9"; // two bytes
    CHECK(parseKnob({{"label", label + "X"}}).label == label);
}

TEST_CASE("Missing and bad optional members get defaults") {
    PartImportOptions options;
    options.defaultBars = 2;
    options.defaultScale = {5, ScaleType::dorian};
    Json track = makeTrack();
    track.erase("title");
    track.erase("fx");
    track["knobs"][2] = {{"label", ""}, {"min", 0}, {"max", 1}, {"value", 0.5}};
    const Part part = parseValid(track, options);
    CHECK(part.title == "Track");
    CHECK(part.bars == 2);
    CHECK(part.scale == options.defaultScale);
    CHECK(codeSection(part.code, "fx").empty());
    CHECK(part.knobs[2] == Knob{"Knob 3", 0, 1, 0.5, 0.5, "", false});

    track["bars"] = 5;
    track["key"] = {{"root", 1.5}, {"mode", "minor"}};
    track["title"] = 5;
    track["gain"] = "loud";
    CHECK(parseValid(track, options) == part);
    options.defaultBars = 77;
    CHECK(parseValid(track, options).bars == 4);
}

TEST_CASE("Text without the pitched flag or without complete knobs is not a track (G4)") {
    const auto errorWith = [](auto change) {
        Json track = makeTrack();
        change(track);
        const auto result = parsePart(track.dump());
        CHECK_FALSE(result.part);
        return result.error;
    };
    // Without the flag, a change of the scale moves the notes of a drum part (T5).
    CHECK(errorWith([](Json& t) { t.erase("pitched"); }).find("\"pitched\"") != std::string::npos);
    CHECK(errorWith([](Json& t) { t["pitched"] = "false"; }).find("\"pitched\"") != std::string::npos);

    const std::string wrongNumber = "The member \"knobs\" must be a list of 4 or 16 knobs.";
    CHECK(errorWith([](Json& t) { t.erase("knobs"); }) == wrongNumber);
    CHECK(errorWith([](Json& t) { t["knobs"] = "none"; }) == wrongNumber);
    CHECK(errorWith([](Json& t) { t["knobs"][1] = 7; }).find("Knob 2") != std::string::npos);
    for (const char* key : {"label", "min", "max", "value"}) {
        CHECK(errorWith([&](Json& t) { t["knobs"][2].erase(key); }).find("Knob 3") != std::string::npos);
        CHECK(errorWith([&](Json& t) { t["knobs"][2][key] = nullptr; }).find("Knob 3") != std::string::npos);
    }
}

TEST_CASE("A pasted part has 4 or 16 knobs and no other number (G4, F7)") {
    const Json knobs = makeTrack16()["knobs"];
    for (std::size_t count = 0; count <= 20; ++count) {
        CAPTURE(count);
        Json track = makeTrack();
        track["knobs"] = Json::array();
        for (std::size_t i = 0; i < count; ++i)
            track["knobs"].push_back(knobs[i % knobs.size()]);
        const auto result = parsePart(track.dump());
        if (count == 4 || count == 16) {
            REQUIRE(result.part);
            CHECK(result.part->knobs.size() == count);
        } else {
            CHECK_FALSE(result.part);
            CHECK(result.error == "The member \"knobs\" must be a list of 4 or 16 knobs.");
        }
    }
}

TEST_CASE("A part with 16 knobs loses nothing in its text (F7)") {
    Part part = parseValid(makeTrack16());
    CHECK(part.knobs == makeSixteenKnobs());
    part.knobs[13].locked = true;
    for (int step = 0; step < kKnobCount; ++step) { // each knob has a value on its own step
        const auto knob = static_cast<std::size_t>(step);
        part.stepSettings.push_back(makeStepValue(step, knob, part.knobs[knob].fromNormalised(0.7)));
    }
    const std::string text = writePart(part, "");
    CHECK(parsePart(text).part == part);
    const Json json = Json::parse(text);
    CHECK(json["knobs"].size() == 16);
    CHECK(json["stepSettings"][15]["values"].size() == 16);
    CHECK(json["stepSettings"][15]["values"][15] == *part.stepSettings[15].values[15]);
}

TEST_CASE("The list of step values can be shorter or longer than the list of the knobs (F7)") {
    const auto valuesOf = [](Json track, std::size_t count) {
        Json values = Json::array();
        for (std::size_t i = 0; i < count; ++i)
            values.push_back(0.5);
        track["stepSettings"] = {{{"step", 1}, {"values", values}}};
        const Part part = parseValid(track);
        const auto& all = part.stepSettings.at(0).values;
        return std::count_if(all.begin(), all.end(), [](const auto& value) { return value.has_value(); });
    };
    CHECK(valuesOf(makeTrack(), 16) == 4);
    CHECK(valuesOf(makeTrack16(), 4) == 4);
    CHECK(valuesOf(makeTrack16(), 16) == 16);
    CHECK(valuesOf(makeTrack16(), 40) == 16);
}

TEST_CASE("The knobs of a pasted part can be an object with four knob pages (F7)") {
    const Part expected = parseValid(makeTrack16());
    CHECK(parseValid(makeTrackWithPages()) == expected);
    CHECK(expected.knobs[1].unit.empty()); // the text has "none"

    // The names of the members count, and not their order. Unknown members do not count.
    std::string text = makeTrackWithPages().dump();
    const auto rename = [&](const std::string& from, const std::string& to) {
        for (auto at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
            text.replace(at, from.size(), to);
    };
    const Json pages = makeTrackWithPages()["knobs"];
    std::string reversed = "{\"other\":1";
    for (const char* page : {"filter", "effects", "shape", "texture"}) {
        reversed += ",\"" + std::string(page) + "\":{\"knob5\":7";
        for (const char* knob : {"knob4", "knob3", "knob2", "knob1"})
            reversed += ",\"" + std::string(knob) + "\":" + pages[page][knob].dump();
        reversed += "}";
    }
    rename(pages.dump(), reversed + "}");
    REQUIRE(text.find("knob5") != std::string::npos);
    CHECK(parsePart(text).part == expected);
}

TEST_CASE("Each problem with 16 knobs has its text (G4, F7)") {
    const auto errorWith = [](Json track, auto change) {
        change(track["knobs"]);
        const auto result = parsePart(track.dump());
        CHECK_FALSE(result.part);
        return result.error;
    };
    const auto withPages = [&](auto change) { return errorWith(makeTrackWithPages(), change); };
    CHECK(withPages([](Json& k) { k.erase("filter"); }) ==
          "The member \"knobs\" has no knob page \"filter\".");
    CHECK(withPages([](Json& k) { k["shape"] = nullptr; }) ==
          "The member \"knobs\" has no knob page \"shape\".");
    // A model can write the four knobs of a page as a list. The page is not missing then.
    const Json list = makeTrack()["knobs"];
    CHECK(withPages([&](Json& k) { k["shape"] = list; }) ==
          "The knob page \"shape\" of \"knobs\" must be an object with \"knob1\" to \"knob4\".");
    CHECK(withPages([](Json& k) { k = Json::object(); }) ==
          "The member \"knobs\" has no knob page \"texture\".");
    CHECK(withPages([](Json& k) { k["Filter"] = k["filter"], k.erase("filter"); }) ==
          "The member \"knobs\" has no knob page \"filter\".");
    CHECK(withPages([](Json& k) { k["filter"].erase("knob3"); }) ==
          "The knob page \"filter\" of \"knobs\" has no \"knob3\".");
    CHECK(withPages([](Json& k) { k["texture"]["knob1"] = nullptr; }) ==
          "The knob page \"texture\" of \"knobs\" has no \"knob1\".");
    const std::string incomplete =
        " must have the text \"label\" and the numbers \"min\", \"max\" and \"value\".";
    CHECK(withPages([](Json& k) { k["filter"]["knob3"].erase("max"); }) == "Filter 3" + incomplete);
    CHECK(withPages([](Json& k) { k["effects"]["knob1"] = 7; }) == "Effects 1" + incomplete);
    const auto withList = [&](auto change) { return errorWith(makeTrack16(), change); };
    CHECK(withList([](Json& k) { k[14]["label"] = 1; }) == "Filter 3" + incomplete);
    CHECK(withList([](Json& k) { k[4] = nullptr; }) == "Shape 1" + incomplete);
    CHECK(errorWith(makeTrack(), [](Json& k) { k[2].erase("min"); }) == "Knob 3" + incomplete);
}

TEST_CASE("Two knobs of a pasted part can have the same label (F7)") {
    Json track = makeTrack16();
    track["knobs"][13]["label"] = track["knobs"][5]["label"];
    track["knobs"][15]["label"] = "";
    const Part part = parseValid(track);
    CHECK(part.knobs[5].label == "Decay");
    CHECK(part.knobs[13].label == "Decay");
    CHECK(part.knobs[13].max == makeSixteenKnobs()[13].max);
    CHECK(part.knobs[15].label == "Knob 16");
}

TEST_CASE("An answer of a model has 16 knobs, as an object or as a list (G4, F7)") {
    PartImportOptions answer;
    answer.acceptsSteps = false;
    CHECK(parseValid(makeTrackWithPages(), answer).knobs.size() == 16);
    CHECK(parseValid(makeTrack16(), answer) == parseValid(makeTrackWithPages(), answer));

    const auto errorOf = [&](Json track, const Json& knobs) {
        track["knobs"] = knobs;
        const auto result = parsePart(track.dump(), answer);
        CHECK_FALSE(result.part);
        return result.error;
    };
    Json fifteen = makeTrack16()["knobs"];
    fifteen.erase(15);
    for (const Json& knobs : {makeTrack()["knobs"], fifteen, Json(), Json("none")})
        CHECK(errorOf(makeTrack(), knobs) ==
              "The member \"knobs\" must have the knob pages \"texture\", \"shape\", \"effects\" and "
              "\"filter\", each with \"knob1\" to \"knob4\".");
    Json pages = makeTrackWithPages()["knobs"];
    pages["filter"]["knob2"].erase("min");
    CHECK(errorOf(makeTrack(), pages) ==
          "Filter 2 must have the text \"label\" and the numbers \"min\", \"max\" and \"value\".");
    pages["filter"].erase("knob2");
    CHECK(errorOf(makeTrack(), pages) == "The knob page \"filter\" of \"knobs\" has no \"knob2\".");
    pages.erase("shape");
    CHECK(errorOf(makeTrack(), pages) == "The member \"knobs\" has no knob page \"shape\".");
}

TEST_CASE("Optional members are read") {
    CHECK_FALSE(parseWith("pitched", false).pitched);
    CHECK(parseWith("bars", 8).bars == 8);
    CHECK(parseWith("bars", 3).bars == 3);
    CHECK(parseWith("bars", 2.0).bars == 2);
    CHECK(parseWith("key", {{"root", 7}, {"mode", "harmonic minor"}}).scale ==
          Scale{7, ScaleType::harmonicMinor});
    CHECK(parseWith("key", {{"root", 99}, {"mode", "major"}}).scale == Scale{11, ScaleType::major});
    CHECK(parseWith("key", {{"root", 7}, {"mode", "unknown"}}).scale == Scale{});
    CHECK(parseWith("gain", 1.5).gain == 1.5);
    CHECK(parseWith("gain", 0).gain == 0.85e-6);
    CHECK(parseWith("gain", 1e30).gain == 32.0);
    Json track = makeTrack();
    track["prompt"] = "dark bass";
    CHECK(parsePart(track.dump()).prompt == "dark bass");
}

TEST_CASE("Muted steps are sorted, unique and inside the part (T8)") {
    const Json off = Json::parse(R"([63, 5, 5, 0, 64, -1, 2.5, "7", null, 1e99])");
    CHECK(parseWith("off", off).mutedSteps == std::vector<int>{0, 5, 63});
}

TEST_CASE("The track length is a part of the text (T6)") {
    Json track = makeTrack();
    track["bars"] = 2;
    track["steps"] = 12;
    track["notes"] = Json::parse(
        R"([{"t": 0, "note": 60}, {"t": 3.5, "note": 61}, {"t": 9, "note": 62}, {"t": 32, "note": 63}])");
    track["off"] = {1, 13, 40, 127, 128};
    track["stepSettings"] = {{{"step", 14}, {"shift", 0.1}}, {{"step", 127}, {"shift", 0.2}}};
    const auto result = parsePart(track.dump());
    REQUIRE(result.part);
    CHECK(result.part->bars == 2);
    CHECK(result.part->steps == 12);
    CHECK(result.part->notes.size() == 3); // the notes after the end stay
    CHECK(result.removedNotes == 1);
    CHECK(result.lastBar == 8);
    CHECK(result.part->mutedSteps == std::vector<int>{1, 13, 40, 127});
    CHECK(result.part->stepSettings.size() == 2);

    CHECK(parseWith("steps", 0).steps == 1);
    CHECK(parseWith("steps", 1000).steps == 64);
    CHECK(parseWith("steps", "12").steps == 64);

    track["notes"].erase(0);
    CHECK(parsePart(track.dump()).error == "The track has no usable notes in its 12 steps.");
}

TEST_CASE("An answer of a model has no length and no step settings (G4)") {
    Json track = makeTrackWithPages();
    track["steps"] = 12;
    track["stepSettings"] = {{{"step", 1}, {"shift", 0.1}}};
    track["notes"].push_back({{"t", 15}, {"note", 60}});
    PartImportOptions options;
    options.acceptsSteps = false;
    const Part part = parseValid(track, options);
    CHECK(part.steps == 64);
    CHECK(part.notes.size() == 3);
    CHECK(part.stepSettings.empty());
    const auto lengthOf = [&](int bars) {
        Json other = makeTrackWithPages();
        other["bars"] = bars;
        return parseValid(other, options);
    };
    CHECK(lengthOf(8).bars == 4);
    CHECK(lengthOf(2).steps == 32);
    CHECK(parseValid(track).stepSettings.size() == 1); // a pasted part has them
}

TEST_CASE("An empty list of notes can keep the notes of the track (F4)") {
    using enum NotesRule;
    const Json good = makeTrack()["notes"];
    const Json late = Json::parse(R"([{"t": 100, "dur": 1, "note": 60, "vel": 1}])");
    const Json none; // the member is missing
    const std::string notList = "The member \"notes\" must be a list. An empty list keeps the notes.";
    const std::string notUsable = "The track has no usable notes in its 4 bars.";
    struct Row {
        Json notes;
        NotesRule rule;
        std::string error;
        bool keeps;
    };
    const auto row = GENERATE_COPY(values<Row>({
        {Json::array(), required, notUsable, false},
        {Json::array(), emptyKeeps, "", true},
        {Json::array(), ignored, "", true},
        {none, required, notUsable, false},
        {none, emptyKeeps, notList, false},
        {none, ignored, "", true},
        {"later", emptyKeeps, notList, false},
        {Json::object(), emptyKeeps, notList, false},
        {"later", ignored, "", true},
        {late, required, notUsable, false},
        {late, emptyKeeps, notUsable, false},
        {late, ignored, "", true},
        {Json::array({1, "x"}), emptyKeeps, notUsable, false},
        {good, required, "", false},
        {good, emptyKeeps, "", false},
        {good, ignored, "", true},
    }));
    Json track = makeTrackWithPages();
    track.erase("notes");
    if (!row.notes.is_null())
        track["notes"] = row.notes;
    PartImportOptions options{4, {}, std::nullopt, false};
    options.notes = row.rule;
    const PartImportResult result = parsePart(track.dump(), options);
    INFO(track["notes"].dump() << " " << static_cast<int>(row.rule));
    CHECK(result.error == row.error);
    CHECK(result.part.has_value() == row.error.empty());
    CHECK(result.keepsNotes == row.keeps);
    CHECK(result.removedNotes == 0);
    if (result.part)
        CHECK(result.part->notes.size() == (row.keeps ? 0u : 2u));
}

TEST_CASE("An answer that keeps the notes has all other rules (F4, G4)") {
    PartImportOptions options;
    options.notes = NotesRule::ignored;
    for (const char* member : {"pitched", "voice", "knobs"}) {
        Json track = makeTrack();
        track.erase(member);
        CHECK_FALSE(parsePart(track.dump(), options).part);
    }
    Json track = makeTrack();
    track["notes"] = Json::array();
    for (int i = 0; i < 500; ++i)
        track["notes"].push_back({{"t", i / 10.0}, {"dur", 0.1}, {"note", 60}, {"vel", 0.5}});
    const PartImportResult result = parsePart(track.dump(), options);
    REQUIRE(result.part);
    CHECK(result.keepsNotes);
    CHECK(result.removedNotes == 0);
    CHECK_FALSE(result.hasTooManyNotes);
}

TEST_CASE("Only the answer for an old part of 8 bars can have notes after bar 4 (F4)") {
    Json track = makeTrackWithPages();
    track["notes"].push_back({{"t", 20}, {"dur", 1}, {"note", 60}, {"vel", 0.5}});
    track["notes"].push_back({{"t", 32}, {"dur", 1}, {"note", 60}, {"vel", 0.5}});
    PartImportOptions options{4, {}, std::nullopt, false};
    const PartImportResult usual = parsePart(track.dump(), options);
    REQUIRE(usual.part);
    CHECK(usual.part->bars == 4);
    CHECK(usual.removedNotes == 2);
    options.hasLegacyBars = true;
    const PartImportResult legacy = parsePart(track.dump(), options);
    REQUIRE(legacy.part);
    CHECK(legacy.part->bars == 8);
    CHECK(legacy.part->steps == 128);
    CHECK(legacy.part->notes.size() == 3);
    CHECK(legacy.removedNotes == 1);
    CHECK(legacy.lastBar == 8);
}

TEST_CASE("Bad step settings are ignored, and numbers go into their ranges") {
    const Json list = Json::parse(R"([
        {"step": 9, "shift": -7, "values": [1e9, null, "x", -5, 8]},
        {"step": 9, "shift": 0.25},
        {"step": 4, "retrig": {"rate": "1/32T", "length": 99, "fade": 3}},
        {"step": 5, "retrig": {"rate": "1/5"}, "condition": {"kind": "sometimes"}},
        {"step": 6, "retrig": {"rate": "1/5"}, "condition": {"kind": "ratio", "a": 7, "b": 4}},
        {"step": 7, "condition": {"kind": "probability", "percent": 100, "inverted": 1}},
        {"step": 8, "condition": {"kind": "ratio", "b": 99}},
        {"step": 0, "condition": {"kind": "first", "inverted": true}, "shift": "x", "values": 4},
        {"step": 10}, {"step": 64, "shift": 0.1}, {"step": -1, "shift": 0.1}, {"step": 1.5, "shift": 0.1},
        {"shift": 0.1}, 7, null, []])");
    const Part part = parseWith("stepSettings", list);
    CHECK(isSafe(part));
    REQUIRE(part.stepSettings.size() == 6);
    const auto& s = part.stepSettings;
    CHECK(s[0].step == 0);
    CHECK(s[0].condition == StepCondition{StepCondition::Kind::first, 50, 1, 2, true});
    CHECK(s[1].retrig == Retrig{RetrigRate::r32t, 64, 1.0});
    CHECK(s[2].step == 6);
    CHECK_FALSE(s[2].retrig);
    CHECK(s[2].condition == StepCondition{StepCondition::Kind::ratio, 50, 4, 4, false});
    CHECK(s[3].condition == StepCondition{StepCondition::Kind::probability, 99, 1, 2, false});
    CHECK(s[4].condition == StepCondition{StepCondition::Kind::ratio, 50, 1, 8, false});
    CHECK(s[5].step == 9); // the first entry of the step counts
    CHECK(s[5].shift == -0.5);
    CHECK(s[5].values == std::array<std::optional<double>, kKnobCount>{3000.0, {}, {}, 0.0});
    CHECK(parseWith("stepSettings", 5).stepSettings.empty());
}

TEST_CASE("The text has only the step settings that are not the default") {
    Part part = parseValid(makeTrack());
    const auto json = [&] { return Json::parse(writePart(part, "")); };
    CHECK(json().at("steps") == 64);
    CHECK_FALSE(json().contains("stepSettings"));
    StepSettings settings;
    settings.step = 4;
    settings.retrig.emplace();
    settings.condition.emplace();
    part.stepSettings = {settings};
    CHECK(json().at("stepSettings") == Json::parse(R"([{"step": 4, "retrig": {"rate": "1/32"},
        "condition": {"kind": "probability", "percent": 50}}])"));
    settings = {};
    settings.step = 5;
    settings.shift = -0.25;
    settings.values[3] = 0.4;
    part.stepSettings = {settings};
    CHECK(json().at("stepSettings") ==
          Json::parse(R"([{"step": 5, "shift": -0.25, "values": [null, null, null, 0.4]}])"));
    CHECK(json().at("knobs").size() == 4); // of a sound from before F7
}

TEST_CASE("Bad knob ranges become 0 to 1") {
    const std::vector<Json> bad{{{"min", 5}, {"max", 5}},          {{"min", 5}, {"max", 1}},
                                {{"min", -1e308}, {"max", 1e308}}, {{"min", 5e-324}, {"max", 1e9}},
                                {{"min", 0}, {"max", 1e-300}},     {{"min", 0}, {"max", 1e200}}};
    for (Json knob : bad) {
        knob["unit"] = "Hz";
        knob["value"] = 0.25;
        const Knob result = parseKnob(knob);
        CHECK(result.min == 0.0);
        CHECK(result.max == 1.0);
        CHECK(result.value == 0.25);
    }
}

TEST_CASE("Knob values go into the range (K3)") {
    Knob knob = parseKnob({{"min", 10}, {"max", 20}, {"value", 50}});
    CHECK(knob.def == 20.0);
    CHECK(knob.value == 20.0);
    knob = parseKnob({{"min", 10}, {"max", 20}, {"def", 12}, {"value", 18}});
    CHECK(knob.def == 12.0);
    CHECK(knob.value == 18.0);
}

TEST_CASE("Locked knobs of the current version stay at their position (K4)") {
    PartImportOptions options;
    options.currentKnobs.emplace();
    const Knob locked{"Bite", 1, 9, 2, 7.5, "x", true};
    (*options.currentKnobs)[1] = locked;
    (*options.currentKnobs)[2].label = "Not locked";
    const Part part = parseValid(makeTrack(), options);
    CHECK(part.knobs[0].label == "Cutoff");
    CHECK(part.knobs[1] == locked);
    CHECK(part.knobs[2].label == "Decay");
    CHECK_FALSE(part.knobs[2].locked);
}

TEST_CASE("A locked knob stays only if both sounds have the same number of knobs (K4, F7)") {
    PartImportOptions options;
    options.currentKnobs = makeSixteenKnobs();
    for (Knob& knob : *options.currentKnobs) {
        knob.label += " old";
        knob.locked = true;
    }
    CHECK(parseValid(makeTrack16(), options).knobs == *options.currentKnobs);
    CHECK(parseValid(makeTrack(), options) == parseValid(makeTrack()));
    options.currentKnobs = parseValid(makeTrack()).knobs;
    for (Knob& knob : *options.currentKnobs)
        knob.locked = true;
    CHECK(parseValid(makeTrack16(), options) == parseValid(makeTrack16()));
    CHECK(parseValid(makeTrackWithPages(), options) == parseValid(makeTrack16()));
}

TEST_CASE("A locked knob removes the step values of the knob that it replaces (K4)") {
    Json track = makeTrack();
    track["stepSettings"] = Json::parse(
        R"([{"step": 0, "values": [200, 0.5, null, null]}, {"step": 1, "values": [300, null, null, null]}])");
    PartImportOptions options;
    options.currentKnobs = parseValid(track).knobs;
    (*options.currentKnobs)[0].locked = true;
    (*options.currentKnobs)[0].value = 999.0;
    CHECK(parseValid(track, options).stepSettings == parseValid(track).stepSettings); // the same knob
    (*options.currentKnobs)[0].max = 2000.0;
    const Part part = parseValid(track, options);
    REQUIRE(part.stepSettings.size() == 1);
    CHECK_FALSE(part.stepSettings[0].values[0]);
    CHECK(part.stepSettings[0].values[1] == 0.5);
}

TEST_CASE("A lock in the text is kept only if it is true") {
    CHECK(parseKnob({{"locked", true}}).locked);
    CHECK_FALSE(parseKnob({{"locked", false}}).locked);
    CHECK_FALSE(parseKnob({{"locked", "true"}}).locked);
    CHECK_FALSE(parseKnob({{"locked", 1}}).locked);
}

TEST_CASE("Hostile text never crashes") {
    const std::string opens(500'000, '[');
    requireFailure("{" + opens + "}");
    requireFailure("{\"a\":" + opens + "}");
    requireFailure("{\"voice\": \"\xFF\xFE\"}");
    requireFailure("{\"gain\": 1e999}");
    requireFailure("{\"gain\": Infinity}");
    requireFailure(std::string("{\0}", 3));
    requireFailure("{\"voice\": \"" + std::string(3'000'000, 'x') + "\"}");
    std::string objects;
    for (int i = 0; i < 100'000; ++i)
        objects += "{\"a\":";
    requireFailure(objects + "1" + std::string(100'000, '}'));

    // A deep value in an unknown member does not stop a correct track.
    std::string track = makeTrack().dump();
    track.insert(1, "\"extra\":" + opens + std::string(opens.size(), ']') + ",");
    CHECK(parsePart(track).part);
}

TEST_CASE("Random damage gives a safe part or a message") {
    std::mt19937 random(7);
    const bool hasPages = GENERATE(false, true); // F7
    CAPTURE(hasPages);
    Part original = parseValid(hasPages ? makeTrack16() : makeTrack());
    std::mt19937_64 settings(7);
    for (const int step : {0, 6, 20})
        original.stepSettings.push_back(randomSettings(settings, step, original.knobs));
    const std::string source = writePart(original, "bass");
    int accepted = 0;
    int unsafe = 0;
    for (int i = 0; i < 20'000; ++i) {
        std::string text = source;
        for (int edits = 0; edits < 3; ++edits) {
            const auto at = random() % text.size();
            if (random() % 2)
                text[at] = static_cast<char>(random() % 256);
            else
                text[at] = "0123456789-e.,"[random() % 14];
        }
        const auto result = parsePart(text);
        accepted += result.part.has_value();
        unsafe += result.part ? !isSafe(*result.part) : result.error.empty();
    }
    CHECK(accepted > 0);
    CHECK(unsafe == 0);
}

TEST_CASE("Writing and reading a part loses nothing") {
    Part part = parseValid(makeTrack());
    part.title = "\xC3\x9C"
                 "bung \"1\"";
    part.pitched = false;
    part.bars = 8;
    part.steps = 128;
    part.scale = {9, ScaleType::blues};
    part.mutedSteps = {0, 17, 127};
    part.gain = 0.1 + 0.2;
    part.notes = {{0.0, 1.0 / 3.0, 0, 0.05},
                  {1.0 / 3.0, 0.1, 64, 0.7},
                  {1.0 / 3.0, 0.1, 60, 1.0},
                  {std::nextafter(32.0, 0.0), 32.0, 127, 0.123456789012345678}};
    part.knobs[1] = {"Dry/wet", -1.0 / 3.0, 2.0 / 3.0, 0.1, 0.3, "%", true};
    part.code = {{"voice", "a \\ \"b\"\n\tc \xE2\x82\xAC"}, {"fx", ""}};

    const auto result = parsePart(writePart(part, "a \"prompt\"\n\xE2\x82\xAC"));
    REQUIRE(result.part);
    CHECK(*result.part == part);
    CHECK(result.prompt == "a \"prompt\"\n\xE2\x82\xAC");

    part.code.pop_back();
    CHECK(parsePart(writePart(part, "")).part == part);
}

TEST_CASE("The gain of each part that passes the check stays the same after a save (G8)") {
    Part part = parseValid(makeTrack());
    for (const double gain : {0.85e-6, 1e-4, 0.0068, 4.5, 31.9, 32.0}) {
        part.gain = gain;
        CHECK(parsePart(writePart(part, "")).part == part);
    }
}

TEST_CASE("Random numbers in a part round trip exactly") {
    std::mt19937_64 random(1);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    Part part = parseValid(makeTrack());
    for (int i = 0; i < 500; ++i) {
        part.gain = 0.02 + 3.9 * unit(random);
        part.notes = {{16.0 * unit(random), 0.02 + unit(random), 60, 0.05 + 0.9 * unit(random)}};
        Knob& knob = part.knobs[0];
        knob.min = 1000.0 * unit(random);
        knob.max = knob.min + 1.0 + 5000.0 * unit(random);
        knob.def = knob.fromNormalised(unit(random));
        knob.value = knob.fromNormalised(unit(random));
        REQUIRE(parsePart(writePart(part, "")).part == part);
    }
}

TEST_CASE("Random step settings and lengths round trip exactly") {
    std::mt19937_64 random(2);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    Part part = parseValid(makeTrack());
    for (int i = 0; i < 300; ++i) {
        part.bars = 1 + static_cast<int>(random() % 4);
        part.steps = 1 + static_cast<int>(random() % static_cast<unsigned>(part.bars * kStepsPerBar));
        part.notes = {{0.0, 0.25, 60, 0.5}, {0.1 + 31.8 * unit(random), 0.25, 60, 0.5}};
        part.mutedSteps.clear();
        part.stepSettings.clear();
        for (int step = 0; step < kMaxStoredSteps; ++step) {
            if (random() % 8 == 0)
                part.mutedSteps.push_back(step);
            if (random() % 8 == 0)
                part.stepSettings.push_back(randomSettings(random, step, part.knobs));
        }
        REQUIRE(parsePart(writePart(part, "")).part == part);
    }
}

TEST_CASE("writePart always gives valid JSON") {
    Part part = parseValid(makeTrack());
    part.title = "bad \xFF byte";
    part.gain = std::numeric_limits<double>::quiet_NaN();
    part.knobs[0].def = std::numeric_limits<double>::infinity();
    const auto result = parsePart(writePart(part, "\xC3"));
    REQUIRE(result.part);
    CHECK(isSafe(*result.part));
}
