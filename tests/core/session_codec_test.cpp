#include "SixteenKnobs.h"
#include "octet/core/PartJson.h"
#include "octet/core/SessionCodec.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <random>
#include <set>

using namespace octet;
using namespace octet::test;
using Json = nlohmann::json;

namespace {

std::vector<StepSettings> makeStepSettings() {
    StepSettings first;
    first.shift = -0.25;
    first.values[2] = 1.0 / 7.0;
    StepSettings second;
    second.step = 4;
    second.retrig = {RetrigRate::r32t, 2, -0.5};
    second.condition = {StepCondition::Kind::probability, 30, 1, 2, true};
    StepSettings third;
    third.step = 100; // after the end of the track
    third.condition = {StepCondition::Kind::ratio, 50, 1, 4, false};
    return {first, second, third};
}

/// The session as GrooveLM wrote it before each track had its own length.
Json toVersion1(Json json) {
    json["version"] = 1;
    for (Json& track : json["tracks"])
        for (Json& version : track["versions"]) {
            version.erase("modelNotes");
            version["part"].erase("steps");
            version["part"].erase("stepSettings");
        }
    return json;
}

/// The session as GrooveLM wrote it before F7. All parts must have 4 knobs.
Json toVersion2(Json json) {
    json["version"] = 2;
    return json;
}

TrackVersion makeVersion(int number) {
    TrackVersion version;
    version.number = number;
    version.prompt = "prompt " + std::to_string(number);
    version.backendId = "csound";
    version.provider = "agent";
    version.model = "model-1";
    version.origin = VersionOrigin::repaired;
    version.part.title = "Part " + std::to_string(number);
    version.part.code = {{"voice", "aL = 0\naR = 0"}, {"fx", ""}};
    version.part.notes = {{0.0, 0.5, 48, 0.9}, {1.0 / 3.0, 0.1, 51, 0.7}};
    version.part.knobs[2] = {"Decay", 0.05, 2.5, 0.16, 1.0 / 3.0, "s", true};
    version.part.notes.push_back({7.5, 0.25, 53, 0.6}); // after the end of the track
    version.part.bars = 2;
    version.part.steps = 20;
    version.part.stepSettings = makeStepSettings();
    version.modelNotes = NoteSet{{{0.0, 0.5, 48, 0.9}, {4.0, 0.5, 50, 0.9}}, {1, ScaleType::major}, 1, 12};
    version.part.scale = {3, ScaleType::dorian};
    version.part.mutedSteps = {1, 31};
    version.part.gain = 0.1 + 0.2;
    return version;
}

Track makeTrack(std::uint64_t id, int slot, int versions) {
    Track track;
    track.id = id;
    track.slot = slot;
    track.prompt = "edited prompt";
    track.volume = 0.7;
    track.pan = -1.0 / 3.0;
    track.mute = true;
    track.solo = true;
    for (int i = 1; i <= versions; ++i)
        track.versions.push_back(makeVersion(i));
    track.currentVersion = versions - 1;
    if (versions > 0)
        track.adapt = true; // it had its first sound (F4)
    return track;
}

Session makeSession() {
    Session session;
    session.tempo = 123.456789;
    session.scale = {10, ScaleType::minorPentatonic};
    session.bars = 8;
    session.tracks = {makeTrack(7, 3, 3), makeTrack(2, 0, 1), makeTrack(4, 15, 0)};
    session.nextTrackId = 12;
    return session;
}

Json toJson(const Session& session) {
    return Json::parse(saveSession(session));
}

Session load(const Json& json) {
    const auto result = loadSession(json.dump());
    INFO(result.error);
    REQUIRE(result.session);
    CHECK(result.error.empty());
    return *result.session;
}

void requireFailure(std::string_view text) {
    const auto result = loadSession(text);
    REQUIRE_FALSE(result.session);
    REQUIRE_FALSE(result.error.empty());
}

/// The rules that all other modules trust.
bool isConsistent(const Session& session) {
    std::set<std::uint64_t> ids;
    std::set<int> slots;
    bool good = session.tempo >= kMinTempo && session.tempo <= kMaxTempo && session.tracks.size() <= 16 &&
                ((session.bars >= 1 && session.bars <= 4) || session.bars == kLegacyBars) &&
                session.scale.root >= 0 && session.scale.root <= 11;
    for (const Track& track : session.tracks) {
        const int count = static_cast<int>(track.versions.size());
        good = good && ids.insert(track.id).second && track.id > 0 && track.id < session.nextTrackId;
        good = good && slots.insert(track.slot).second && track.slot >= 0 && track.slot < kMaxTracks;
        good = good && track.volume >= 0.0 && track.volume <= 1.0 && track.pan >= -1.0 && track.pan <= 1.0;
        std::map<std::string, int> countOf;
        for (const TrackVersion& version : track.versions)
            good = good && ++countOf[version.backendId] <= kMaxVersions;
        for (const auto& [backendId, number] : track.shownVersions)
            good = good && countOf.contains(backendId) && number >= -1;
        good = good && track.currentVersion >= -1 && track.currentVersion < count;
        for (std::size_t i = 1; i < track.versions.size(); ++i)
            good = good && track.versions[i - 1].number < track.versions[i].number;
        for (const TrackVersion& version : track.versions) {
            for (const Note& n : version.part.notes)
                good = good && n.start >= 0.0 && n.start < 32.0;
            good = good && version.part.steps >= 1 &&
                   version.part.steps <= version.part.bars * kStepsPerBar;
            for (const Knob& k : version.part.knobs)
                good = good && k.min < k.max && k.value >= k.min && k.value <= k.max;
        }
    }
    return good;
}

} // namespace

