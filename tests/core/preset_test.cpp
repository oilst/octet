// The text of a preset, and the join of a preset with the version of a track (F3).
#include "SixteenKnobs.h"
#include "octet/core/PatternEdit.h"
#include "octet/core/Preset.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <vector>

using namespace octet;
using namespace octet::test;
using Json = nlohmann::json;

namespace {

// The two texts are the same as in docs/specs/F3-presets.md.
constexpr const char* kPatchExample = R"json({"format": "octet-preset", "version": 1,
 "patch": {"title": "Dark pluck", "pitched": true, "backend": "csound",
  "provider": "Claude API", "model": "claude-opus-5-6", "prompt": "dark short pluck, a little drive",
  "knobs": [
   {"label": "Cutoff", "min": 200, "max": 8000, "def": 1400, "value": 900, "unit": "Hz"},
   {"label": "Decay", "min": 0.05, "max": 1.5, "def": 0.3, "value": 0.3, "unit": "s"},
   {"label": "Drive", "min": 0, "max": 1, "def": 0.2, "value": 0.35, "unit": "%"},
   {"label": "Space", "min": 0, "max": 0.8, "def": 0.3, "value": 0.3, "unit": "%"}],
  "code": [
   {"name": "voice", "text":
    "k1 linsegr 0, 0.01, 1, iK2, 0, 0.1, 0\na1 vco2 iVel*k1, iFreq\naL )json"
R"json(moogladder tanh(a1*(1+kK3)), kK1, 0.3\naR = aL"},
   {"name": "fx", "text":
    "aWL, aWR reverbsc aL, aR, 0.75, 8000\naL = aL + aWL * kK4\naR = aR + aWR * kK4"}]}})json";

constexpr const char* kCompositionExample = R"json({"format": "octet-preset", "version": 1,
 "composition": {"pitched": true, "key": {"root": 9, "mode": "minor"}, "bars": 1, "steps": 12, "off": [6],
  "stepSettings": [{"step": 3, "shift": 0.25}],
  "notes": [{"t": 0, "dur": 0.25, "note": 45, "vel": 0.9}, {"t": 0.75, "dur": 0.5, "note": 52, "vel": 0.7},
            {"t": 1.5, "dur": 0.25, "note": 57, "vel": 0.8}]}})json";

/// The third example of the specification.
Json completeExample() {
    Json json = Json::parse(kPatchExample);
    json["composition"] = Json::parse(kCompositionExample)["composition"];
    json["composition"]["stepSettings"][0]["values"] = {2500, nullptr, nullptr, nullptr};
    return json;
}

StepSettings makeSettings(int step, double shift, std::optional<double> value) {
    StepSettings settings;
    settings.step = step;
    settings.shift = shift;
    settings.values[0] = settings.values[2] = value;
    return settings;
}

/// The two versions have a different value in each member. Only the knob 1 has the same meaning.
TrackVersion makeStored() {
    TrackVersion version;
    version.number = 5;
    version.prompt = "stored prompt";
    version.backendId = "stored backend";
    version.provider = "stored provider";
    version.model = "stored model";
    version.origin = VersionOrigin::generated;
    version.adaptedFrom = "stored first prompt";
    Part& part = version.part;
    part.title = "Stored";
    part.pitched = true;
    part.code = {{"voice", "stored voice\n\"quoted\""}, {"fx", "stored fx"}};
    part.notes = {{0.0, 0.5, 48, 0.9}, {1.0 / 3.0, 0.25, 51, 0.7}, {3.5, 0.25, 53, 0.6}}; // one is hidden
    part.knobs = {Knob{"Cutoff", 20.0, 8000.0, 400.0, 1000.0 / 3.0, "Hz", true},
                  Knob{"Drive", 0.0, 1.0, 0.1, 0.2, "%", false}, Knob{"Size", 1.0, 2.0, 1.1, 1.2, "x", true},
                  Knob{"Mix", -1.0, 1.0, 0.0, 0.5, "", false}};
    part.bars = 1;
    part.steps = 12;
    part.scale = {3, ScaleType::dorian};
    part.mutedSteps = {2, 14};
    StepSettings all = makeSettings(0, 0.25, 1.5);
    all.values[0] = 5000.0;
    all.retrig = {RetrigRate::r16t, 3, -0.5};
    all.condition = {StepCondition::Kind::ratio, 50, 2, 3, true};
    part.stepSettings = {all, makeSettings(13, 0.0, std::nullopt)};
    part.stepSettings[1].values[1] = 0.75; // only a step value
    part.gain = 0.3;
    version.modelNotes = NoteSet{{{0.0, 0.5, 40, 0.9}}, {1, ScaleType::major}, 1, 16};
    return version;
}

