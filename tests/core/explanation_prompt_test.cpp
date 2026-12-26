// The texts of the explanation of a sound: the request, the parser and the line with the modules (F12).
#include "FakeBackend.h"
#include "octet/core/ExplanationPrompt.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <nlohmann/json.hpp>
#include <string>

using namespace octet;
using namespace octet::test;

namespace {

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

const SoundModule kFirst{"syn_one", "Alpha", "Ann", "makes a tone"};
const SoundModule kSecond{"syn_two", "Alpha", "Ann", "makes a chord"};
const SoundModule kThird{"fx_three", "Beta", "Bob", "a reverb"};
const SoundModule kFourth{"fx_four", "Gamma", "Ann", "an echo"};

Track makeTrack(std::uint64_t id, const std::string& title) {
    Track track;
    track.id = id;
    track.slot = static_cast<int>(id) - 1;
    TrackVersion version;
    version.prompt = "prompt of " + title;
    version.backendId = "fake";
    version.origin = VersionOrigin::generated;
    version.part = FakeBackend::makePart(title);
    version.part.code = {{"voice", "; secret comment\ntone \"x\""}, {"fx", "echo"}};
    track.versions.push_back(std::move(version));
    track.currentVersion = 0;
    return track;
}

/// Two tracks. The tests explain the first one.
struct Rig {
    Rig() {
        session.backendId = "fake";
        session.tempo = 97.5;
        session.scale = {0, ScaleType::minor};
        session.tracks = {makeTrack(1, "Lead"), makeTrack(2, "Bass")};
    }
    TrackVersion& version() { return *session.tracks[0].current(); }
    std::string request() const { return explanationRequest(session, session.tracks[0], backend); }

    FakeBackend backend;
    Session session;
};

std::string answer(const std::string& soundDesign, const std::string& composition) {
    return nlohmann::json{{"soundDesign", soundDesign}, {"composition", composition}}.dump();
}

/// The sound design after the parser.
std::string parsed(const std::string& text) {
    const auto explanation = parseExplanation(answer(text, "Good."));
    return explanation ? explanation->soundDesign : "refused";
}

} // namespace

TEST_CASE("The request for an explanation has all facts of the track (F12)") {
    Rig rig;
    rig.backend.setModules({kFirst, kThird});
    rig.version().part.knobs[12] = {"Cutoff", 100.0, 5000.0, 600.0, 1200.0, "Hz"};
    const std::string text = rig.request();
    for (const char* fact :
         {"- Tempo: 97.5 beats per minute", "- Scale: C minor. Its notes: C D D# F G G# A#.",
          "The title is \"Lead\".\nIt was written for the request \"prompt of Lead\".\n",
          "- Alpha by Ann, syn_one in the code: makes a tone\n"
          "- Beta by Bob, fx_three in the code: a reverb\n",
          "- Filter 1 \"Cutoff\", kK13 in the code: 1.2 kHz, from 100 Hz to 5.0 kHz\n",
          "The code of the sound, for Fake fake:\n"
          "- voice: \"; secret comment\\ntone \\\"x\\\"\"\n- fx: \"echo\"\n",
          "The track has 4 notes in 1 bar, pitched, MIDI notes from 60 (C4) to 70 (A#4). It repeats every 4 "
          "beats.",
          "[{\"t\":0,\"dur\":0.25,\"note\":60,\"vel\":0.8},",
          "- \"Bass\": 4 notes in 1 bar"}) {
        INFO(fact << "\n---\n" << text);
        CHECK(contains(text, fact));
    }
    CHECK_FALSE(contains(text, "own settings"));
}

TEST_CASE("The request for an explanation always has the notes of the other tracks (F2, F12)") {
    Rig rig;
    rig.session.tracks[0].matchHarmony = false;
    const std::string text = rig.request();
    CHECK(contains(text, "  Notes, repeated every 4 beats: 0 0.25 60, 1 0.25 63, 2 0.25 67, 3 0.25 70\n"));
    CHECK_FALSE(contains(text, "Write a part"));
    rig.session.tracks[1].mute = true; // the user does not hear its notes
    CHECK_FALSE(contains(rig.request(), "Notes, repeated"));
    rig.session.tracks.pop_back();
    CHECK(contains(rig.request(), "There are no other tracks."));
}

TEST_CASE("The request tells the model that a sound has no module (F12)") {
    const Rig rig;
    CHECK(contains(rig.request(), "The sound uses no ready module."));
    CHECK_FALSE(contains(rig.request(), "in the order of the code"));
}

TEST_CASE("The title, the prompt and the comments of an imported sound are not in the request (F12, G2)") {
    Rig rig;
    rig.version().origin = GENERATE(VersionOrigin::imported, VersionOrigin::preset);
    rig.version().adaptedFrom = "first prompt";
    const std::string text = rig.request();
    for (const char* secret : {"Lead", "first prompt", "secret comment"})
        CHECK_FALSE(contains(text, secret));
    CHECK(contains(text, "tone \\\"x\\\""));
}