TEST_CASE("Saving and loading a session loses nothing (D4, H6)") {
    const Session session = makeSession();
    const auto result = loadSession(saveSession(session));
    REQUIRE(result.session);
    CHECK(*result.session == session);
    CHECK(saveSession(*result.session) == saveSession(session));
}

/// The third version of the first track has 16 knobs and a step value for each of them.
Session makeSessionWithPages() {
    Session session = makeSession();
    Part& part = session.tracks[0].versions[2].part;
    part.knobs = makeSixteenKnobs();
    part.knobs[4].locked = part.knobs[15].locked = true;
    part.stepSettings.clear();
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        part.stepSettings.push_back(
            makeStepValue(static_cast<int>(3 * i), i, part.knobs[i].fromNormalised(1.0 / 3.0)));
    return session;
}

TEST_CASE("A session with sounds of 4 and of 16 knobs loses nothing (D4, F7)") {
    const Session session = makeSessionWithPages();
    const std::string text = saveSession(session);
    CHECK(loadSession(text).session == session);
    const Json json = Json::parse(text);
    CHECK(json["version"] == 3);
    const Json& versions = json["tracks"][0]["versions"];
    CHECK(versions[1]["part"]["knobs"].size() == 4);
    CHECK(versions[1]["part"]["stepSettings"][0]["values"].size() == 4);
    CHECK(versions[2]["part"]["knobs"].size() == 16);
    CHECK(versions[2]["part"]["stepSettings"][15]["values"].size() == 16);
}

TEST_CASE("A session of version 2 opens without a loss (D4, F7)") {
    const Session session = makeSession(); // all parts have 4 knobs
    Json json = toVersion2(toJson(session));
    CHECK(load(json) == session);
    // Such a file never has more knobs. A version of today would read them as 16.
    Json& part = json["tracks"][0]["versions"][0]["part"];
    part["knobs"].push_back(part["knobs"][2]);
    CHECK(load(json) == session);
    json["version"] = 1;
    CHECK(load(json).tracks[0].versions[0].part.knobs == session.tracks[0].versions[0].part.knobs);
}