TrackVersion makeSource() {
    TrackVersion version;
    version.number = 7;
    version.prompt = "source prompt";
    version.backendId = "source backend";
    version.provider = "source provider";
    version.model = "source model";
    version.origin = VersionOrigin::repaired;
    version.adaptedFrom = "source first prompt";
    Part& part = version.part;
    part.title = "Source";
    part.pitched = true;
    part.code = {{"voice", "source voice"}};
    part.notes = {{0.5, 1.0, 60, 0.8}, {5.0, 1.0, 64, 0.4}, {7.9, 1.0, 67, 0.4}};
    part.knobs = {Knob{"Cutoff", 20.0, 8000.0, 700.0, 900.0, "Hz", true},
                  Knob{"Drive", 0.0, 2.0, 0.3, 0.4, "%", true}, Knob{"Size", 1.0, 2.0, 1.3, 1.4, "s", false},
                  Knob{"Level", -1.0, 1.0, 0.1, 0.6, "", false}};
    part.bars = 2;
    part.steps = 30;
    part.scale = {8, ScaleType::minor};
    part.mutedSteps = {20};
    part.stepSettings = {makeSettings(2, -0.25, 1.7), makeSettings(4, 0.0, std::nullopt)};
    part.stepSettings[0].values[0] = 200.0;
    part.stepSettings[1].values[1] = 0.5; // of a knob that is different in the stored version
    part.gain = 0.6;
    version.modelNotes = NoteSet{{{1.0, 0.5, 41, 0.9}}, {2, ScaleType::major}, 2, 32};
    return version;
}

KnobList withoutLocks(KnobList knobs) {
    for (Knob& knob : knobs)
        knob.locked = false;
    return knobs;
}

Preset parseValid(const std::string& text) {
    const PresetLoadResult result = parsePreset(text);
    INFO(result.error);
    REQUIRE(result.preset);
    CHECK(result.error.empty());
    return *result.preset;
}

/// The preset as a different track gets it.
Preset stored(PresetContent content, const TrackVersion& version = makeStored()) {
    return parseValid(writePreset(makePreset(version, content)));
}

std::string errorOf(const Json& json) {
    const PresetLoadResult result = parsePreset(json.dump());
    CHECK_FALSE(result.preset);
    return result.error;
}

} // namespace

TEST_CASE("A preset with both halves loses only what belongs to the track (F3)") {
    const TrackVersion original = makeStored();
    const Preset preset = stored(PresetContent::patchAndComposition);
    CHECK(preset == makePreset(original, PresetContent::patchAndComposition));
    TrackVersion expected = original;
    expected.number = 1;
    expected.origin = VersionOrigin::preset;
    expected.adaptedFrom.reset();
    expected.modelNotes.reset();
    expected.part.knobs = withoutLocks(expected.part.knobs);
    expected.part.gain = Part{}.gain; // the check measures it again (G8)
    const JoinResult joined = joinPreset(preset, nullptr, {});
    CHECK(joined.version == expected);
    CHECK(joined.note.empty());
}

TEST_CASE("A preset with one half has nothing of the other half (F3)") {
    const Preset complete = makePreset(makeStored(), PresetContent::patchAndComposition);
    const Preset patch = stored(PresetContent::patch);
    CHECK(patch == makePreset(makeStored(), PresetContent::patch));
    CHECK(patch.patch == complete.patch);
    CHECK_FALSE(patch.composition);

    const Preset composition = stored(PresetContent::composition);
    CHECK(composition == makePreset(makeStored(), PresetContent::composition));
    CHECK_FALSE(composition.patch);
    REQUIRE(composition.composition);
    Composition expected = *complete.composition;
    expected.stepSettings.pop_back(); // it has only a step value
    expected.stepSettings[0].values = {};
    CHECK(*composition.composition == expected);
}

