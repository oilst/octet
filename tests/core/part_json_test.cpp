#include "octet/core/PartJson.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>
#include <random>

using namespace octet;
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

/// The properties that the audio engine trusts.
bool isSafe(const Part& part) {
    const auto noteIsSafe = [&](const Note& n) {
        return n.start >= 0.0 && n.start < part.lengthInBeats() && n.duration >= 0.02 && n.duration <= 32.0 &&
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
           (steps.empty() || (steps.front() >= 0 && steps.back() < part.bars * kStepsPerBar)) &&
           part.gain >= kMinPartGain && part.gain <= kMaxPartGain;
}

} // namespace

TEST_CASE("A model answer becomes a part") {
    const Part part = parseValid(makeTrack());
    CHECK(part.title == "Disco bass");
    CHECK(part.pitched);
    CHECK(part.bars == 4);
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
    for (const auto& [bars, notes] : {std::pair{1, 1}, {2, 2}, {4, 2}, {8, 3}}) {
        track["bars"] = bars;
        const auto result = parsePart(track.dump());
        REQUIRE(result.part);
        CHECK(result.part->bars == bars);
        CHECK(static_cast<int>(result.part->notes.size()) == notes);
        CHECK(result.removedNotes == 4 - notes);
    }
}

TEST_CASE("Without \"bars\" the part is long enough for all its notes (T6)") {
    const auto barsFor = [](double lastStart, int defaultBars) {
        Json track = makeTrack();
        track["notes"] = {
            {{"t", lastStart}, {"note", 60}}, {{"t", 0}, {"note", 60}}, {{"t", 32}, {"note", 60}}};
        PartImportOptions options;
        options.defaultBars = defaultBars;
        const auto result = parsePart(track.dump(), options);
        REQUIRE(result.part);
        CHECK(result.part->notes.size() == 2);
        CHECK(result.removedNotes == 1); // no part can have the note at beat 32
        track["bars"] = 3;               // the same as no value
        CHECK(parsePart(track.dump(), options).part == result.part);
        return result.part->bars;
    };
    CHECK(barsFor(3.99, 1) == 1);
    CHECK(barsFor(4.0, 1) == 2);
    CHECK(barsFor(12.0, 1) == 4);
    CHECK(barsFor(16.0, 1) == 8);
    CHECK(barsFor(31.9, 2) == 8);
    CHECK(barsFor(1.0, 2) == 2); // not shorter than the session loop
    CHECK(barsFor(5.0, 8) == 8);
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

    track["bars"] = 3;
    track["key"] = {{"root", 1.5}, {"mode", "minor"}};
    track["title"] = 5;
    track["gain"] = "loud";
    CHECK(parseValid(track, options) == part);
    options.defaultBars = 77;
    CHECK(parseValid(track, options).bars == 4);
}

TEST_CASE("Text without the pitched flag or without four complete knobs is not a track (G4)") {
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

    CHECK(errorWith([](Json& t) { t.erase("knobs"); }).find("4 knobs") != std::string::npos);
    CHECK(errorWith([](Json& t) { t["knobs"] = "none"; }).find("4 knobs") != std::string::npos);
    CHECK(errorWith([](Json& t) { t["knobs"].erase(3); }).find("4 knobs") != std::string::npos);
    CHECK(errorWith([](Json& t) { t["knobs"].push_back(t["knobs"][0]); }).find("4 knobs") !=
          std::string::npos);
    CHECK(errorWith([](Json& t) { t["knobs"][1] = 7; }).find("Knob 2") != std::string::npos);
    for (const char* key : {"label", "min", "max", "value"}) {
        CHECK(errorWith([&](Json& t) { t["knobs"][2].erase(key); }).find("Knob 3") != std::string::npos);
        CHECK(errorWith([&](Json& t) { t["knobs"][2][key] = nullptr; }).find("Knob 3") != std::string::npos);
    }
}

TEST_CASE("Optional members are read") {
    CHECK_FALSE(parseWith("pitched", false).pitched);
    CHECK(parseWith("bars", 8).bars == 8);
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
    const std::string source = writePart(parseValid(makeTrack()), "bass");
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

TEST_CASE("writePart always gives valid JSON") {
    Part part = parseValid(makeTrack());
    part.title = "bad \xFF byte";
    part.gain = std::numeric_limits<double>::quiet_NaN();
    part.knobs[0].def = std::numeric_limits<double>::infinity();
    const auto result = parsePart(writePart(part, "\xC3"));
    REQUIRE(result.part);
    CHECK(isSafe(*result.part));
}