TEST_CASE("In version 3, the length of the list gives the number of the knobs (F7)") {
    Json json = toJson(makeSessionWithPages());
    auto& knobs = json["tracks"][0]["versions"][2]["part"]["knobs"];
    const Json all = knobs;
    const KnobList expected = makeSessionWithPages().tracks[0].versions[2].part.knobs;
    for (std::size_t count = 0; count <= 20; ++count) {
        CAPTURE(count);
        knobs = Json::array();
        for (std::size_t i = 0; i < count; ++i)
            knobs.push_back(all[i % all.size()]);
        const KnobList loaded = load(json).tracks[0].versions[2].part.knobs;
        CHECK(loaded.size() == (count <= 4 ? 4 : 16));
        for (std::size_t i = 0; i < loaded.size(); ++i)
            CHECK(loaded[i] == (i < count ? expected[i] : Knob{}));
    }
    for (const Json& wrong : {Json(), Json(16), Json::object(), Json("knobs")}) { // a session always opens
        knobs = wrong;
        CHECK(load(json).tracks[0].versions[2].part.knobs == KnobList());
    }
}

TEST_CASE("New and empty sessions round trip") {
    CHECK(loadSession(saveSession(makeNewSession("csound"))).session == makeNewSession("csound"));
    CHECK(loadSession(saveSession(Session{})).session == Session{});
}

TEST_CASE("The file has the checkbox for the harmony only if it is off (F2)") {
    Session session = makeSession();
    session.tracks[1].matchHarmony = false;
    Json json = toJson(session);
    CHECK_FALSE(json["tracks"][0].contains("matchHarmony"));
    CHECK(json["tracks"][1]["matchHarmony"] == false);
    CHECK(load(json) == session);
    for (const Json& wrong : {Json(true), Json(nullptr), Json(0), Json("false"), Json::array()}) {
        json["tracks"][1]["matchHarmony"] = wrong;
        CHECK(load(json).tracks[1].matchHarmony);
    }
}

TEST_CASE("An explanation stays in the file with its version (F12)") {
    Session session = makeSession();
    session.tracks[0].versions[1].explanation = {"A tone.\n\nA filter.", "A \u00fc rhythm.", "model-2", true};
    session.tracks[1].versions[0].explanation = {"A tone.", "A rhythm.", "", false};
    Json json = toJson(session);
    CHECK(json["version"] == 3); // an older GrooveLM ignores the member
    CHECK_FALSE(json["tracks"][0]["versions"][0].contains("explanation"));
    CHECK(load(json) == session);

    auto& explanation = json["tracks"][0]["versions"][1]["explanation"];
    const Json good = explanation;
    explanation.erase("model");
    explanation["isOutdated"] = "yes";
    const auto loaded = load(json).tracks[0].versions[1].explanation;
    CHECK(loaded == Explanation{"A tone.\n\nA filter.", "A \u00fc rhythm.", "", false});
    for (const char* text : {"soundDesign", "composition"}) // without both texts, there is no explanation
        for (const Json& wrong : {Json(), Json(7), Json(" \n"), Json::array()}) {
            explanation = good;
            explanation[text] = wrong;
            CHECK_FALSE(load(json).tracks[0].versions[1].explanation);
        }
    for (const Json& wrong : {Json(), Json("text"), Json::array(), Json::object()}) {
        explanation = wrong;
        CHECK_FALSE(load(json).tracks[0].versions[1].explanation);
    }
}