TEST_CASE("The file has no lock, no gain and no saved notes (F3)") {
    const std::string text = writePreset(makePreset(makeStored(), PresetContent::patchAndComposition));
    CHECK(text.find("\"format\": \"octet-preset\"") < text.find("\"version\": 1"));
    for (const char* name : {"locked", "gain", "modelNotes", "adaptedFrom", "number", "origin"})
        CHECK(text.find("\"" + std::string(name) + "\"") == std::string::npos);
    TrackVersion simple = makeStored();
    simple.part.mutedSteps.clear();
    simple.part.stepSettings.clear();
    const Json json = Json::parse(writePreset(makePreset(simple, PresetContent::composition)));
    CHECK_FALSE(json["composition"].contains("off"));
    CHECK_FALSE(json["composition"].contains("stepSettings"));
    CHECK_FALSE(json.contains("patch"));
}

TEST_CASE("The examples of the specification can be read (F3)") {
    const Preset patch = parseValid(kPatchExample);
    REQUIRE(patch.patch);
    CHECK_FALSE(patch.composition);
    CHECK(patch.patch->title == "Dark pluck");
    CHECK(patch.patch->backendId == "csound");
    CHECK(patch.patch->provider == "Claude API");
    CHECK(patch.patch->model == "claude-opus-5-6");
    CHECK(patch.patch->prompt == "dark short pluck, a little drive");
    CHECK(patch.patch->pitched);
    CHECK(patch.patch->knobs[0] == Knob{"Cutoff", 200.0, 8000.0, 1400.0, 900.0, "Hz", false});
    REQUIRE(patch.patch->code.size() == 2);
    CHECK(codeSection(patch.patch->code, "voice").ends_with("0.3\naR = aL"));

    const Preset composition = parseValid(kCompositionExample);
    CHECK_FALSE(composition.patch);
    REQUIRE(composition.composition);
    CHECK(composition.composition->scale == Scale{9, ScaleType::minor});
    CHECK(composition.composition->steps == 12);
    CHECK(composition.composition->mutedSteps == std::vector<int>{6});
    CHECK(composition.composition->notes.size() == 3);
    CHECK(composition.composition->stepSettings[0].shift == 0.25);

    const Preset complete = parseValid(completeExample().dump());
    CHECK(complete.patch == patch.patch);
    REQUIRE(complete.composition);
    CHECK(complete.composition->stepSettings[0].values[0] == 2500.0);
}

TEST_CASE("A preset of a sound with 4 knobs has 4 step values for each step (F3, F7)") {
    const Json json = Json::parse(writePreset(makePreset(makeStored(), PresetContent::patchAndComposition)));
    CHECK(json.at("patch").at("knobs").size() == 4);
    CHECK(json.at("composition").at("stepSettings").at(0).at("values").size() == 4);
}

namespace {

/// The stored version with 16 knobs and a step value on each knob page.
TrackVersion makeStored16() {
    TrackVersion version = makeStored();
    Part& part = version.part;
    part.knobs = makeSixteenKnobs();
    part.knobs[8].locked = true;
    part.stepSettings = {makeStepValue(0, 0, 0.25), makeStepValue(3, 6, 0.5), makeStepValue(5, 11, 0.125),
                         makeStepValue(6, 15, 2.0)};
    part.stepSettings[1].shift = 0.25;
    return version;
}

} // namespace

TEST_CASE("Only a patch with 16 knobs needs version 2 of the format (F3, F7)") {
    using enum PresetContent;
    const auto versionOf = [](const Json& json) { return json.at("version").get<int>(); };
    const auto jsonOf = [](const TrackVersion& version, PresetContent content) {
        const Preset preset = makePreset(version, content);
        const std::string text = writePreset(preset);
        CHECK(parseValid(text) == preset);
        return Json::parse(text);
    };
    CHECK(versionOf(jsonOf(makeStored(), patch)) == 1);
    CHECK(versionOf(jsonOf(makeStored(), patchAndComposition)) == 1);
    CHECK(versionOf(jsonOf(makeStored16(), composition)) == 1); // an older GrooveLM can load it
    CHECK(versionOf(jsonOf(makeStored16(), patch)) == 2);
    const Json both = jsonOf(makeStored16(), patchAndComposition);
    CHECK(versionOf(both) == 2);
    CHECK(both["patch"]["knobs"].size() == 16);
    CHECK(both["composition"]["stepSettings"].size() == 4);
    CHECK(both["composition"]["stepSettings"][3]["values"].size() == 16);
    CHECK(both["composition"]["stepSettings"][3]["values"][15] == 2.0);
}