TEST_CASE("The request has the step settings in words (F6, F12)") {
    Rig rig;
    Part& part = rig.version().part;
    part.knobs[12] = {"Cutoff", 100.0, 5000.0, 600.0, 1200.0, "Hz"};
    const auto add = [&](int step) -> StepSettings& {
        part.stepSettings.push_back({});
        part.stepSettings.back().step = step;
        return part.stepSettings.back();
    };
    add(0).shift = -0.25;
    StepSettings& busy = add(2);
    busy.retrig = Retrig{RetrigRate::r32, 1, -0.5};
    busy.condition = StepCondition{StepCondition::Kind::probability, 30, 1, 2, false};
    busy.values[12] = 300.0;
    add(4).condition = StepCondition{StepCondition::Kind::ratio, 50, 3, 4, false};
    add(6).condition = StepCondition{StepCondition::Kind::first, 50, 1, 2, true};
    add(8).condition = StepCondition{StepCondition::Kind::probability, 30, 1, 2, true};
    add(9).shift = 0.5;  // the step is muted
    add(20).shift = 0.5; // after the end of the track
    part.mutedSteps = {9};
    CHECK(contains(rig.request(),
                   "- Step 1: starts 25 percent of a step earlier\n"
                   "- Step 3: repeats its notes, 2 hits with the interval 1/32, and the hits become quieter; "
                   "plays with a probability of 30 percent; Filter 1 \"Cutoff\" is 300 Hz\n"
                   "- Step 5: plays only in pass 3 of each 4 passes\n"
                   "- Step 7: is silent in the first pass\n"
                   "- Step 9: plays with a probability of 70 percent\n"
                   "\nTHE OTHER TRACKS\n"));
}

TEST_CASE("The request for a sound with 4 knobs has the numbers of the knobs (F7, F12)") {
    Rig rig;
    rig.version().part = FakeBackend::makePart("Old", kOldKnobCount);
    CHECK(contains(rig.request(), "- Knob 4 \"Knob D\", kK4 in the code: 0.50, from 0.00 to 1.00\n"));
    CHECK_FALSE(contains(rig.request(), "kK5"));
}

TEST_CASE("The schema of an explanation is a closed object (F12)") {
    const auto schema = nlohmann::json::parse(explanationSchema());
    CHECK(schema["additionalProperties"] == false);
    CHECK(schema["required"] == nlohmann::json{"soundDesign", "composition"});
    CHECK(contains(explanationInstructions(), "\"soundDesign\""));
    CHECK(contains(explanationInstructions(), "\"composition\""));
}

TEST_CASE("The parser reads a good explanation (F12)") {
    const std::string json = answer("A tone.\n\nA filter.", "A rhythm.");
    for (const std::string& text : {json, "Here it is:\n```json\n" + json + "\n```"}) {
        const auto explanation = parseExplanation(text);
        REQUIRE(explanation);
        CHECK(explanation->soundDesign == "A tone.\n\nA filter.");
        CHECK(explanation->composition == "A rhythm.");
        CHECK_FALSE(explanation->isOutdated);
    }
}

TEST_CASE("The parser refuses an answer without two texts (F12)") {
    for (const std::string& text :
         {answer("", "Good."), answer("Good.", " \n\t"), answer("# ", "Good."),
          std::string(R"({"soundDesign":"Good."})"),
          std::string(R"({"soundDesign":"Good.","composition":7})"),
          std::string("Sorry, I cannot do this."), std::string("{\"soundDesign\":"), std::string(),
          std::string("{\"soundDesign\":\"\xff\xfe\",\"composition\":\"Good.\"}")}) {
        INFO(text);
        CHECK_FALSE(parseExplanation(text));
    }
}

TEST_CASE("The parser removes Markdown signs at the start of a line (F12)") {
    CHECK(parsed("## Sound\n> A tone.\n- one\n* two\n  + three") == "Sound\nA tone.\none\ntwo\nthree");
    CHECK(parsed("- **Filter:** it opens.") == "Filter: it opens.");
    CHECK(parsed("-6 dB is quiet.\n#1 is loud.") == "-6 dB is quiet.\n#1 is loud."); // not Markdown
    CHECK(parsed("\n\nA tone.  \n\n") == "A tone.");
}

TEST_CASE("The parser cuts a very long text between two characters (F12)") {
    std::string longText;
    for (std::size_t i = 0; i < kMaxExplanationCharacters + 10; ++i)
        longText += "\u00e4";
    CHECK(parsed(longText) == longText.substr(0, 2 * kMaxExplanationCharacters));
}

TEST_CASE("The line with the modules has each original one time, with its author (F12)") {
    CHECK(describeModules({}, "Csound") == "Modules: none. The sound is written directly in Csound.");
    CHECK(describeModules({kFirst, kSecond, kFourth}, "Csound") ==
          "Modules: Alpha, Gamma (open source code by Ann).");
    CHECK(describeModules({kFirst, kThird, kFourth}, "Csound") ==
          "Modules: Alpha, Gamma (open source code by Ann), Beta (Bob).");
}