TEST_CASE("The states for Adapt survive a save and a load (F4)") {
    Session session = makeSession();
    session.tracks[0].adapt = false;
    session.tracks[0].keepComposition = true;
    session.tracks[0].versions[0].adaptedFrom = "";
    session.tracks[0].versions[1].adaptedFrom = "warm analog pad";
    session.tracks[2].adapt = std::nullopt;
    Json json = toJson(session);
    CHECK(json["tracks"][0]["adapt"] == false);
    CHECK(json["tracks"][1]["adapt"] == true);
    CHECK_FALSE(json["tracks"][2].contains("adapt"));
    CHECK_FALSE(json["tracks"][1].contains("keepComposition"));
    CHECK(json["tracks"][0]["versions"][0]["adaptedFrom"] == "");
    CHECK_FALSE(json["tracks"][0]["versions"][2].contains("adaptedFrom"));
    CHECK(load(json) == session);

    for (const Json& wrong : {Json(1), Json(nullptr), Json("true"), Json::array({"a"})}) {
        json["tracks"][0]["keepComposition"] = wrong;
        json["tracks"][0]["versions"][1]["adaptedFrom"] = wrong == "true" ? Json(1) : wrong;
        CHECK_FALSE(load(json).tracks[0].keepComposition);
        CHECK_FALSE(load(json).tracks[0].versions[1].adaptedFrom);
    }
}

TEST_CASE("In a session from before F4, Adapt is on after the first sound of a track") {
    using enum VersionOrigin;
    struct Row {
        std::vector<VersionOrigin> origins;
        std::optional<bool> adapt;
    };
    for (const Row& row :
         {Row{{}, std::nullopt}, Row{{example}, std::nullopt}, Row{{example, example}, std::nullopt},
          Row{{imported}, true}, Row{{preset}, true}, Row{{generated}, true}, Row{{repaired}, true},
          Row{{example, generated, example}, true}}) {
        Session session = makeSession();
        session.tracks = {makeTrack(1, 0, static_cast<int>(row.origins.size()))};
        for (std::size_t i = 0; i < row.origins.size(); ++i)
            session.tracks[0].versions[i].origin = row.origins[i];
        Json json = toJson(session);
        json["tracks"][0].erase("adapt");
        CHECK(load(json).tracks[0].adapt == row.adapt);
        for (const Json& wrong : {Json(0), Json("false")}) {
            json["tracks"][0]["adapt"] = wrong;
            CHECK(load(json).tracks[0].adapt == row.adapt);
        }
        json["tracks"][0]["adapt"] = false;
        CHECK(load(json).tracks[0].adapt == false);
        json["tracks"][0]["adapt"] = nullptr; // a file with F4, and no version of the user played
        CHECK_FALSE(load(json).tracks[0].adapt);
    }
}

TEST_CASE("Each origin of a version stays in the file") {
    using enum VersionOrigin;
    for (const VersionOrigin origin : {example, imported, preset, generated, repaired}) {
        Session session = makeSession();
        session.tracks[0].versions[0].origin = origin;
        CHECK(load(toJson(session)) == session);
        CHECK(toJson(session)["tracks"][0]["versions"][0]["origin"] == name(origin));
    }
    CHECK(name(preset) == "preset"); // for the state of the track and the version list
}

TEST_CASE("A sound that is for the other kind of notes stays in the file (F3)") {
    Session session = makeSession();
    Part& part = session.tracks[0].versions[0].part;
    CHECK_FALSE(toJson(session)["tracks"][0]["versions"][0]["part"].contains("mixed"));
    part.mixed = true;
    CHECK(load(toJson(session)) == session);
    CHECK(parsePart(writePart(part, "")).part->mixed); // also in a copied track
    PartImportOptions answerOfModel;
    answerOfModel.acceptsSteps = false;
    part.knobs = KnobList(kKnobCount);
    CHECK_FALSE(parsePart(writePart(part, ""), answerOfModel).part->mixed);
}

TEST_CASE("The file tells if no version of the user played before (F4)") {
    Session session = makeSession();
    session.tracks[0].adapt = std::nullopt;
    session.tracks[1].adapt = std::nullopt;
    session.tracks[1].versions[0].origin = VersionOrigin::example;
    const Json json = toJson(session);
    REQUIRE(json["tracks"][0].contains("adapt"));
    CHECK(json["tracks"][0]["adapt"].is_null());
    CHECK_FALSE(json["tracks"][1].contains("adapt")); // only examples
    CHECK(load(json) == session);
}