TEST_CASE("The version of a preset gives the permitted numbers of knobs (F3, F7)") {
    const auto errorWith = [](int version, std::size_t count) {
        Json json = Json::parse(writePreset(makePreset(makeStored16(), PresetContent::patchAndComposition)));
        json["version"] = version;
        const Json all = std::exchange(json["patch"]["knobs"], Json::array());
        for (std::size_t i = 0; i < count; ++i)
            json["patch"]["knobs"].push_back(all[i % all.size()]);
        const PresetLoadResult result = parsePreset(json.dump());
        CHECK((!result.preset || result.preset->patch->knobs.size() == count));
        return result.error;
    };
    for (const std::size_t count : {0U, 3U, 4U, 5U, 15U, 16U, 17U}) {
        CAPTURE(count);
        CHECK(errorWith(1, count) ==
              (count == 4 ? "" : "The member \"knobs\" must be a list of 4 knobs."));
        CHECK(errorWith(2, count) == (count == 4 || count == 16
                                          ? ""
                                          : "The member \"knobs\" must be a list of 4 or 16 knobs."));
    }
    Json json = Json::parse(writePreset(makePreset(makeStored16(), PresetContent::patch)));
    json["patch"]["knobs"][9].erase("min");
    CHECK(errorOf(json).starts_with("Effects 2 must have the text \"label\""));
    json["patch"]["knobs"] = Json::object(); // only a pasted part can have the knob pages as an object
    CHECK(errorOf(json) == "The member \"knobs\" must be a list of 4 or 16 knobs.");
}

TEST_CASE("Step values without a patch do not count (F3)") {
    Json json = completeExample();
    json["composition"]["stepSettings"].push_back({{"step", 5}, {"values", {900, nullptr, 0.5, nullptr}}});
    CHECK(parseValid(json.dump()).composition->stepSettings.size() == 2);
    json.erase("patch");
    const auto settings = parseValid(json.dump()).composition->stepSettings;
    REQUIRE(settings.size() == 1); // step 5 had only values
    CHECK(settings[0].shift == 0.25);
    CHECK_FALSE(settings[0].hasValue());
}

TEST_CASE("Each preset that cannot be read has a reason (F3)") {
    CHECK(parsePreset("").error == "The JSON text has an error near line 1.");
    CHECK(parsePreset("{\"format\":\n\noops}").error == "The JSON text has an error near line 3.");
    CHECK(parsePreset(std::string(kMaxPresetBytes + 1, ' ')).error == "The preset is too large.");
    CHECK(parsePreset(kPatchExample + std::string(kMaxPresetBytes - std::string(kPatchExample).size(), ' '))
              .preset);

    const auto with = [](const char* member, const Json& value) {
        Json json = completeExample();
        json[member] = value;
        return errorOf(json);
    };
    CHECK(errorOf(Json::array()) == "This is not a GrooveLM preset.");
    CHECK(errorOf(1) == "This is not a GrooveLM preset.");
    CHECK(with("format", "octet-session") == "This is not a GrooveLM preset.");
    CHECK(with("version", "1") == "This is not a GrooveLM preset.");
    CHECK(with("version", nullptr) == "This is not a GrooveLM preset.");
    CHECK(with("version", 3) == "A newer version of GrooveLM made this preset. Update GrooveLM to load it.");
    CHECK(with("version", 1.5) == "This preset has an unknown format version.");
    CHECK(with("version", 0) == "This preset has an unknown format version.");
    CHECK(with("version", 0.5) == "This preset has an unknown format version.");
    CHECK(with("version", -3) == "This preset has an unknown format version.");
    CHECK(errorOf({{"format", "octet-preset"}, {"version", 1}}) ==
          "The preset has no patch and no composition.");
}

