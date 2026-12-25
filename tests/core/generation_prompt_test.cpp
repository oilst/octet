#include "FakeBackend.h"
#include "octet/core/GenerationPrompt.h"
#include "octet/core/PartJson.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <nlohmann/json.hpp>

using namespace octet;
using namespace octet::test;

namespace {

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

Track makeTrack(std::uint64_t id, Part part, std::string prompt) {
    Track track;
    track.id = id;
    track.slot = static_cast<int>(id);
    TrackVersion version;
    version.prompt = std::move(prompt);
    version.part = std::move(part);
    track.versions.push_back(std::move(version));
    track.currentVersion = 0;
    return track;
}

/// A session with an empty track.
Session makeSession() {
    Session session = makeNewSession("fake");
    session.tempo = 97.5;
    session.scale = {9, ScaleType::dorian};
    session.bars = 2;
    return session;
}

/// All objects of a schema must forbid other members and must require all of theirs.
void checkObjects(const nlohmann::json& schema) {
    if (schema.is_object() && schema.value("type", "") == "object") {
        CHECK(schema.at("additionalProperties") == false);
        CHECK(schema.at("required").size() == schema.at("properties").size());
    }
    if (schema.is_structured())
        for (const auto& child : schema)
            checkObjects(child);
}

} // namespace

TEST_CASE("The request has the tempo, the scale and the loop length (G3)") {
    const Session session = makeSession();
    const std::string text = writingRequest(session, session.tracks[0], "warm pad");
    CHECK(contains(text, "\"warm pad\""));
    CHECK(contains(text, "97.5 beats per minute"));
    CHECK(contains(text, "A dorian. Its notes: A B C D E F# G."));
    CHECK(contains(text, "2 bars, which is 8 beats"));
    CHECK(contains(text, "before beat 8"));
    CHECK(contains(text, "There are no other tracks"));
    CHECK_FALSE(contains(text, "LOCKED"));
}