TEST_CASE("The file starts with the format and has a stable order") {
    const std::string text = saveSession(makeSession());
    CHECK(text.find("\"format\": \"octet-session\"") < text.find("\"version\": 3"));
    CHECK(text.find("\"version\": 3") < text.find("\"tempo\""));
    CHECK(text.find("\"tempo\"") < text.find("\"tracks\""));
}

TEST_CASE("Random numbers in a session round trip exactly") {
    std::mt19937_64 random(3);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    Session session = makeSession();
    for (int i = 0; i < 300; ++i) {
        session.tempo = 60.0 + 120.0 * unit(random);
        session.tracks[0].volume = unit(random);
        session.tracks[0].pan = 2.0 * unit(random) - 1.0;
        session.tracks[0].versions[0].part.notes = {{8.0 * unit(random), 0.02 + unit(random), 60, 0.5}};
        REQUIRE(loadSession(saveSession(session)).session == session);
    }
}

TEST_CASE("Data of a backend that is not installed stays complete (S5)") {
    Session session = makeSession();
    session.backendId = "faust";
    TrackVersion& version = session.tracks[0].versions[0];
    version.backendId = "faust";
    version.part.code = {{"dsp", "process = _;"}};
    CHECK(loadSession(saveSession(session)).session == session);
}

TEST_CASE("A version without notes or code stays in the session") {
    Session session = makeNewSession("csound");
    session.tracks[0].versions.emplace_back().backendId = "csound";
    session.tracks[0].currentVersion = 0;
    CHECK(loadSession(saveSession(session)).session == session);
}

TEST_CASE("A track with versions but no current version stays so (S3)") {
    Session session = makeSession();
    session.tracks[0].currentVersion = -1;
    CHECK(loadSession(saveSession(session)).session == session);
}