TEST_CASE("A bad half refuses the preset (F3)") {
    const std::string pitched = "The member \"pitched\" must be true or false.";
    const auto withPatch = [](const char* member, const Json& value) {
        Json json = completeExample();
        json["patch"][member] = value;
        return errorOf(json);
    };
    CHECK(withPatch("code", nullptr) == "The patch has no code.");
    CHECK(withPatch("code", Json::array()) == "The patch has no code.");
    CHECK(withPatch("code", {{{"name", "voice"}, {"text", " \n"}}}) == "The patch has no code.");
    CHECK(withPatch("backend", "") == "The patch has no backend.");
    CHECK(withPatch("backend", 3) == "The patch has no backend.");
    CHECK(withPatch("pitched", "yes") == pitched);
    CHECK(withPatch("knobs", Json::array()) == "The member \"knobs\" must be a list of 4 knobs.");
    Json knobs = completeExample()["patch"]["knobs"];
    knobs[2].erase("max");
    CHECK(withPatch("knobs", knobs).starts_with("Knob 3 must have the text \"label\""));

    const auto withComposition = [](const char* member, const Json& value) {
        Json json = Json::parse(kCompositionExample);
        json["composition"][member] = value;
        return errorOf(json);
    };
    const std::string key = "The member \"key\" is not a scale.";
    const std::string length = "The composition has no usable length.";
    const std::string notes = "The composition has no usable notes.";
    CHECK(withComposition("pitched", nullptr) == pitched);
    CHECK(withComposition("key", nullptr) == key);
    CHECK(withComposition("key", {{"root", 0}, {"mode", "other"}}) == key);
    CHECK(withComposition("key", {{"root", 12}, {"mode", "minor"}}) == key);
    CHECK(withComposition("key", {{"root", 1.5}, {"mode", "minor"}}) == key);
    for (const Json& bad : {Json(), Json(0), Json(5), Json(1.5), Json("1"), Json(1e300)}) {
        CHECK(withComposition("bars", bad) == length);
        if (bad != 5)
            CHECK(withComposition("steps", bad) == length);
    }
    CHECK(withComposition("steps", 17) == length); // the part has one bar
    CHECK(withComposition("notes", nullptr) == notes);
    CHECK(withComposition("notes", Json::array()) == notes);
    CHECK(withComposition("notes", {{{"t", -1}, {"note", 60}}, {{"t", 1}, {"note", 200}}}) == notes);
    CHECK(withComposition("notes", {{{"t", 3}, {"note", 60}}}) == notes); // after the end of the 12 steps
    Json many = Json::array();
    for (int i = 0; i < 400; ++i)
        many.push_back({{"t", i * 0.005}, {"note", 60}});
    Json json = Json::parse(kCompositionExample);
    json["composition"]["notes"] = many;
    CHECK(parseValid(json.dump()).composition->notes.size() == 400);
    many.push_back({{"t", 0}, {"note", 60}});
    CHECK(withComposition("notes", many) == "The composition has more than 400 notes.");

    Json both = completeExample(); // one good half is not sufficient
    both["composition"] = 5;
    CHECK(errorOf(both) == pitched);
    both["composition"] = nullptr; // the same as no member
    CHECK_FALSE(parseValid(both.dump()).composition);
}