TEST_CASE("The request has a summary of the other tracks that show a version (G3)") {
    Session session = makeSession();
    session.scale = {};
    Part drums = FakeBackend::makePart("Beat");
    drums.pitched = false;
    drums.notes = {{0.0, 0.25, 36, 0.8}, {1.0, 0.25, 38, 0.8}, {2.0, 0.25, 36, 0.8}};
    session.tracks.push_back(makeTrack(2, FakeBackend::makePart("Pad \"one\""), "a wide pad"));
    session.tracks.push_back(makeTrack(3, drums, ""));
    session.tracks.push_back(makeTrack(4, FakeBackend::makePart("Hidden"), "hidden"));
    session.tracks.back().currentVersion = -1;

    const std::string text = writingRequest(session, session.tracks[0], "bass");
    CHECK(contains(
        text,
        R"(- "Pad \"one\"": 4 notes in 1 bar, pitched, MIDI notes from 60 (C4) to 70 (A#4), prompt "a wide pad")"));
    CHECK(contains(
        text,
        R"(- "Beat": 3 notes in 1 bar, drums or sounds without a pitch, General MIDI drum numbers 36 38)"));
    CHECK_FALSE(contains(text, "Hidden"));

    // The track that is generated is not one of the other tracks.
    CHECK_FALSE(contains(writingRequest(session, session.tracks[1], "pad"), "Pad"));
}

TEST_CASE("The request asks for 4 bars at most") {
    Session session = makeSession();
    session.bars = kLegacyBars;
    CHECK(contains(writingRequest(session, session.tracks[0], "pad"), "- Loop: 4 bars, which is 16 beats."));
    session.bars = 1;
    CHECK(contains(writingRequest(session, session.tracks[0], "pad"), "- Loop: 1 bar, which is 4 beats."));
}

TEST_CASE("The summary has the length and the notes that play (T6, T8)") {
    Session session = makeSession();
    Part part = FakeBackend::makePart("Pad"); // one note on each beat of one bar
    part.scale = session.scale;
    const auto summary = [&] {
        session.tracks.resize(1);
        session.tracks.push_back(makeTrack(2, part, ""));
        return writingRequest(session, session.tracks[0], "bass");
    };
    part.steps = 12;
    CHECK(contains(summary(), "\"Pad\": 3 notes in 12 steps, pitched, MIDI notes from 60 (C4) to 67 (G4)"));
    part.mutedSteps = {8};
    CHECK(contains(summary(), "\"Pad\": 2 notes in 12 steps, pitched, MIDI notes from 60 (C4) to 63 (D#4)"));
    part.steps = 16;
    part.mutedSteps = {0, 4, 8, 12};
    CHECK(contains(summary(), "\"Pad\": 0 notes in 1 bar"));

    part.mutedSteps.clear();
    part.bars = 4;
    part.steps = 64;
    part.notes[3].start = 9.0; // after the end of the session
    CHECK(contains(summary(), "\"Pad\": 3 notes in 2 bars, pitched"));
}

TEST_CASE("The summary does not have the prompt of an imported part (G2)") {
    Session session = makeSession();
    session.tracks.push_back(makeTrack(2, FakeBackend::makePart("Lead"), "lead like Somebody"));
    session.tracks.back().versions[0].origin = VersionOrigin::imported; // nobody looked for names in its text
    const std::string text = writingRequest(session, session.tracks[0], "bass");
    CHECK(contains(text, "- \"Lead\": 4 notes in 1 bar, pitched"));
    CHECK_FALSE(contains(text, "Somebody"));
}

TEST_CASE("The summary has the notes that the session scale gives (T5)") {
    Session session = makeSession();
    session.scale = {2, ScaleType::minor};
    session.tracks.push_back(makeTrack(2, FakeBackend::makePart("Pad"), "")); // written in C minor
    CHECK(contains(writingRequest(session, session.tracks[0], "bass"), "from 62 (D4) to 72 (C5)"));
}

TEST_CASE("The text for the locked knobs has only these knobs (K4)") {
    Part part = FakeBackend::makePart("Old");
    CHECK(describeLockedKnobs(part).empty());
    part.knobs[2] = {"Cutoff", 200.0, 8000.0, 1000.0, 2500.0, "Hz", true};
    const std::string text = describeLockedKnobs(part);
    CHECK(contains(text, "LOCKED KNOBS"));
    CHECK(contains(text, R"(- Knob 3 (kK3): label "Cutoff", min 200, max 8000, value 2500, unit "Hz")"));
    CHECK_FALSE(contains(text, "Knob A"));

    // The controller adds this text, because it knows which version gives the locks.
    Session session = makeSession();
    session.tracks[0] = makeTrack(1, part, "old");
    CHECK_FALSE(contains(writingRequest(session, session.tracks[0], "new"), "LOCKED"));
}

TEST_CASE("The instructions have the reference text at the end") {
    const std::string text = writingInstructions("The reference");
    CHECK(text.ends_with("The reference"));
    CHECK(text == writingInstructions("The reference")); // the provider can keep it in a cache
}

TEST_CASE("The schemas are correct JSON with closed objects (G4)") {
    checkObjects(nlohmann::json::parse(partSchema()));
    checkObjects(nlohmann::json::parse(nameSchema()));
    const auto part = nlohmann::json::parse(partSchema());
    for (const char* member : {"title", "pitched", "voice", "fx", "notes", "knobs"})
        CHECK(part.at("properties").contains(member));
}

TEST_CASE("A repair request has the error and the previous answer (G6)") {
    const std::string text = repairRequest("THE REQUEST", "Line 3: unknown opcode", "{\"title\":\"Old\"}");
    CHECK(text.starts_with("THE REQUEST"));
    CHECK(contains(text, "Line 3: unknown opcode"));
    CHECK(contains(text, "{\"title\":\"Old\"}"));
}

TEST_CASE("A long text is cut at the start of a character") {
    std::string prompt(kMaxPromptBytes - 1, 'a');
    prompt += "\xC3\xA4 end"; // the two bytes of one letter are on both sides of the limit
    const std::string request = nameRequest(prompt);
    CHECK(contains(request, std::string(kMaxPromptBytes - 1, 'a') + "\""));
    CHECK_FALSE(contains(request, "end"));
    CHECK(contains(nameRequest("bad \xFF byte"), "bad "));
}

TEST_CASE("The schema has no empty text in a list, because some models refuse it") {
    CHECK_FALSE(contains(partSchema(), R"("")"));
    CHECK(contains(partSchema(), R"("none")"));
}

TEST_CASE("The instructions for the names have no limit that a request can break") {
    // A model thought for minutes about "without a change" and "400 characters at most" for a long request.
    CHECK_FALSE(contains(nameInstructions(), "characters"));
    CHECK(contains(nameInstructions(), "\"prompt\" is an empty text"));
}

TEST_CASE("The answer of the first step (G2)") {
    SECTION("with a replacement") {
        const auto answer =
            parseNameAnswer(R"({"prompt":"soft French house bass","replaced":true})", "X bass");
        CHECK(answer.ok);
        CHECK(answer.replaced);
        CHECK(answer.prompt == "soft French house bass");
    }
    SECTION("without a replacement, the text of the user stays exactly") {
        const auto answer = parseNameAnswer(
            GENERATE(R"({"prompt":"Warm pad.","replaced":false})", R"({"prompt":"","replaced":false})"),
            "warm  pad");
        CHECK(answer.ok);
        CHECK_FALSE(answer.replaced);
        CHECK(answer.prompt == "warm  pad");
    }
    SECTION("with text around the object") {
        CHECK(parseNameAnswer("Here it is:\n{\"prompt\":\"a\",\"replaced\":true}\nDone.", "b").prompt == "a");
    }
    SECTION("not usable") {
        for (const char* text : {"", "no JSON", "}{", "[]", "{\"prompt\":\"a\"}", "{\"replaced\":true}",
                                 R"({"prompt":" ","replaced":true})", R"({"prompt":"a","replaced":"yes"})"}) {
            CAPTURE(text);
            CHECK_FALSE(parseNameAnswer(text, "b").ok);
        }
    }
}