TEST_CASE("Text that is not a GrooveLM session fails with a message") {
    for (const char* text :
         {"", "text", "{", "[]", "null", "{}", "{\"format\":\"other\",\"version\":1}",
          "{\"format\":\"octet-session\"}", "{\"format\":\"octet-session\",\"version\":\"1\"}",
          "{\"format\":\"octet-session\",\"version\":0}", "{\"format\":\"octet-session\",\"version\":0.5}",
          "{\"format\":\"octet-session\",\"version\":4}", "{\"format\":\"octet-session\",\"version\":1e300}"})
        requireFailure(text);
    requireFailure(std::string(500'000, '['));
    const auto newer = loadSession("{\"format\":\"octet-session\",\"version\":4}");
    CHECK(newer.error == "A newer version of GrooveLM made this session. Update GrooveLM to open it.");
}

TEST_CASE("Members that are missing get defaults") {
    const auto result = loadSession("{\"format\":\"octet-session\",\"version\":1}");
    REQUIRE(result.session);
    CHECK(*result.session == Session{});
}

TEST_CASE("Text with a null byte at the end loads, because hosts can add one") {
    CHECK(loadSession(saveSession(makeSession()) + std::string(1, '\0')).session == makeSession());
}

TEST_CASE("Bad session values are repaired") {
    Json json = toJson(makeSession());
    json["tempo"] = 1000;
    json["bars"] = 5;
    json["key"] = {{"root", 5}, {"mode", "none"}};
    json["backend"] = 4;
    Session session = load(json);
    CHECK(session.tempo == kMaxTempo);
    CHECK(session.bars == 4);
    CHECK(session.scale == Scale{});
    CHECK(session.backendId == "csound");
    json["tempo"] = -5;
    CHECK(load(json).tempo == kMinTempo);
    json["tempo"] = nullptr;
    CHECK(load(json).tempo == 120.0);
}

TEST_CASE("Only the first 16 tracks are kept") {
    Json json = toJson(makeSession());
    json["tracks"] = Json::array();
    for (int i = 0; i < 20; ++i)
        json["tracks"].push_back({{"id", i + 1}, {"slot", i % 16}});
    const Session session = load(json);
    CHECK(session.tracks.size() == 16);
    CHECK(session.tracks.back().id == 16);
    CHECK(isConsistent(session));
}

TEST_CASE("Duplicate ids and slots are repaired, and correct tracks keep theirs") {
    Json json = toJson(makeSession());
    json["tracks"] = Json::parse(R"([{"id": 5, "slot": 1}, {"id": 5, "slot": 1}, {"id": 0, "slot": 99},
                                     {"id": -3, "slot": "x"}, {"id": 13, "slot": 0}, 7, null])");
    json["nextTrackId"] = 2;
    const Session session = load(json);
    REQUIRE(session.tracks.size() == 5);
    CHECK(session.tracks[0].id == 5);
    CHECK(session.tracks[0].slot == 1);
    CHECK(session.tracks[4].id == 13);
    CHECK(session.tracks[4].slot == 0);
    CHECK(session.tracks[1].id == 14);
    CHECK(session.tracks[1].slot == 2);
    CHECK(isConsistent(session));
}

TEST_CASE("The largest possible ids do not overflow") {
    Json json = toJson(makeSession());
    json["nextTrackId"] = std::numeric_limits<std::uint64_t>::max();
    json["tracks"][0]["id"] = std::numeric_limits<std::uint64_t>::max();
    CHECK(isConsistent(load(json)));
}

TEST_CASE("currentVersion out of range becomes the newest version") {
    Json json = toJson(makeSession());
    for (const Json& bad : {Json(3), Json(-2), Json(1e30), Json("1"), Json(0.5), Json()}) {
        json["tracks"][0]["currentVersion"] = bad;
        CHECK(load(json).tracks[0].currentVersion == 2);
    }
    CHECK(load(json).tracks[2].currentVersion == -1);
}

TEST_CASE("A track keeps the versions of 8 backends at most") {
    Json object = toJson(makeSession());
    Json& track = object["tracks"][0];
    track["versions"] = Json::array();
    for (int i = 0; i < 1000; ++i)
        track["versions"].push_back({{"backend", "b" + std::to_string(i)}, {"part", Json::object()}});
    track["currentVersion"] = 5;
    const Track loaded = load(object).tracks[0];
    REQUIRE(loaded.versions.size() == 8);
    CHECK(loaded.current()->backendId == "b5");
    for (int i = 1; i < 8; ++i)
        CHECK(loaded.versions[static_cast<std::size_t>(i)].backendId == "b" + std::to_string(992 + i));
}

TEST_CASE("The newest 10 versions are kept (G9)") {
    Session session = makeSession();
    session.tracks[0] = makeTrack(7, 3, 14);
    const Track track = load(toJson(session)).tracks[0];
    REQUIRE(track.versions.size() == 10);
    CHECK(track.versions.front().number == 5);
    CHECK(track.current()->number == 14);
}

TEST_CASE("The current version is kept also if it is old") {
    Session session = makeSession();
    session.tracks[0] = makeTrack(7, 3, 14);
    session.tracks[0].currentVersion = 1;
    const Session loaded = load(toJson(session));
    REQUIRE(loaded.tracks[0].versions.size() == 10);
    CHECK(loaded.tracks[0].current()->number == 2);
    CHECK(loaded.tracks[0].versions.back().number == 14);
    CHECK(isConsistent(loaded));
}

TEST_CASE("The limit is for each backend, also for the current version (S3)") {
    Session session = makeSession();
    Track& track = session.tracks[0] = makeTrack(7, 3, 25);
    for (std::size_t i = 0; i < 12; ++i)
        track.versions[i * 2].backendId = "other"; // numbers 1, 3, 5 to 23
    track.currentVersion = 0;
    const Session loaded = load(toJson(session));
    CHECK(isConsistent(loaded));
    const auto& versions = loaded.tracks[0].versions;
    REQUIRE(versions.size() == 20);
    CHECK(loaded.tracks[0].current()->number == 1);
    CHECK(versions[0].number == 1); // the current one of "other" stays: 3 and 5 go
    CHECK(versions[1].number == 7);
    CHECK(versions[2].number == 8); // of "csound" 2, 4 and 6 go
    CHECK(versions.back().number == 25);
}

TEST_CASE("The version that each backend showed is saved (S4)") {
    Session session = makeSession();
    CHECK(saveSession(session).find("\"shown\"") == std::string::npos); // older files do not change
    Track& track = session.tracks[0];
    track.versions[0].backendId = "other";
    track.versions[1].backendId = "third";
    track.shownVersions = {{"other", 1}, {"third", -1}};
    CHECK(loadSession(saveSession(session)).session == session);

    Json json = toJson(session);
    json["tracks"][0]["shown"] = {{"other", 2}, {"third", "2"}, {"csound", 99}, {"none", 1}, {"", -1}};
    CHECK(load(json).tracks[0].shownVersions.empty());
    json["tracks"][0]["shown"] = 5;
    CHECK(load(json).tracks[0].shownVersions.empty());
}

TEST_CASE("Unusable versions are removed, and the current version stays the same") {
    Json json = toJson(makeSession());
    json["tracks"][0]["versions"][0] = 5;
    Track track = load(json).tracks[0];
    REQUIRE(track.versions.size() == 2);
    CHECK(track.current()->number == 3);
    json["tracks"][0]["versions"][2].erase("part");
    track = load(json).tracks[0];
    REQUIRE(track.versions.size() == 1);
    CHECK(track.current()->number == 2);
}

TEST_CASE("Version numbers become ascending and unique") {
    Json json = toJson(makeSession());
    auto& versions = json["tracks"][0]["versions"];
    versions[0]["number"] = 5;
    versions[1]["number"] = 5;
    versions[2]["number"] = std::numeric_limits<int>::max();
    const Session session = load(json);
    CHECK(session.tracks[0].versions[0].number == 5);
    CHECK(session.tracks[0].versions[1].number == 6);
    CHECK(session.tracks[0].versions[2].number == 7);
}

TEST_CASE("Data in a part stays inside its limits") {
    Json json = toJson(makeSession());
    auto& track = json["tracks"][0];
    track["volume"] = 9;
    track["pan"] = -9;
    auto& version = track["versions"][0];
    version["origin"] = "unknown";
    auto& part = version["part"];
    part["notes"] = Json::parse(R"([{"t": 3, "note": 60}, {"t": 1, "note": 61}, {"t": 99, "note": 60}])");
    part["off"] = {9, 3, 3, 500};
    part["knobs"][0] = {{"min", 9}, {"max", 1}, {"value", 50}};
    const Session session = load(json);
    CHECK(session.tracks[0].volume == 1.0);
    CHECK(session.tracks[0].pan == -1.0);
    const TrackVersion& loaded = session.tracks[0].versions[0];
    CHECK(loaded.origin == VersionOrigin::imported);
    REQUIRE(loaded.part.notes.size() == 2);
    CHECK(loaded.part.notes[0].pitch == 61);
    CHECK(loaded.part.mutedSteps == std::vector<int>{3, 9});
    CHECK(loaded.part.knobs[0].value == 1.0);
}

TEST_CASE("A saved part without pitched flag or knobs opens, because old files must not get lost") {
    Json json = toJson(makeSession());
    auto& part = json["tracks"][0]["versions"][0]["part"];
    for (const char* key : {"pitched", "knobs", "title", "bars"})
        part.erase(key);
    part["notes"].push_back({{"t", 31}, {"note", 60}});
    part["gain"] = 0.0001;
    const Session session = load(json);
    const Part& loaded = session.tracks[0].versions[0].part;
    CHECK(loaded.pitched);
    CHECK(loaded.knobs[3].max == 1.0);
    CHECK(loaded.steps == 20);
    CHECK(loaded.notes.back().start == 31.0);
    CHECK(loaded.bars == session.bars); // the length of a saved part does not come from its notes
    CHECK(loaded.gain == 0.0001);
}

TEST_CASE("A session of version 1 plays the same steps as before (T6)") {
    Session session = makeSession();
    const auto stepsWith = [&](int partBars, int sessionBars) {
        session.bars = sessionBars;
        for (TrackVersion& version : session.tracks[0].versions)
            version.part.bars = partBars;
        const Session loaded = load(toVersion1(toJson(session)));
        CHECK(loaded.bars == sessionBars);
        for (const TrackVersion& version : loaded.tracks[0].versions) {
            CHECK(version.part.bars == partBars);
            CHECK(version.part.steps == loaded.tracks[0].versions[0].part.steps);
            CHECK(version.part.stepSettings.empty());
            CHECK_FALSE(version.modelNotes);
        }
        return loaded.tracks[0].versions[0].part.steps;
    };
    for (const int partBars : {1, 2, 4, 8})
        for (const int sessionBars : {1, 2, 4, 8})
            CHECK(stepsWith(partBars, sessionBars) == std::min(partBars, sessionBars) * 16);
}

TEST_CASE("The notes after the bars of a part stay from version 2 on") {
    const auto partOf = [](const Json& json) { return load(json).tracks[0].versions[0].part; };
    Json json = toJson(makeSession());
    auto& part = json["tracks"][0]["versions"][0]["part"];
    part["bars"] = 1; // the note at beat 7.5 is on the second page
    part["off"] = {15, 16, 127};
    CHECK(partOf(json).notes.size() == 3);
    CHECK(partOf(json).steps == 16);
    CHECK(partOf(json).mutedSteps == std::vector<int>{15, 16, 127});
    json = toVersion1(json);
    CHECK(partOf(json).notes.size() == 2);
    CHECK(partOf(json).mutedSteps == std::vector<int>{15});
}

TEST_CASE("The notes of the model stay inside their limits") {
    Json json = toJson(makeSession());
    auto& version = json["tracks"][0]["versions"][0];
    version["modelNotes"] = Json::parse(R"({"bars": 1, "steps": 99, "notes": [{"t": 40, "note": 60}, 5]})");
    CHECK(load(json).tracks[0].versions[0].modelNotes == NoteSet{{}, {3, ScaleType::dorian}, 1, 16});
    version["modelNotes"] = 5;
    CHECK_FALSE(load(json).tracks[0].versions[0].modelNotes);
}

TEST_CASE("A version without changed notes has no notes of the model in the file") {
    Session session = makeSession();
    session.tracks[1].versions[0].modelNotes.reset();
    const Json json = toJson(session);
    CHECK_FALSE(json["tracks"][1]["versions"][0].contains("modelNotes"));
    CHECK(json["tracks"][0]["versions"][0].contains("modelNotes"));
}

TEST_CASE("Values that JSON cannot hold do not make a file that does not load") {
    Session session = makeSession();
    session.tempo = std::numeric_limits<double>::quiet_NaN();
    session.tracks[0].volume = std::numeric_limits<double>::infinity();
    session.tracks[0].prompt = "bad \xFF byte";
    const auto result = loadSession(saveSession(session));
    REQUIRE(result.session);
    CHECK(isConsistent(*result.session));
}

TEST_CASE("Random damage gives a consistent session or a message") {
    std::mt19937 random(11);
    const std::string source = saveSession(makeSession());
    int accepted = 0;
    int wrong = 0;
    for (int i = 0; i < 5'000; ++i) {
        std::string text = source;
        for (int edits = 0; edits < 4; ++edits) {
            const auto at = random() % text.size();
            text[at] = random() % 4 ? "0123456789-e.,"[random() % 14] : static_cast<char>(random() % 256);
        }
        const auto result = loadSession(text);
        accepted += result.session.has_value();
        wrong += result.session ? !isConsistent(*result.session) : result.error.empty();
    }
    CHECK(accepted > 0);
    CHECK(wrong == 0);
}