TEST_CASE("The other members of a preset have defaults and the limits of a session (F3)") {
    Json json = completeExample();
    json["unknown"] = 1;
    json["patch"]["knobs"][0]["locked"] = true;
    json["patch"]["knobs"][1]["value"] = 99;
    json["patch"].erase("title");
    json["patch"]["provider"] = 4;
    json["patch"].erase("model");
    json["patch"].erase("prompt");
    json["composition"].erase("off");
    json["composition"]["bars"] = 8;
    json["composition"]["steps"] = 128;
    json["composition"]["notes"].push_back({{"t", 31}, {"note", 60}});
    json["composition"]["notes"].push_back({{"t", 32}, {"note", 60}});
    json["composition"]["stepSettings"][0]["values"] = {1e6, nullptr, nullptr, nullptr};
    const Preset preset = parseValid(json.dump());
    CHECK(preset.patch->title == "Track");
    CHECK(preset.patch->provider.empty());
    CHECK(preset.patch->model.empty());
    CHECK(preset.patch->prompt.empty());
    CHECK_FALSE(preset.patch->knobs[0].locked);
    CHECK(preset.patch->knobs[1].value == 1.5);
    CHECK(preset.composition->mutedSteps.empty());
    CHECK(preset.composition->bars == 8);
    CHECK(preset.composition->steps == 128);
    CHECK(preset.composition->notes.size() == 4);
    CHECK(preset.composition->stepSettings[0].values[0] == 8000.0);
    json["patch"]["title"] = std::string(30, 'x');
    CHECK(parseValid(json.dump()).patch->title == std::string(18, 'x'));
}

TEST_CASE("A hostile preset never throws (F3)") {
    const Json complete = completeExample();
    std::set<std::string> places; // each member and each entry, as a JSON pointer
    const Json leaves = complete.flatten();
    for (const auto& [leaf, value] : leaves.items())
        for (std::string place = leaf; !place.empty(); place.resize(place.rfind('/')))
            places.insert(place);
    REQUIRE(places.contains("/patch/knobs/0"));
    const TrackVersion source = makeSource();
    int errors = 0;
    for (const std::string& place : places) {
        Json json = complete;
        json[Json::json_pointer(place)] = "@HERE@";
        const std::string text = json.dump();
        const std::size_t at = text.find("\"@HERE@\"");
        REQUIRE(at != std::string::npos);
        for (const std::string& wrong :
             {std::string("null"), std::string("true"), std::string("-1"), std::string("1e308"),
              std::string("1e999"), std::string("\"\""), std::string("\"\xff\xfe\""), std::string("[]"),
              std::string("{}"), std::string("[null,{},[[1]]]"), std::string(5000, '['),
              std::string(5000, '[') + std::string(5000, ']')}) {
            const std::string bad = text.substr(0, at) + wrong + text.substr(at + 8);
            INFO(place << " = " << wrong.substr(0, 20));
            PresetLoadResult result;
            REQUIRE_NOTHROW(result = parsePreset(bad));
            REQUIRE(result.preset.has_value() == result.error.empty());
            errors += result.preset ? 0 : 1;
            if (!result.preset)
                continue;
            REQUIRE((result.preset->patch || result.preset->composition));
            const Preset again = parseValid(writePreset(*result.preset)); // it can be written again
            CHECK(again == *result.preset);
            CHECK(countNotes(joinPreset(again, &source, {}).version.part) > 0);
        }
    }
    CHECK(errors > 100);
}

TEST_CASE("A hostile preset with a long list does not stop the message thread (F3, P3)") {
    const std::string entry = GENERATE("{}", "[]", "0", R"({"a":{}})", R"({"a":1,"b":[0]})");
    CAPTURE(entry);
    const std::string preset = kPatchExample;
    std::string list = "[" + entry;
    while (list.size() + entry.size() + preset.size() < kMaxPresetBytes - 100)
        list += "," + entry;
    const std::string text = "{\"extra\": " + list + "]," + preset.substr(1);
    REQUIRE(text.size() < kMaxPresetBytes);
    const auto start = std::chrono::steady_clock::now();
    CHECK(parseValid(text) == parseValid(preset));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5)); // usually below 0.1 seconds
}

// --- the join. Each member has a different value in the two versions ---

TEST_CASE("A preset with both halves takes nothing from the track (F3)") {
    const Preset preset = stored(PresetContent::patchAndComposition);
    const TrackVersion source = makeSource();
    CHECK(joinPreset(preset, &source, {1, ScaleType::major}).version ==
          joinPreset(preset, nullptr, {}).version);
}

TEST_CASE("A patch keeps the notes and the steps of the track (F3)") {
    const TrackVersion source = makeSource();
    const JoinResult joined = joinPreset(stored(PresetContent::patch), &source, {1, ScaleType::major});
    const TrackVersion& version = joined.version;
    const TrackVersion patch = makeStored();
    CHECK(joined.note.empty());
    CHECK(version.origin == VersionOrigin::preset);
    CHECK(version.prompt == patch.prompt);
    CHECK(version.backendId == patch.backendId);
    CHECK(version.provider == patch.provider);
    CHECK(version.model == patch.model);
    CHECK_FALSE(version.adaptedFrom);
    CHECK(version.part.title == patch.part.title);
    CHECK(version.part.code == patch.part.code);
    CHECK(version.part.knobs == withoutLocks(patch.part.knobs)); // also the knob that the track locks

    // All members of the composition, and the saved notes for "Reset notes".
    PatternData expected = patternOf(source);
    REQUIRE(expected.stepSettings.size() == 2);
    expected.stepSettings.pop_back(); // it had only a value of a knob with a different range
    expected.stepSettings[0].values[2].reset(); // the unit is different
    CHECK(patternOf(version) == expected);
    CHECK(version.part.stepSettings[0].values[0] == 200.0); // the starting value of the knob does not count
}

TEST_CASE("Between 4 and 16 knobs, a patch removes the step values of the track (F3, F7)") {
    const bool toPages = GENERATE(false, true);
    CAPTURE(toPages);
    const TrackVersion patch = toPages ? makeStored16() : makeStored();
    TrackVersion source = toPages ? makeStored() : makeStored16();
    std::copy_n(patch.part.knobs.begin(), 4, source.part.knobs.begin()); // the places are still different
    source.part.stepSettings = {makeStepValue(0, 1, source.part.knobs[1].max), makeStepValue(2, 0, 300.0)};
    source.part.stepSettings[0].shift = 0.25;
    const TrackVersion joined =
        joinPreset(makePreset(patch, PresetContent::patch), &source, source.part.scale).version;
    CHECK(joined.part.knobs == withoutLocks(patch.part.knobs));
    PatternData expected = patternOf(source);
    expected.stepSettings.resize(1);
    expected.stepSettings[0].values = {};
    CHECK(patternOf(joined) == expected);

    // A composition has no knob values. The sound of the track keeps its number of knobs and its locks.
    const TrackVersion kept =
        joinPreset(makePreset(patch, PresetContent::composition), &source, source.part.scale).version;
    CHECK(kept.part.knobs == source.part.knobs);
    for (const StepSettings& settings : kept.part.stepSettings)
        CHECK(settings.values == StepSettings{}.values);
}

TEST_CASE("A composition keeps the sound of the track (F3)") {
    const TrackVersion source = makeSource();
    const JoinResult joined = joinPreset(stored(PresetContent::composition), &source, {1, ScaleType::major});
    const TrackVersion& version = joined.version;
    CHECK(joined.note.empty());
    CHECK(version.origin == VersionOrigin::preset);
    CHECK(version.prompt == source.prompt);
    CHECK(version.backendId == source.backendId);
    CHECK(version.provider == source.provider);
    CHECK(version.model == source.model);
    CHECK(version.adaptedFrom == source.adaptedFrom);
    CHECK(version.part.title == source.part.title);
    CHECK(version.part.code == source.part.code);
    CHECK(version.part.knobs == source.part.knobs); // with the locks

    PatternData expected = patternOf(makeStored());
    expected.modelNotes.reset();
    expected.stepSettings.pop_back();
    expected.stepSettings[0].values = {};
    CHECK(patternOf(version) == expected);
}

TEST_CASE("A patch without notes on the track gets the test pattern (F3)") {
    const bool isPitched = GENERATE(true, false);
    const int root = GENERATE(0, 11);
    const Scale scale{root, ScaleType::dorian};
    TrackVersion patch = makeStored();
    patch.part.pitched = isPitched;
    TrackVersion silent = makeSource();
    const TrackVersion* source = nullptr;
    SECTION("no version") {}
    SECTION("a version without a note") {
        silent.part.notes.clear();
        source = &silent;
    }
    SECTION("a version with notes only after its end") {
        silent.part.steps = 1;
        source = &silent;
    }
    const JoinResult joined = joinPreset(stored(PresetContent::patch, patch), source, scale);
    PatternData expected;
    expected.pitched = isPitched;
    expected.scale = scale;
    expected.bars = 1;
    expected.steps = 16;
    if (isPitched)
        expected.notes = {{0.0, 0.9, 48 + root, 0.9},
                          {1.0, 0.45, 48 + root, 0.8},
                          {2.0, 0.9, 60 + root, 0.9},
                          {3.0, 0.45, 48 + root, 0.8}};
    else
        expected.notes = {{0.0, 0.25, 36, 0.9}, {0.0, 0.25, 42, 0.5}, {0.5, 0.25, 42, 0.5},
                          {1.0, 0.25, 38, 0.8}, {1.0, 0.25, 42, 0.5}, {1.5, 0.25, 42, 0.5},
                          {2.0, 0.25, 36, 0.9}, {2.0, 0.25, 42, 0.5}, {2.5, 0.25, 42, 0.5},
                          {3.0, 0.25, 39, 0.8}, {3.0, 0.25, 42, 0.5}, {3.5, 0.25, 46, 0.6}};
    CHECK(patternOf(joined.version) == expected); // no mutes, no settings and no saved notes
    CHECK(joined.version.part.title == "Stored");
    CHECK(joined.note == "The track had no notes, so GrooveLM added a test pattern.");
}

TEST_CASE("The user sees a mix of drums and pitched notes (F3)") {
    const std::string drumPatch = "The patch is for drums, but the notes are pitched.";
    const std::string pitchedPatch = "The patch is for pitched notes, but the notes are drums.";
    TrackVersion pitched = makeStored();
    TrackVersion drums = makeStored();
    drums.part.pitched = false;
    const auto noteOf = [](const TrackVersion& preset, PresetContent content, const TrackVersion& source) {
        const JoinResult joined = joinPreset(stored(content, preset), &source, {});
        const bool hasNotesOfPreset = content != PresetContent::patch;
        CHECK(joined.version.part.pitched == (hasNotesOfPreset ? preset : source).part.pitched);
        return joined.note;
    };
    using enum PresetContent;
    CHECK(noteOf(drums, patch, pitched) == drumPatch);
    CHECK(noteOf(pitched, patch, drums) == pitchedPatch);
    CHECK(noteOf(drums, composition, pitched) == pitchedPatch);
    CHECK(noteOf(pitched, composition, drums) == drumPatch);
    CHECK(noteOf(drums, patch, drums).empty());
    CHECK(noteOf(pitched, composition, pitched).empty());
    CHECK(noteOf(drums, patchAndComposition, pitched).empty());
}

TEST_CASE("After a mix, the message still compares the notes with the kind of the sound (F3)") {
    const bool isPitchedSound = GENERATE(true, false);
    CAPTURE(isPitchedSound);
    const std::string mix = isPitchedSound ? "The patch is for pitched notes, but the notes are drums."
                                           : "The patch is for drums, but the notes are pitched.";
    TrackVersion same = makeStored();
    same.part.pitched = isPitchedSound;
    TrackVersion other = makeStored();
    other.part.pitched = !isPitchedSound;
    const auto join = [](const TrackVersion& preset, PresetContent content, const TrackVersion& source) {
        return joinPreset(stored(content, preset), &source, {});
    };
    using enum PresetContent;
    const JoinResult first = join(other, composition, same);
    CHECK(first.note == mix);
    CHECK(first.version.part.pitched != isPitchedSound); // the notes decide about a change of the scale (T5)
    CHECK(join(other, composition, first.version).note == mix); // the mix is still there
    const JoinResult fits = join(same, composition, first.version);
    CHECK(fits.note.empty());
    CHECK_FALSE(fits.version.part.mixed);

    // A save of the mixed track has the kind of the sound, and the kind of the notes.
    const Preset patchOnly = stored(patch, first.version);
    CHECK(patchOnly.patch->pitched == isPitchedSound);
    CHECK(countNotes(joinPreset(patchOnly, nullptr, {}).version.part) == (isPitchedSound ? 4 : 12));
    const JoinResult both = join(first.version, patchAndComposition, same);
    CHECK(both.note == mix);
    CHECK(both.version.part.mixed);
    CHECK(join(same, patch, first.version).note == mix); // the notes of the mix with a different sound
    CHECK(join(other, patch, first.version).note.empty());
}
