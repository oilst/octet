// The generation steps of the controller, with a fake model and a fake backend (G1 to G7, G10, G11, K4,
// K7), the adaptation of the current sound (F4), and the audio file in the prompt (F5).
#include "FakeBackend.h"
#include "FakeProvider.h"
#include "ModelAnswer.h"
#include "octet/core/GenerationPrompt.h"
#include "octet/core/SessionCodec.h"
#include "octet/core/SessionController.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <nlohmann/json.hpp>
#include <thread>
#include <vector>

using namespace octet;
using namespace octet::test;

namespace {

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

/// The notes of FakeBackend::makePart() in the request for a different track (F2).
constexpr const char* kNotesOfFakePart =
    "\n  Notes, repeated every 4 beats: 0 0.25 60, 1 0.25 63, 2 0.25 67, 3 0.25 70\n";

struct Rig {
    Rig() {
        auto installed = std::make_unique<FakeBackend>("fake");
        backend = installed.get();
        registry.add(std::move(installed));
        registry.add(std::make_unique<FakeBackend>("other"));
        engine.prepare(48000.0, 512);
        controller = std::make_unique<SessionController>(registry, engine, FakeClock::now);
        controller->setProvider(provider, "model-1");
        controller->setPrompt(id(), "warm pad");
    }

    const Track& track(std::size_t index = 0) const { return controller->session().tracks[index]; }
    std::uint64_t id(std::size_t index = 0) const { return track(index).id; }
    TrackStatus status(std::size_t index = 0) const { return controller->status(id(index)); }
    TrackPhase phase() const { return status().phase; }
    std::string title() const {
        return track().current() != nullptr ? track().current()->part.title : "none";
    }

    static std::string json(const std::string& title) { return writePart(FakeBackend::makePart(title), ""); }
    void answerNames(const std::string& prompt = "warm pad", bool replaced = false) {
        provider->answer(R"({"prompt":")" + prompt + R"(","replaced":)" + (replaced ? "true}" : "false}"));
    }

    /// Runs the message thread until the condition is true. False after ten seconds.
    template <typename Condition> bool runUntil(Condition condition) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!condition()) {
            if (std::chrono::steady_clock::now() > end)
                return false;
            controller->update();
            std::this_thread::yield();
        }
        return true;
    }
    bool finish() {
        return runUntil([&] { return !controller->hasPendingChange(); });
    }
    /// A version that plays, so that a failure has something to go back to.
    void playVersion(const std::string& title) {
        controller->importPart(id(), json(title));
        controller->waitUntilIdle();
        REQUIRE(phase() == TrackPhase::ready);
    }
    /// The same during a generation.
    void playVersionNow(const std::string& title) {
        controller->importPart(id(), json(title));
        controller->waitUntilIdle();
        REQUIRE(this->title() == title);
    }

    BackendRegistry registry;
    FakeBackend* backend = nullptr;
    std::shared_ptr<FakeProvider> provider = std::make_shared<FakeProvider>();
    Engine engine{FakeClock::now};
    std::unique_ptr<SessionController> controller;
};

} // namespace

TEST_CASE("Generate goes through all phases and adds a version (G1, G11, M6)") {
    Rig rig;
    rig.backend->checkGate.close();
    rig.backend->loadGate.close();
    rig.controller->generate(rig.id());
    CHECK(rig.phase() == TrackPhase::reading);
    CHECK(rig.controller->waitingForModel() == 1);
    CHECK(rig.controller->hasPendingChange());
    CHECK_FALSE(rig.controller->isBusy()); // a bounce must not wait for a model

    rig.answerNames();
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    CHECK(rig.controller->waitingForModel() == 1);
    rig.provider->answer(Rig::json("Pad"), "model-1-exact");
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::checking; }));
    CHECK(rig.controller->waitingForModel() == 0);
    rig.backend->checkGate.open();
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::loading; }));
    CHECK(rig.title() == "none");
    rig.backend->loadGate.open();
    REQUIRE(rig.finish());

    CHECK(rig.phase() == TrackPhase::ready);
    CHECK(rig.status().message.empty());
    const TrackVersion& version = *rig.track().current();
    CHECK(version.part.title == "Pad");
    CHECK(version.prompt == "warm pad");
    CHECK(version.provider == "Fake provider");
    CHECK(version.model == "model-1-exact");
    CHECK(version.origin == VersionOrigin::generated);
    CHECK(version.backendId == "fake");
}

TEST_CASE("The two requests have their instructions, schema and model") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer(Rig::json("Pad"));
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    const auto requests = rig.provider->requests();
    REQUIRE(requests.size() == 2);
    CHECK(requests[0].isSimple);
    CHECK(contains(requests[0].prompt, "\"warm pad\""));
    CHECK(contains(requests[0].schema, "replaced"));
    CHECK_FALSE(requests[1].isSimple);
    CHECK(contains(requests[1].system, "Reference of fake"));
    CHECK(contains(requests[1].prompt, "\"warm pad\""));
    CHECK(contains(requests[1].schema, "knobs"));
    for (const auto& request : requests)
        CHECK(request.model == "model-1");
    CHECK(rig.track().current()->model == "model-1"); // the provider did not tell a different one
}

TEST_CASE("Names are replaced before the track is written (G2)") {
    Rig rig;
    rig.controller->setPrompt(rig.id(), "bass like Somebody");
    rig.answerNames("round funk bass", true);
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    CHECK(rig.track().prompt == "round funk bass");
    CHECK(contains(rig.status().message, "GrooveLM replaced the names"));
    CHECK_FALSE(rig.status().failed);
    REQUIRE(rig.provider->waitForRequests(2));
    CHECK(contains(rig.provider->lastRequest().prompt, "round funk bass"));
    CHECK_FALSE(contains(rig.provider->lastRequest().prompt, "Somebody"));
    rig.provider->answer(Rig::json("Bass"));
    REQUIRE(rig.finish());
    CHECK(rig.track().current()->prompt == "round funk bass");
    CHECK(contains(rig.status().message, "GrooveLM replaced the names"));
}

TEST_CASE("Text that the user typed during the first step stays in the prompt field") {
    Rig rig;
    rig.controller->generate(rig.id());
    rig.controller->setPrompt(rig.id(), "something else");
    rig.answerNames("dark pad", true);
    rig.provider->answer(Rig::json("Pad"));
    REQUIRE(rig.finish());
    CHECK(rig.track().prompt == "something else");
    CHECK(rig.track().current()->prompt == "dark pad");
}

TEST_CASE("The first step runs only for a new text (G2)") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer(Rig::json("One"));
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    REQUIRE(rig.provider->requests().size() == 2);

    SECTION("the same text again") {
        rig.provider->answer(Rig::json("Two"));
        rig.controller->generate(rig.id());
        CHECK(rig.phase() == TrackPhase::writing);
        REQUIRE(rig.finish());
        CHECK(rig.provider->requests().size() == 3);
        CHECK(rig.title() == "Two");
    }
    SECTION("the same text after the session was opened again") {
        rig.controller->replaceSession(Session(rig.controller->session()));
        rig.controller->generate(rig.id());
        CHECK(rig.phase() == TrackPhase::writing);
    }
    SECTION("a different text") {
        rig.controller->setPrompt(rig.id(), "warm pad like Somebody");
        rig.controller->generate(rig.id());
        CHECK(rig.phase() == TrackPhase::reading);
    }
    SECTION("the text of an imported part can have names") {
        rig.controller->importPart(rig.id(), writePart(FakeBackend::makePart("Three"), "like Somebody"));
        rig.controller->waitUntilIdle();
        rig.controller->generate(rig.id());
        CHECK(rig.phase() == TrackPhase::reading);
    }
}

TEST_CASE("An answer of the first step that is not usable stops the generation (G2)") {
    Rig rig;
    rig.provider->answer("I cannot do this");
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    CHECK(rig.provider->requests().size() == 1); // the text with names does not go to the next step
    CHECK(rig.status().failed);
    CHECK(contains(rig.status().message, "usable answer"));
}

TEST_CASE("A part that fails the check gets one repair (G6)") {
    Rig rig;
    rig.playVersion("Old");
    rig.backend->setCheckError("Line 3: unknown opcode");
    rig.answerNames();
    rig.provider->answer(Rig::json("Broken"));
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::repairing; }));
    CHECK(rig.title() == "Old");
    REQUIRE(rig.provider->waitForRequests(3));
    const ModelRequest repair = rig.provider->lastRequest();
    CHECK(contains(repair.prompt, "Line 3: unknown opcode"));
    CHECK(contains(repair.prompt, "Broken"));
    CHECK(contains(repair.prompt, "\"warm pad\""));
    CHECK(repair.system == rig.provider->requests()[1].system);

    SECTION("and plays after it") {
        rig.backend->setCheckError("");
        rig.provider->answer(Rig::json("Repaired"));
        REQUIRE(rig.finish());
        CHECK(rig.title() == "Repaired");
        CHECK(rig.track().current()->origin == VersionOrigin::repaired);
        CHECK_FALSE(rig.status().failed);
    }
    SECTION("and the old version continues if the repair fails also (G7)") {
        rig.provider->answer(Rig::json("Broken again"));
        REQUIRE(rig.finish());
        CHECK(rig.provider->requests().size() == 3);
        CHECK(rig.title() == "Old");
        CHECK(rig.status().failed);
        CHECK(contains(rig.status().message, "Line 3: unknown opcode"));
        CHECK(contains(rig.status().message, "Version 1 continues."));
    }
    SECTION("and the old version continues if the provider fails (G7)") {
        rig.provider->answerError("The network has a problem.");
        REQUIRE(rig.finish());
        CHECK(rig.title() == "Old");
        CHECK(contains(rig.status().message, "The network has a problem. Version 1 continues."));
    }
}

TEST_CASE("An answer without the correct structure gets a repair (G4, G6)") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer("{\"title\":\"No code\"}");
    rig.provider->answer(Rig::json("Good"));
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    CHECK(contains(rig.provider->lastRequest().prompt, "no voice code"));
    CHECK(rig.title() == "Good");
    CHECK(rig.track().current()->origin == VersionOrigin::repaired);
}

namespace {

/// "First" plays as version 1 and its knob 2 does nothing. The model waits with the repair.
struct RepairRig : Rig {
    explicit RepairRig(int olderVersions = 0) {
        for (int i = 1; i <= olderVersions; ++i)
            playVersion("V" + std::to_string(i));
        backend->setSilentKnobs({1});
        answerNames();
        provider->answer(json("First"));
        controller->generate(id());
        REQUIRE(runUntil([&] { return title() == "First"; }));
        REQUIRE(provider->waitForRequests(3));
    }
    void answerRepair() {
        backend->setSilentKnobs({});
        provider->answer(json("Second"));
    }
    void play(double beat) {
        std::vector<float> left(64), right(64);
        OutputBuffers buffers;
        buffers.main = {left.data(), right.data()};
        Transport transport;
        transport.playing = true;
        transport.beat = beat;
        transport.tempo = controller->session().tempo;
        engine.process(transport, buffers, 64);
    }
};

constexpr const char* kSilentKnob = "Texture 2 (Knob B) does not change the sound.";
/// The text for the model.
constexpr const char* kSilentKnobProblem =
    "Texture 2 (kK2, \"Knob B\") does not change the sound. GrooveLM compared the sound at the minimum and "
    "at "
    "the maximum of each knob, also with the other knobs in the middle of their ranges. The usual reasons "
    "are: no code uses the knob, its layer is too quiet, or no note of the first two bars uses it. Correct "
    "the code so that each knob clearly changes the sound.\n";

} // namespace

TEST_CASE("A part with a knob that does nothing plays while the model repairs it (K7)") {
    RepairRig rig;
    CHECK(rig.phase() == TrackPhase::repairing);
    CHECK(rig.track().current()->origin == VersionOrigin::generated);
    CHECK(rig.controller->waitingForModel() == 1);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().message ==
          std::string(kSilentKnob) + " GrooveLM repairs the part while version 1 plays.");
    CHECK(contains(rig.provider->lastRequest().prompt, kSilentKnobProblem));

    SECTION("the repair is better") {
        rig.answerRepair();
        REQUIRE(rig.finish());
        CHECK(rig.title() == "Second");
        CHECK(rig.track().current()->origin == VersionOrigin::repaired);
        CHECK(rig.track().versions.size() == 2);
        CHECK(rig.status().message.empty());
        return;
    }
    std::string result = "The repair of version 1 ";
    SECTION("the repair is not better") {
        rig.provider->answer(Rig::json("Second"));
        result += "is not better.";
    }
    SECTION("the repair fails the check") {
        rig.backend->setCheckError("silence");
        rig.provider->answer(Rig::json("Second"));
        result += "did not work. The new part did not pass the check. Reason: silence.";
    }
    SECTION("the repair has no structure") {
        rig.provider->answer("nothing");
        result += "did not work. GrooveLM cannot use the answer of the model.";
    }
    SECTION("the provider fails") {
        rig.provider->answerError("No network.");
        result += "did not work. No network.";
    }
    SECTION("the repair is too late (G10)") {
        FakeClock::moveSeconds(SessionController::kGenerationTimeoutSeconds + 1.0);
        result += "did not work. The model did not finish the track in 150 seconds.";
    }
    REQUIRE(rig.finish());
    CHECK(rig.title() == "First");
    CHECK(rig.track().versions.size() == 1);
    CHECK(rig.phase() == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(contains(rig.status().message, std::string(kSilentKnob) + " " + result));
}

TEST_CASE("A repaired part starts at the start of the track (K7)") {
    RepairRig rig; // the track has one bar, the session has four, at 120 beats per minute
    rig.play(3.0);
    rig.answerRepair();
    // The check and the load end, but the change stays.
    REQUIRE(rig.runUntil([&] { return rig.controller->waitingForModel() == 0; }));
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "First");
    CHECK(rig.phase() == TrackPhase::repairing);
    CHECK(rig.controller->hasPendingChange());

    bool replaces = true;
    SECTION("the end of the track is near") {
        rig.play(7.7);
        rig.controller->update();
        CHECK(rig.title() == "First");
        rig.play(7.9);
    }
    SECTION("the transport stops") {
        std::vector<float> left(64), right(64);
        OutputBuffers buffers;
        buffers.main = {left.data(), right.data()};
        rig.engine.process({}, buffers, 64);
    }
    SECTION("the interface missed two loops") {
        FakeClock::moveSeconds(3.9);
        rig.controller->update();
        CHECK(rig.title() == "First");
        FakeClock::moveSeconds(0.2);
    }
    SECTION("the host has new settings") {
        rig.controller->prepare({44100.0, 512, false});
    }
    SECTION("the user moves a knob in this time") {
        rig.controller->setKnobPosition(rig.id(), 0, 0.9, true);
        replaces = false;
    }
    rig.controller->update();
    CHECK(rig.title() == (replaces ? "Second" : "First"));
    CHECK(rig.track().versions.size() == 2);
    CHECK_FALSE(rig.controller->hasPendingChange());
}

namespace {

PatternResult addNoteToStep1(PatternData& data, const Scale& scale) {
    return addNote(data, 1, 72, scale);
}

} // namespace

TEST_CASE("The measurement after an edit waits for the end of a generation (F6)") {
    Rig rig;
    rig.playVersion("First");
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    rig.controller->editPattern({rig.id(), 1}, 0, addNoteToStep1);
    const int loads = rig.backend->loadCalls();
    FakeClock::moveSeconds(2.1);
    rig.controller->update();
    CHECK_FALSE(rig.controller->isBusy());
    CHECK(rig.backend->loadCalls() == loads);
    rig.controller->cancelWork(rig.id());
    rig.controller->update();
    rig.controller->waitUntilIdle();
    CHECK(rig.backend->loadCalls() == loads + 1);
    CHECK(rig.backend->lastLoad("First")->settings.measureLoad);
}

TEST_CASE("An edit during a generation stays in the old version (F6)") {
    Rig rig;
    rig.playVersion("First");
    rig.controller->editPattern({rig.id(), 1}, 0, addNoteToStep1);
    rig.controller->generate(rig.id());
    rig.answerNames();
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    rig.controller->toggleStep(rig.id(), 4);
    const TrackVersion edited = *rig.track().current();
    CHECK(rig.phase() == TrackPhase::writing); // the generation continues
    rig.provider->answer(Rig::json("Second"));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Second");
    CHECK_FALSE(rig.track().current()->modelNotes);
    CHECK(rig.track().current()->part.mutedSteps.empty());
    CHECK(rig.track().versions[0] == edited);
    CHECK(edited.modelNotes.has_value());
    CHECK_FALSE(rig.controller->canUndo()); // the edits are not of the version that plays
}

TEST_CASE("A repaired part does not undo the work of the user (K7)") {
    RepairRig rig;
    std::string playing = "First";
    SECTION("a knob") {
        rig.controller->setKnobPosition(rig.id(), 0, 0.9, true);
    }
    SECTION("a lock") {
        rig.controller->setKnobLocked(rig.id(), 0, true);
    }
    SECTION("a starting value") {
        rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
        rig.controller->resetKnob(rig.id(), 0);
    }
    SECTION("a step") {
        rig.controller->toggleStep(rig.id(), 0);
    }
    SECTION("a note") {
        CHECK(rig.controller->editPattern({rig.id(), 1}, 0, addNoteToStep1).changed);
    }
    SECTION("an edit that the user takes back") {
        rig.controller->toggleStep(rig.id(), 0);
        rig.controller->undo();
    }
    SECTION("a different version") {
        rig.controller->loadExample(rig.id(), 0);
        REQUIRE(rig.runUntil([&] { return rig.title() != "First"; }));
        CHECK(rig.status().message == "GrooveLM repairs version 1.");
        playing = rig.title();
    }
    rig.answerRepair();
    REQUIRE(rig.finish());
    CHECK(rig.title() == playing);
    const auto& versions = rig.track().versions;
    CHECK(versions.back().part.title == "Second");
    CHECK(versions.back().origin == VersionOrigin::repaired);
    CHECK(contains(rig.status().message, "It is only in the list, because you changed the track"));
}

namespace {

/// "First" is version 10 and its knob 2 does nothing, so the next version removes one from the list. The
/// model waits with the repair.
struct FullListRig : RepairRig {
    FullListRig() : RepairRig(kMaxVersions - 1) {
        REQUIRE(track().versions.size() == static_cast<std::size_t>(kMaxVersions));
    }
};

} // namespace

TEST_CASE("The version that the user selected stays in a full list while it loads (G9)") {
    FullListRig rig;
    rig.play(3.0);
    SECTION("the repaired part is in its check") {
        rig.backend->checkGate.close();
        rig.answerRepair();
        REQUIRE(rig.runUntil([&] { return rig.controller->waitingForModel() == 0; }));
        REQUIRE(rig.backend->checkGate.waitForArrivals(1));
        rig.controller->selectVersion(rig.id(), 0);
        rig.backend->checkGate.open();
    }
    SECTION("the repaired part waits for the loop") {
        rig.answerRepair();
        REQUIRE(rig.runUntil([&] { return rig.controller->waitingForModel() == 0; }));
        rig.controller->waitUntilIdle();
        REQUIRE(rig.controller->hasPendingChange());
        rig.backend->loadGate.close();
        rig.controller->selectVersion(rig.id(), 0);
        rig.controller->update(); // the load still runs
        CHECK(rig.track().versions.back().part.title == "Second");
        rig.backend->loadGate.open();
    }
    SECTION("a new generation ends") {
        rig.controller->cancelWork(rig.id());
        REQUIRE(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
        rig.backend->loadGate.close();
        rig.answerRepair(); // the new generation gets this answer
        rig.controller->generate(rig.id());
        REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::loading; }));
        REQUIRE(rig.backend->loadGate.waitForArrivals(1));
        rig.controller->selectVersion(rig.id(), 0);
        rig.backend->loadGate.open();
    }
    REQUIRE(rig.finish());
    CHECK(rig.title() == "V1");
    const auto& versions = rig.track().versions;
    CHECK(versions.size() == static_cast<std::size_t>(kMaxVersions));
    CHECK(versions.back().part.title == "Second");
    CHECK(versions[0].number == 1);
    CHECK(versions[1].number == 3); // the oldest version that nobody needs went
}

TEST_CASE("The version with the locked knobs stays in a full list during the generation (K4)") {
    Rig rig;
    for (int i = 1; i <= kMaxVersions; ++i)
        rig.playVersion("V" + std::to_string(i));
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, true);
    rig.answerNames();
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->waitUntilIdle();
    rig.playVersionNow("Pasted");
    CHECK(rig.track().versions.front().part.title == "V1");
    rig.provider->answer(Rig::json("New"));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "New");
    CHECK(rig.track().current()->part.knobs[0].locked);
    CHECK(rig.track().current()->part.knobs[0].value == 0.9);
}

TEST_CASE("prepare() does not leave a repaired part for later (H3, K7)") {
    RepairRig rig;
    rig.play(3.0);
    rig.answerRepair();
    REQUIRE(rig.runUntil([&] { return rig.controller->waitingForModel() == 0; }));
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "First");
    std::string playing = "Second";
    SECTION("it plays at once") {}
    SECTION("it goes into the list after an edit") {
        rig.controller->toggleStep(rig.id(), 0);
        playing = "First";
    }
    rig.controller->prepare({44100.0, 512, true});
    CHECK(rig.title() == playing);
    CHECK(rig.track().versions.size() == 2);
    CHECK_FALSE(rig.controller->hasPendingChange());
}

TEST_CASE("A track that comes back does not tell of work that stopped") {
    RepairRig rig;
    std::string message = kSilentKnob;
    SECTION("the first part plays") {}
    SECTION("a different version plays") {
        rig.backend->setSilentKnobs({2});
        rig.playVersionNow("Pasted");
        message = "Texture 3 (Knob C) does not change the sound.";
        REQUIRE(rig.status().message == message + " GrooveLM repairs version 1.");
    }
    const auto id = rig.id();
    rig.controller->removeTrack(id);
    rig.controller->undoRemove();
    rig.controller->waitUntilIdle();
    CHECK(rig.controller->status(id).phase == TrackPhase::ready);
    CHECK(rig.controller->status(id).message == message);
}

TEST_CASE("Host automation does not stop the change to the repaired part (K7)") {
    RepairRig rig;
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
    rig.answerRepair();
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Second");
}

TEST_CASE("Cancel stops a repair, and the first part continues (G10, K7)") {
    RepairRig rig;
    rig.controller->cancelWork(rig.id());
    CHECK(rig.status().message == "Cancelled. Version 1 continues.");
    CHECK(rig.phase() == TrackPhase::ready);
    CHECK(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
}

TEST_CASE("The user can listen to other versions during a generation (G9)") {
    Rig rig;
    rig.playVersion("Old");
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, true); // K4: this version gives the locked knob
    rig.playVersion("Newer");
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.controller->setPrompt(rig.id(), "pad of a band");
    rig.answerNames("warm pad", true);
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));

    rig.controller->selectVersion(rig.id(), 1);
    CHECK(rig.phase() == TrackPhase::writing);
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Newer");
    CHECK(rig.phase() == TrackPhase::writing);
    CHECK(contains(rig.status().message, "GrooveLM replaced the names"));
    rig.controller->selectVersion(rig.id(), 1); // the current one
    CHECK(rig.phase() == TrackPhase::writing);
    rig.controller->setKnobPosition(rig.id(), 1, 0.2, true); // not for the new part

    rig.provider->answer(Rig::json("New"));
    REQUIRE(rig.finish());
    CHECK(rig.title() == "New");
    CHECK(rig.track().current()->part.knobs[0].value == 0.9);
    CHECK_FALSE(rig.track().current()->part.knobs[1].locked);
    CHECK(rig.provider->cancelledRequests() == 0);
}

TEST_CASE("Locked knobs stay, also if the user locks one during the generation (K4)") {
    Rig rig;
    rig.playVersion("Old");
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, true);
    rig.answerNames();
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    REQUIRE(rig.provider->waitForRequests(2));
    CHECK(contains(rig.provider->lastRequest().prompt, "value 0.9"));
    rig.controller->setKnobPosition(rig.id(), 1, 0.2, true);
    Part part = FakeBackend::makePart("New");
    for (Knob& knob : part.knobs)
        knob.label = "Other";
    rig.provider->answer(writePart(part, ""));
    REQUIRE(rig.finish());
    const auto& knobs = rig.track().current()->part.knobs;
    CHECK(rig.title() == "New");
    CHECK(knobs[0].label == "Knob A");
    CHECK(knobs[0].value == 0.9);
    CHECK(knobs[1].label == "Knob B");
    CHECK(knobs[1].value == 0.2);
    CHECK(knobs[2].label == "Other");
    CHECK(rig.backend->lastCheckedPart().knobs[1].label == "Knob B");
}

TEST_CASE("The repair request has the knobs that the user locked in the meantime (K4, G6)") {
    Rig rig;
    rig.playVersion("Old");
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, true);
    rig.answerNames();
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    REQUIRE(rig.provider->waitForRequests(2));
    rig.controller->setKnobLocked(rig.id(), 0, false);
    rig.controller->setKnobPosition(rig.id(), 1, 0.2, true);
    SECTION("the check fails") {
        rig.backend->setCheckError("too loud");
        rig.provider->answer(Rig::json("New"));
    }
    SECTION("the answer has no structure") {
        rig.provider->answer("nothing");
    }
    SECTION("a knob does nothing") {
        rig.backend->setSilentKnobs({1});
        rig.provider->answer(Rig::json("New"));
    }
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
    const std::string text = rig.provider->lastRequest().prompt;
    CHECK(contains(text, "- Texture knob 2 (kK2): label \"Knob B\", min 0, max 1, value 0.2"));
    CHECK_FALSE(contains(text, "- Texture knob 1 (kK1)"));
    CHECK(text.find("LOCKED KNOBS") < text.find("YOUR PREVIOUS ANSWER"));
}

TEST_CASE("The request has the locked knobs of the version at the start of the generation (K4)") {
    Rig rig;
    rig.playVersion("A");
    rig.playVersion("B");
    rig.controller->setKnobLocked(rig.id(), 2, true);
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.controller->setKnobLocked(rig.id(), 0, true);
    rig.controller->setPrompt(rig.id(), "new text");
    rig.controller->generate(rig.id());
    REQUIRE(rig.phase() == TrackPhase::reading);
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "B");
    rig.answerNames("new text");
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    const std::string text = rig.provider->lastRequest().prompt;
    CHECK(contains(text, "- Texture knob 1 (kK1)"));
    CHECK_FALSE(contains(text, "- Texture knob 3 (kK3)"));
}

namespace {

/// The preset of a version of the backend "fake", as it comes from its file (F3).
Preset presetOf(const Part& part, const std::string& prompt,
                PresetContent content = PresetContent::patchAndComposition) {
    TrackVersion version;
    version.part = part;
    version.prompt = prompt;
    version.backendId = "fake";
    return *parsePreset(writePreset(makePreset(version, content))).preset;
}

} // namespace

TEST_CASE("The names in the title and the prompt of a pasted part or a preset do not go to the model (G2)") {
    Rig rig;
    const Part part = FakeBackend::makePart("Lead");
    SECTION("pasted part") {
        rig.controller->importPart(rig.id(), writePart(part, "lead like Somebody"));
    }
    SECTION("preset") {
        rig.controller->loadPreset(rig.id(), presetOf(part, "lead like Somebody"));
    }
    rig.controller->waitUntilIdle();
    REQUIRE(rig.track().prompt == "lead like Somebody");
    rig.controller->addTrack();
    rig.controller->setPrompt(rig.id(1), "bass");
    rig.answerNames("bass");
    rig.controller->generate(rig.id(1));
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    CHECK(contains(rig.provider->lastRequest().prompt, "- A track without a title: 4 notes"));
    CHECK(contains(rig.provider->lastRequest().prompt, kNotesOfFakePart));
    CHECK_FALSE(contains(rig.provider->lastRequest().prompt, "Lead"));
    CHECK_FALSE(contains(rig.provider->lastRequest().prompt, "Somebody"));
}

TEST_CASE("The prompt of a preset goes through the first step (F3, G2)") {
    Rig rig;
    rig.controller->loadPreset(rig.id(), presetOf(FakeBackend::makePart("Lead"), "lead like Somebody"));
    rig.controller->waitUntilIdle();
    rig.controller->generate(rig.id());
    CHECK(rig.phase() == TrackPhase::reading);
    rig.answerNames("bright lead", true);
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    CHECK(rig.provider->requests()[0].isSimple);
    CHECK(rig.track().prompt == "bright lead");
    CHECK_FALSE(contains(rig.provider->lastRequest().prompt, "Somebody"));
}

TEST_CASE("The version that gives the notes for a patch stays in a full list during the load (F3, G9)") {
    Rig rig;
    for (int i = 1; i <= kMaxVersions; ++i)
        rig.playVersion("V" + std::to_string(i));
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.controller->toggleStep(rig.id(), 4);
    const PatternData notes = patternOf(*rig.track().current());
    Part part = FakeBackend::makePart("Stored");
    part.notes.pop_back();
    // A generation adds two versions during the load: one with a silent knob, and its repair (K7).
    rig.backend->loadGate.close();
    rig.backend->setSilentKnobs({1});
    rig.answerNames();
    rig.provider->answer(Rig::json("New"));
    rig.controller->setAdapt(rig.id(), false);
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::loading; }));
    rig.backend->checkGate.close();
    rig.controller->loadPreset(rig.id(), presetOf(part, "", PresetContent::patch));
    rig.backend->loadGate.open();
    REQUIRE(rig.runUntil([&] { return rig.title() == "New"; })); // V1 is not current any more
    rig.backend->loadGate.close();
    rig.backend->setSilentKnobs({});
    rig.provider->answer(Rig::json("Repaired"));
    REQUIRE(rig.runUntil([&] { return rig.controller->waitingForModel() == 0; }));
    rig.backend->checkGate.open(); // of the preset, and then of the repaired part
    const auto& versions = rig.track().versions;
    REQUIRE(rig.runUntil([&] { return versions.back().part.title == "Repaired"; }));
    REQUIRE(rig.controller->hasPendingChange()); // the preset waits for its load
    CHECK(versions.size() == static_cast<std::size_t>(kMaxVersions));
    CHECK(versions[0].part.title == "V1");
    CHECK(versions[1].part.title == "V4"); // the oldest versions that nobody needs went
    rig.backend->loadGate.open();
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Stored");
    CHECK(patternOf(*rig.track().current()) == notes);
}

TEST_CASE("The request for a second track has the notes of the first one (F2)") {
    Rig rig;
    rig.playVersion("First");
    rig.controller->addTrack();
    rig.controller->setPrompt(rig.id(1), "bass");
    const bool matches = GENERATE(true, false);
    rig.controller->setMatchHarmony(rig.id(1), matches);
    rig.controller->setMatchHarmony(rig.id(), !matches); // only the track that the model writes counts
    rig.answerNames("bass");
    rig.controller->generate(rig.id(1));
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    CHECK(contains(rig.provider->lastRequest().prompt, kNotesOfFakePart) == matches);
    CHECK_FALSE(contains(rig.provider->requests()[0].prompt, "Notes, "));
}

TEST_CASE("The tracks that the user hears at the start of the writing step count (F2)") {
    Rig rig;
    rig.playVersion("First");
    rig.controller->addTrack();
    rig.controller->setPrompt(rig.id(1), "bass");
    rig.controller->generate(rig.id(1));
    const bool mutesEarly = GENERATE(true, false);
    rig.controller->setMute(rig.id(), mutesEarly); // while the model reads the prompt
    rig.answerNames("bass");
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    const std::string request = rig.provider->lastRequest().prompt;
    CHECK(contains(request, kNotesOfFakePart) != mutesEarly);

    rig.controller->setMute(rig.id(), !mutesEarly);
    rig.provider->answer("nothing");
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
    CHECK(rig.provider->lastRequest().prompt.starts_with(request)); // the repair (G6)
}

TEST_CASE("The new version tells which notes did not go to the model (F2)") {
    Rig rig;
    Part part = FakeBackend::makePart("Long");
    part.bars = 4;
    part.steps = 64;
    part.notes.clear();
    for (int i = 0; i < static_cast<int>(kMaxNotes); ++i)
        part.notes.push_back({10.111 + i * 0.013, 1.111 + i * 0.001, 100 + i % 12, 0.8});
    const int numLong = GENERATE(1, 2, 3, 4);
    Session session = rig.controller->session();
    for (int slot = 1; slot <= numLong; ++slot) {
        Track track;
        track.id = static_cast<std::uint64_t>(slot) + 10;
        track.slot = slot;
        track.versions.resize(1);
        track.versions[0].backendId = "fake";
        track.versions[0].part = part;
        track.currentVersion = 0;
        session.tracks.push_back(track);
    }
    rig.controller->replaceSession(session);
    rig.controller->waitUntilIdle();
    rig.answerNames();
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    CHECK(rig.status().message.empty());
    const bool needsRepair = GENERATE(false, true);
    if (needsRepair)
        rig.provider->answer("nothing");
    rig.provider->answer(Rig::json("New"));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "New");
    const char* const lists[] = {"", "track 3", "the tracks 3 and 4", "the tracks 3, 4 and 5"};
    const std::string list = lists[numLong - 1];
    CHECK(rig.status().message ==
          (list.empty() ? ""
                        : "The notes of " + list +
                              " did not go to the model, because the other tracks have too many notes."));
    CHECK_FALSE(rig.status().failed);
}

TEST_CASE("Cancel stops each step and leaves the version (G10)") {
    Rig rig;
    rig.playVersion("Old");
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    SECTION("reading") {}
    SECTION("writing") {
        rig.answerNames();
        REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
        REQUIRE(rig.provider->waitForRequests(2));
    }
    rig.controller->cancelWork(rig.id());
    CHECK(rig.phase() == TrackPhase::ready);
    CHECK(rig.status().message == "Cancelled. Version 1 continues.");
    CHECK(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
    CHECK(rig.title() == "Old");
    CHECK_FALSE(rig.controller->hasPendingChange());
}

TEST_CASE("A generation stops after 150 seconds (G10)") {
    Rig rig;
    rig.playVersion("Old");
    rig.controller->generate(rig.id());
    FakeClock::moveSeconds(100.0);
    rig.answerNames();
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    FakeClock::moveSeconds(49.0);
    rig.controller->update();
    CHECK(rig.phase() == TrackPhase::writing);
    FakeClock::moveSeconds(2.0); // the limit is for all steps together
    rig.controller->update();
    CHECK(rig.phase() == TrackPhase::ready);
    CHECK(rig.status().failed);
    CHECK(contains(rig.status().message, "150 seconds"));
    CHECK(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
}

TEST_CASE("Other actions stop a generation") {
    Rig rig;
    rig.playVersion("Old");
    rig.playVersion("Newer");
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    SECTION("a new session") {
        rig.controller->newSession();
    }
    SECTION("a different backend") {
        rig.controller->setBackend("other");
    }
    SECTION("no track") {
        rig.controller->removeTrack(rig.id());
    }
    CHECK(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
    CHECK(rig.controller->waitingForModel() == 0);
}

TEST_CASE("The end of the controller does not wait for a model") {
    Rig rig;
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    rig.controller.reset();
    CHECK(rig.provider->cancelledRequests() == 1);
}

TEST_CASE("Different tracks generate at the same time") {
    Rig rig;
    rig.controller->addTrack();
    rig.controller->setPrompt(rig.id(1), "bass");
    rig.controller->generate(rig.id(0));
    rig.controller->generate(rig.id(1));
    REQUIRE(rig.provider->waitForRequests(2));
    CHECK(rig.controller->waitingForModel() == 2);
    rig.controller->cancelWork(rig.id(0));
    CHECK(rig.controller->waitingForModel() == 1);
    CHECK(rig.status(1).phase == TrackPhase::reading);
}

TEST_CASE("Generate tells why it cannot start") {
    Rig rig;
    SECTION("no provider (G12)") {
        rig.controller->setProvider(nullptr, "");
        rig.controller->generate(rig.id());
        CHECK(contains(rig.status().message, "not connected to a model"));
    }
    SECTION("no prompt") {
        rig.controller->setPrompt(rig.id(), " \n");
        rig.controller->generate(rig.id());
        CHECK(rig.status().message == "The prompt is empty. Describe the track, then generate it.");
    }
    SECTION("no prompt for an adaptation (F4)") {
        rig.playVersion("Pad");
        rig.controller->setPrompt(rig.id(), "");
        rig.controller->generate(rig.id());
        CHECK(rig.status().message == "The prompt is empty. Describe the change, then adapt the track.");
    }
    CHECK(rig.status().failed);
    CHECK_FALSE(rig.controller->hasPendingChange());
    CHECK(rig.provider->requests().empty());
}

TEST_CASE("Problems of the provider arrive as a message (M7)") {
    Rig rig;
    SECTION("an error") {
        rig.provider->answerError("The provider has a problem");
    }
    SECTION("an exception") {
        rig.provider->throwNext();
    }
    SECTION("an empty answer") {
        rig.provider->answer("");
    }
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    CHECK(rig.status().failed);
    CHECK(contains(rig.status().message, "The track stays empty."));
    CHECK(rig.phase() == TrackPhase::empty);
}

TEST_CASE("A generation keeps its provider and its session values") {
    Rig rig;
    rig.answerNames();
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::writing; }));
    rig.controller->setProvider(std::make_shared<FakeProvider>(), "other model");
    rig.controller->setBars(2);
    rig.controller->setScale({5, ScaleType::major});
    rig.provider->answer(toAnswer(Rig::json("Pad")));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Pad");
    CHECK(rig.track().current()->part.bars == 4);
    CHECK(rig.track().current()->part.scale == Scale{});
    CHECK(rig.track().current()->model == "model-1");
}

TEST_CASE("A generation in an old session with 8 bars makes a part with 4 bars") {
    Rig rig;
    Session session = rig.controller->session();
    session.bars = kLegacyBars;
    rig.controller->replaceSession(session);
    rig.controller->setPrompt(rig.id(), "a pad");
    rig.answerNames();
    auto answer = nlohmann::json::parse(Rig::json("Pad"));
    answer.erase("bars");
    answer["steps"] = 7; // the answer format does not have these members
    answer["stepSettings"] = nlohmann::json::parse(R"([{"step": 0, "shift": 0.5}])");
    rig.provider->answer(answer.dump());
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Pad");
    CHECK(contains(rig.provider->lastRequest().prompt, "4 bars, which is 16 beats"));
    const Part& part = rig.track().current()->part;
    CHECK(part.bars == 4);
    CHECK(part.steps == 64);
    CHECK(part.stepSettings.empty());
    CHECK_FALSE(rig.track().current()->modelNotes);
    CHECK(rig.controller->session().bars == 8);
}

TEST_CASE("Without a provider, a generation stops in each step (M1, Q8)") {
    Rig rig;
    rig.playVersion("Old");
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    std::size_t requests = 1;
    const auto goTo = [&](TrackPhase phase) { REQUIRE(rig.runUntil([&] { return rig.phase() == phase; })); };
    SECTION("reading") {}
    SECTION("writing") {
        rig.answerNames();
        goTo(TrackPhase::writing);
        REQUIRE(rig.provider->waitForRequests(requests = 2));
    }
    SECTION("checking") {
        rig.backend->checkGate.close();
        rig.backend->setCheckError("silence"); // a repair would come next
        rig.answerNames();
        rig.provider->answer(Rig::json("New"));
        goTo(TrackPhase::checking);
        requests = 2;
    }
    SECTION("loading") {
        rig.backend->loadGate.close();
        rig.backend->setSilentKnobs({1}); // a repair would come next
        rig.answerNames();
        rig.provider->answer(Rig::json("New"));
        goTo(TrackPhase::loading);
        requests = 2;
    }
    rig.controller->setProvider(nullptr, "");
    CHECK(rig.phase() == TrackPhase::ready);
    CHECK(rig.status().message == "Cancelled. Version 1 continues.");
    CHECK_FALSE(rig.status().failed);
    CHECK_FALSE(rig.controller->hasPendingChange());

    rig.backend->checkGate.open();
    rig.backend->loadGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Old");
    CHECK(rig.provider->requests().size() == requests);
}

TEST_CASE("Without a provider, a repair stops in each step (K7)") {
    RepairRig rig;
    SECTION("the model writes") {}
    SECTION("the repaired part waits for the loop") {
        rig.play(3.0);
        rig.answerRepair();
        REQUIRE(rig.runUntil([&] { return rig.controller->waitingForModel() == 0; }));
        rig.controller->waitUntilIdle();
        REQUIRE(rig.controller->hasPendingChange());
    }
    rig.controller->setProvider(nullptr, "");
    CHECK(rig.phase() == TrackPhase::ready);
    CHECK(rig.status().message == "Cancelled. Version 1 continues.");
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "First");
    CHECK(rig.track().versions.size() == 1);
}

TEST_CASE("Without a provider, the changes of the user continue") {
    Rig rig;
    rig.backend->checkGate.close();
    rig.controller->importPart(rig.id(), Rig::json("Pasted"));
    rig.controller->addTrack();
    rig.controller->setPrompt(rig.id(1), "bass");
    rig.controller->generate(rig.id(1));
    rig.controller->setProvider(nullptr, "");
    CHECK(rig.status(0).phase == TrackPhase::checking);
    CHECK(rig.status(0).message.empty());
    CHECK(rig.status(1).message == "Cancelled. The track stays empty.");
    rig.backend->checkGate.open();
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Pasted");
}

// --- F4: adapt the current sound ---

namespace {

constexpr const char* kCurrentSound = "THE CURRENT SOUND\n";

/// The user text of a request is the object of the current sound and the lines before and after it.
nlohmann::json soundIn(const ModelRequest& request) {
    const std::size_t section = request.prompt.find(kCurrentSound);
    REQUIRE(section != std::string::npos);
    const std::size_t start = request.prompt.find("\n{", section) + 1;
    return nlohmann::json::parse(request.prompt.substr(start, request.prompt.find('\n', start) - start));
}

int countOf(const std::string& text, std::string_view part) {
    int count = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1))
        ++count;
    return count;
}

struct AdaptRig : Rig {
    /// An answer with these notes and the code "voice of <title>".
    static std::string answerWith(const std::string& title, const std::vector<Note>& notes) {
        Part part = FakeBackend::makePart(title);
        part.code[0].text = "voice of " + title;
        part.notes = notes;
        return toAnswer(writePart(part, ""));
    }
    static std::string keepNotes(const std::string& title) { return answerWith(title, {}); }

    /// 12 of 16 steps, with a mute, a shift and a value of knob 2. The first two notes play.
    static Part makeSource(const std::string& title = "Source") {
        Part part = FakeBackend::makePart(title);
        part.steps = 12;
        part.mutedSteps = {8};
        StepSettings settings;
        settings.step = 4;
        settings.shift = 0.25;
        settings.values[1] = 0.75;
        part.stepSettings = {settings};
        return part;
    }
    void playPart(const Part& part) {
        controller->importPart(id(), writePart(part, ""));
        controller->waitUntilIdle();
        REQUIRE(title() == part.title);
    }
    /// Starts a generation and runs it up to the writing step.
    void startWriting(const std::string& prompt) {
        const std::size_t before = provider->requests().size();
        controller->setPrompt(id(), prompt);
        controller->generate(id());
        if (phase() == TrackPhase::reading)
            answerNames(prompt);
        REQUIRE(runUntil([&] { return phase() == TrackPhase::writing; }));
        REQUIRE(runUntil([&] {
            const auto requests = provider->requests();
            return requests.size() > before && !requests.back().isSimple;
        }));
    }
    void generateWith(const std::string& prompt, const std::string& answer) {
        startWriting(prompt);
        provider->answer(answer);
        REQUIRE(finish());
        REQUIRE_FALSE(status().failed);
    }
    const Part& part() const { return track().current()->part; }
    std::string lastPrompt() const { return provider->lastRequest().prompt; }

    /// The pitches that the instrument of the current version gets in the next bar.
    std::vector<int> playBar() {
        FakeInstrument& instrument = *backend->lastLoad(title())->instrument;
        const std::size_t before = instrument.heard().size();
        std::vector<float> left(512), right(512);
        for (int done = 0; done < 96000; done += 512) {
            Transport transport;
            transport.playing = true;
            transport.beat = done * 2.0 / 48000.0;
            OutputBuffers buffers;
            buffers.main = {left.data(), right.data()};
            engine.process(transport, buffers, 512);
        }
        std::vector<int> pitches;
        const auto heard = instrument.heard();
        for (std::size_t i = before; i < heard.size(); ++i)
            pitches.push_back(heard[i].pitch);
        return pitches;
    }
};

const std::vector<Note> kNewNotes{{0.0, 0.5, 50, 0.9}, {2.5, 0.5, 53, 0.9}, {3.5, 0.5, 55, 0.9}};

} // namespace

TEST_CASE("Adapt is off for the first sound and on after it (F4)") {
    AdaptRig rig;
    SECTION("an empty track") {}
    SECTION("an example, also with changes of the user") {
        rig.controller->loadExample(rig.id(), 0);
        rig.controller->waitUntilIdle();
        rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
        rig.controller->toggleStep(rig.id(), 0);
        CHECK(canAdapt(rig.controller->session(), rig.track()));
    }
    CHECK_FALSE(rig.track().adapt);
    rig.generateWith("new pad", Rig::json("Pad"));
    CHECK_FALSE(contains(rig.lastPrompt(), kCurrentSound));
    CHECK_FALSE(rig.track().current()->adaptedFrom);
    CHECK(rig.track().adapt == true);
}

TEST_CASE("The first sound can come from the clipboard, and the choice of the user stays (F4)") {
    AdaptRig rig;
    SECTION("the user did not choose") {
        rig.playVersion("Pasted");
        CHECK(rig.track().adapt == true);
        rig.controller->setAdapt(rig.id(), false);
    }
    SECTION("the user chose before the first sound") {
        rig.controller->setAdapt(rig.id(), false);
    }
    rig.generateWith("new pad", Rig::json("Pad"));
    CHECK_FALSE(contains(rig.lastPrompt(), kCurrentSound));
    CHECK(rig.track().adapt == false);
    rig.playVersion("Pasted again");
    CHECK(rig.track().adapt == false);
}

TEST_CASE("The user can adapt an example (F4)") {
    AdaptRig rig;
    rig.controller->loadExample(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.controller->setAdapt(rig.id(), true);
    rig.generateWith("darker", AdaptRig::keepNotes("Dark"));
    CHECK(rig.title() == "Dark");
    CHECK(rig.track().current()->adaptedFrom == "example prompt 1");
    CHECK(rig.part().notes == rig.track().versions[0].part.notes);
}

TEST_CASE("A sound that did not play is not the first sound (F4)") {
    AdaptRig rig;
    SECTION("the check fails") {
        rig.backend->setCheckError("silence");
    }
    SECTION("the load fails") {
        rig.backend->setLoadError("no memory");
    }
    if (GENERATE(true, false))
        rig.controller->importPart(rig.id(), Rig::json("Bad"));
    else
        rig.controller->loadPreset(rig.id(), presetOf(FakeBackend::makePart("Bad"), ""));
    rig.controller->waitUntilIdle();
    REQUIRE(rig.status().failed);
    CHECK_FALSE(rig.track().adapt);
    const auto loaded = loadSession(saveSession(rig.controller->session()));
    REQUIRE(loaded.session);
    CHECK_FALSE(loaded.session->tracks[0].adapt);
}

TEST_CASE("A second click with the same prompt adapts the sound that plays now (F4)") {
    AdaptRig rig;
    rig.generateWith("warm pad", AdaptRig::answerWith("Pad", kNewNotes));
    rig.controller->setKnobPosition(rig.id(), 0, 0.25, false);
    rig.generateWith("darker", AdaptRig::keepNotes("Dark"));
    auto sound = soundIn(rig.provider->lastRequest());
    CHECK(sound["voice"] == "voice of Pad");
    CHECK(sound["title"] == "Pad");
    CHECK(sound["notes"].size() == 3);
    CHECK(knobOf(sound, "texture", 1)["value"] == 0.25); // what the user hears
    CHECK(contains(rig.lastPrompt(), "It was written for the request \"warm pad\".\n"));
    CHECK(rig.track().current()->adaptedFrom == "warm pad");
    CHECK(rig.track().current()->prompt == "darker");

    rig.generateWith("darker", AdaptRig::keepNotes("Darker"));
    sound = soundIn(rig.provider->lastRequest());
    CHECK(sound["voice"] == "voice of Dark");
    CHECK(contains(rig.lastPrompt(), "It was written for the request \"warm pad\" and then changed with the "
                                     "request \"darker\".\n"));
    CHECK(rig.track().current()->adaptedFrom == "warm pad");
    CHECK(rig.track().versions.size() == 3);
}

TEST_CASE("The notes and the steps stay if the answer has no new notes (F4)") {
    AdaptRig rig;
    rig.controller->setScale({2, ScaleType::minor});
    rig.playPart(AdaptRig::makeSource());
    rig.controller->editPattern({rig.id(), 1}, 0, addNoteToStep1); // so there are notes of the model
    rig.controller->setScale({4, ScaleType::dorian});
    const PatternData before = patternOf(*rig.track().current());
    REQUIRE(before.modelNotes);
    REQUIRE(before.scale != rig.controller->session().scale);
    rig.startWriting("darker");
    const nlohmann::json sent = soundIn(rig.provider->lastRequest())["notes"];
    REQUIRE(sent.size() == 3);
    auto answer = nlohmann::json::parse(AdaptRig::keepNotes("Dark"));
    SECTION("an empty list") {
        answer["pitched"] = false; // the flag belongs to the notes
    }
    SECTION("the same notes") {
        answer["notes"] = sent;
    }
    SECTION("nearly the same notes in a different order") {
        answer["notes"] = nlohmann::json::array({sent[2], sent[1], sent[0]});
        answer["notes"][0]["vel"] = sent[2]["vel"].get<double>() + 0.009;
    }
    rig.provider->answer(answer.dump());
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    CHECK(patternOf(*rig.track().current()) == before);
    CHECK(rig.status().message.empty());
}

TEST_CASE("An adapted sound keeps its kind if it keeps the notes of the other kind (F3, F4)") {
    AdaptRig rig;
    Part source = AdaptRig::makeSource();
    source.mixed = true;
    rig.playPart(source);
    REQUIRE(rig.part().mixed);
    const bool hasNewNotes = GENERATE(false, true);
    rig.generateWith("darker", hasNewNotes ? AdaptRig::answerWith("Dark", kNewNotes)
                                           : AdaptRig::keepNotes("Dark"));
    REQUIRE(rig.title() == "Dark");
    CHECK(rig.part().mixed == !hasNewNotes); // the model writes new notes for its sound
}

TEST_CASE("New notes get the length of the source, but not its mutes and step settings (F4)") {
    AdaptRig rig;
    rig.controller->setBars(4);
    rig.playPart(FakeBackend::makePart("Old"));
    Part source = AdaptRig::makeSource();
    std::string message = "The model wrote new notes. The muted steps and the step settings of version 2 are "
                          "not in this version.";
    SECTION("with a mute and a step setting") {}
    SECTION("with a mute") {
        source.stepSettings.clear();
    }
    SECTION("with a step setting") {
        source.mutedSteps.clear();
    }
    SECTION("without both") {
        source.stepSettings.clear();
        source.mutedSteps.clear();
        message.clear();
    }
    rig.playPart(source);
    rig.controller->setScale({7, ScaleType::minor});
    rig.generateWith("busier", AdaptRig::answerWith("Busy", kNewNotes));
    CHECK(rig.part().bars == 1);
    CHECK(rig.part().steps == 12); // the note at beat 3.5 stays after the end
    CHECK(rig.part().notes == kNewNotes);
    CHECK(rig.part().scale == rig.controller->session().scale);
    CHECK(rig.part().mutedSteps.empty());
    CHECK(rig.part().stepSettings.empty());
    CHECK_FALSE(rig.track().current()->modelNotes);
    CHECK(rig.status().message == message);
    CHECK(rig.playBar() == std::vector<int>{50, 53, 50});
}

TEST_CASE("The message about lost steps has the state of the source when the new version plays (F4)") {
    AdaptRig rig;
    Part source = AdaptRig::makeSource();
    source.stepSettings.clear();
    const bool hasMute = GENERATE(false, true);
    if (!hasMute)
        source.mutedSteps.clear();
    rig.playPart(source);
    rig.startWriting("busier");
    rig.backend->checkGate.close();
    rig.backend->loadGate.close();
    rig.provider->answer(AdaptRig::answerWith("Busy", kNewNotes));
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::checking; }));
    const bool isDuringCheck = GENERATE(true, false);
    if (isDuringCheck)
        rig.controller->toggleStep(rig.id(), 8);
    rig.backend->checkGate.open();
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::loading; }));
    if (!isDuringCheck)
        rig.controller->toggleStep(rig.id(), 8);
    rig.backend->loadGate.open();
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Busy");
    CHECK(rig.part().mutedSteps.empty());
    CHECK(rig.status().message == (hasMute ? "" // the user removed the only mute
                                           : "The model wrote new notes. The muted steps and the step "
                                             "settings of version 1 are not in this version."));
}

TEST_CASE("New notes that all start after the end of the track get a repair (F4)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.startWriting("busier");
    rig.provider->answer(AdaptRig::answerWith("Late", {{3.5, 0.5, 55, 0.9}}));
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::repairing; }));
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
    CHECK(contains(rig.lastPrompt(), "The track has no usable notes in its 12 steps."));
    rig.provider->answer(AdaptRig::answerWith("Good", kNewNotes));
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Good");
}

TEST_CASE("Keep composition keeps the notes, also if the answer has notes (F4)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    const PatternData before = patternOf(*rig.track().current());
    rig.controller->setKeepComposition(rig.id(), true);
    rig.startWriting("darker");
    CHECK(contains(rig.lastPrompt(), "- The musician keeps the notes."));
    rig.controller->setKeepComposition(rig.id(), false); // this is for the next click
    auto answer = nlohmann::json::parse(AdaptRig::answerWith("Dark", kNewNotes));
    SECTION("notes") {}
    SECTION("no list") {
        answer.erase("notes");
    }
    rig.provider->answer(answer.dump());
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    CHECK(patternOf(*rig.track().current()) == before);
    CHECK(rig.status().message.empty());
    CHECK(rig.playBar() == std::vector<int>{60, 63, 60});
}

TEST_CASE("Keep composition acts only with Adapt (F4)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.controller->setKeepComposition(rig.id(), true);
    rig.controller->setAdapt(rig.id(), false);
    rig.generateWith("new", AdaptRig::answerWith("New", kNewNotes));
    CHECK(rig.part().notes == kNewNotes);
    CHECK(rig.part().steps == 64); // the global length
    CHECK_FALSE(rig.track().current()->adaptedFrom);
}

TEST_CASE("The new version has the edits of the user during the generation (F4, F6)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.controller->toggleStep(rig.id(), 8); // no mute
    const int checks = rig.backend->checks();
    const int loads = rig.backend->loadCalls();
    rig.backend->checkGate.close();
    rig.backend->loadGate.close();
    rig.startWriting("darker");
    const auto edit = [&] {
        if (rig.track().current()->modelNotes) // the second edit
            rig.controller->toggleStep(rig.id(), 4);
        else
            rig.controller->editPattern({rig.id(), 1}, 0, addNoteToStep1);
    };
    int edited = 0;
    SECTION("during the writing") {
        edit();
        edited = 1;
    }
    SECTION("during the check") {
        edited = 2;
    }
    SECTION("during the load") {
        edited = 3;
    }
    rig.provider->answer(AdaptRig::keepNotes("Dark"));
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::checking; }));
    REQUIRE(rig.backend->checkGate.waitForArrivals(1));
    if (edited == 2)
        edit();
    rig.backend->checkGate.open();
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::loading; }));
    REQUIRE(rig.backend->loadGate.waitForArrivals(1));
    if (edited == 3)
        edit();
    edit(); // a mute during the load, in each section
    const PatternData after = patternOf(*rig.track().current());
    REQUIRE(after.notes.size() == 5);
    REQUIRE((edited == 0 || after.mutedSteps.size() == 1));
    rig.backend->loadGate.open();
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    CHECK(patternOf(*rig.track().current()) == after);
    CHECK(rig.backend->checks() == checks + 1);
    CHECK(rig.backend->loadCalls() == loads + 1);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.playBar() == std::vector<int>{60, 72, 67, 60, 72}); // not 63, because its step has a mute

    // The processor load is measured as after each edit.
    FakeClock::moveSeconds(2.1);
    rig.controller->update();
    rig.controller->waitUntilIdle();
    CHECK(rig.backend->loadCalls() == loads + 2);
    CHECK(rig.backend->lastLoad("Dark")->settings.measureLoad);
    FakeClock::moveSeconds(2.1);
    rig.controller->update();
    CHECK_FALSE(rig.controller->isBusy());
}

TEST_CASE("Without an edit, an adapted version is not measured again (F4, F6)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.generateWith("darker", AdaptRig::keepNotes("Dark"));
    const int loads = rig.backend->loadCalls();
    FakeClock::moveSeconds(2.1);
    rig.controller->update();
    CHECK_FALSE(rig.controller->isBusy());
    CHECK(rig.backend->loadCalls() == loads);
}

TEST_CASE("An edit during the check does not refuse an adapted version with a high load (F4, F6)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.backend->setCpuLoad(1.2);
    rig.backend->checkGate.close();
    rig.startWriting("darker");
    rig.provider->answer(AdaptRig::keepNotes("Dark"));
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::checking; }));
    REQUIRE(rig.backend->checkGate.waitForArrivals(1));
    rig.controller->toggleStep(rig.id(), 4);
    rig.backend->checkGate.open();
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Dark");
    CHECK(contains(rig.status().message, "After your changes, the track needs 120 percent"));
}

TEST_CASE("The model gets the version of the click (F4)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource("A"));
    rig.playPart(FakeBackend::makePart("B"));
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    const PatternData before = patternOf(rig.track().versions[0]);
    rig.controller->setPrompt(rig.id(), "darker");
    rig.controller->generate(rig.id());
    REQUIRE(rig.phase() == TrackPhase::reading);
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "B");
    rig.controller->toggleStep(rig.id(), 4); // an edit of B is not for the new version
    rig.controller->setAdapt(rig.id(), false); // this is for the next click
    rig.answerNames("darker");
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    CHECK(soundIn(rig.provider->lastRequest())["notes"].size() == 2); // A has 12 steps and a mute
    rig.provider->answer(AdaptRig::keepNotes("Dark"));
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Dark");
    CHECK(patternOf(*rig.track().current()) == before);
}

TEST_CASE("A locked knob keeps its last value and its step values in an adapted version (F4, K4)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.controller->setKnobLocked(rig.id(), 1, true);
    rig.startWriting("darker");
    CHECK(rig.lastPrompt().find(kCurrentSound) < rig.lastPrompt().find("LOCKED KNOBS"));
    CHECK(contains(rig.lastPrompt(), "- Texture knob 2 (kK2): label \"Knob B\", min 0, max 1, value 0.5"));
    rig.backend->loadGate.close();
    Part part = FakeBackend::makePart("Dark");
    part.notes.clear();
    for (Knob& knob : part.knobs)
        knob.label = "Other";
    rig.provider->answer(writePart(part, ""));
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::loading; }));
    rig.controller->setKnobPosition(rig.id(), 1, 0.2, true); // during the load
    rig.backend->loadGate.open();
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    CHECK(rig.part().knobs[1].label == "Knob B");
    CHECK(rig.part().knobs[1].value == 0.2);
    REQUIRE(rig.part().stepSettings.size() == 1);
    CHECK(rig.part().stepSettings[0].values[1] == 0.75);
    CHECK(rig.part().stepSettings[0].shift == 0.25);
}

TEST_CASE("A knob with a new meaning loses its step values in an adapted version (F4)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    auto answer = nlohmann::json::parse(AdaptRig::keepNotes("Dark"));
    SECTION("the same meaning") {
        rig.generateWith("darker", answer.dump());
        CHECK(rig.part().stepSettings[0].values[1] == 0.75);
    }
    SECTION("a new range") {
        knobOf(answer, "texture", 2)["max"] = 2;
        rig.generateWith("darker", answer.dump());
        CHECK_FALSE(rig.part().stepSettings[0].values[1]);
    }
    CHECK(rig.part().stepSettings[0].shift == 0.25);
}

TEST_CASE("A knob keeps a unit that the model cannot write (F4)") {
    AdaptRig rig;
    Part source = AdaptRig::makeSource();
    source.knobs[1] = {"Level", -24.0, 6.0, 0.0, 0.0, "dB", false};
    source.knobs[0].unit = "%";
    source.stepSettings[0].values[1] = -10.0;
    rig.playPart(source);
    REQUIRE(rig.part().knobs[1].unit == "dB");
    rig.startWriting("darker");
    auto answer = nlohmann::json::parse(AdaptRig::keepNotes("Dark"));
    answer["knobs"] = soundIn(rig.provider->lastRequest())["knobs"];
    REQUIRE(knobOf(answer, "texture", 2)["unit"] == "none");
    std::string unit = "dB";
    std::optional<double> value = -10.0;
    SECTION("the same knob") {}
    SECTION("a knob with a new meaning") {
        knobOf(answer, "texture", 2)["label"] = "Drive";
        unit.clear();
        value.reset();
    }
    SECTION("a unit that the model selected") {
        knobOf(answer, "texture", 2)["unit"] = "x";
        unit = "x";
        value.reset();
    }
    SECTION("a unit that the model removed") {
        knobOf(answer, "texture", 1)["unit"] = "none";
    }
    rig.provider->answer(answer.dump());
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    CHECK(rig.part().knobs[0].unit == (knobOf(answer, "texture", 1)["unit"] == "%" ? "%" : ""));
    CHECK(rig.part().knobs[1].unit == unit);
    REQUIRE(rig.part().stepSettings.size() == 1);
    CHECK(rig.part().stepSettings[0].values[1] == value);
}

TEST_CASE("A repair with Keep composition does not ask for notes (F4, G6)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.controller->setKeepComposition(rig.id(), true);
    rig.startWriting("darker");
    rig.backend->setCheckError("too loud");
    rig.provider->answer(AdaptRig::answerWith("Bad", kNewNotes));
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
    CHECK(contains(rig.lastPrompt(), "- The musician keeps the notes."));
    CHECK(rig.lastPrompt().ends_with("Answer with \"notes\": [], also if your previous answer had notes.\n"));
    CHECK_FALSE(contains(rig.lastPrompt(), "write all of them again"));
}

TEST_CASE("The repair of an adapted sound has the current sound one time (F4, G6)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    const PatternData before = patternOf(*rig.track().current());
    rig.startWriting("darker");
    const std::string first = rig.lastPrompt();
    CHECK_FALSE(contains(first, "Correct your previous answer."));
    SECTION("the answer has no structure") {
        rig.provider->answer("nothing");
    }
    SECTION("the list is missing") {
        auto answer = nlohmann::json::parse(AdaptRig::keepNotes("Bad"));
        answer.erase("notes");
        rig.provider->answer(answer.dump());
    }
    SECTION("the check fails") {
        rig.backend->setCheckError("too loud");
        rig.provider->answer(AdaptRig::keepNotes("Bad"));
    }
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
    const std::string repair = rig.lastPrompt();
    CHECK(repair.starts_with(first));
    CHECK(countOf(repair, kCurrentSound) == 1);
    CHECK(repair.find(kCurrentSound) < repair.find("YOUR PREVIOUS ANSWER"));
    CHECK(contains(repair, "Correct your previous answer. The rules of THE CURRENT SOUND still apply."));
    rig.backend->setCheckError("");
    rig.provider->answer(AdaptRig::keepNotes("Good"));
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Good");
    CHECK(rig.track().current()->origin == VersionOrigin::repaired);
    CHECK(rig.track().current()->adaptedFrom == "");
    CHECK(patternOf(*rig.track().current()) == before);
}

TEST_CASE("The source continues if the repair of an adapted sound fails (F4, G7)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.controller->setKeepComposition(rig.id(), true);
    rig.startWriting("darker");
    rig.provider->answer("nothing");
    rig.provider->answer("nothing");
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Source");
    CHECK(rig.track().versions.size() == 1);
    CHECK(rig.status().failed);
    CHECK(contains(rig.status().message, "Version 1 continues."));
    CHECK(rig.track().adapt == true);
    CHECK(rig.track().keepComposition);
}

TEST_CASE("The repair of a silent knob keeps the notes of the first adapted version (F4, K7)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.backend->setSilentKnobs({1});
    rig.startWriting("busier");
    PatternData expected = patternOf(*rig.track().current());
    const bool hasNewNotes = GENERATE(false, true);
    if (hasNewNotes) {
        expected.notes = kNewNotes;
        expected.mutedSteps.clear();
        expected.stepSettings.clear();
    }
    rig.provider->answer(hasNewNotes ? AdaptRig::answerWith("First", kNewNotes)
                                     : AdaptRig::keepNotes("First"));
    REQUIRE(rig.runUntil([&] { return rig.title() == "First"; }));
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
    CHECK(patternOf(*rig.track().current()) == expected);
    CHECK(countOf(rig.lastPrompt(), kCurrentSound) == 1);
    CHECK(contains(rig.lastPrompt(), "write all of them again"));
    const std::string lostSteps =
        "The model wrote new notes. The muted steps and the step settings of version ";
    const std::string message = hasNewNotes ? lostSteps + "1 are not in this version." : "";
    CHECK(contains(rig.status().message, "The model wrote new notes.") == hasNewNotes);
    CHECK(rig.status().message.starts_with(message));
    rig.backend->setSilentKnobs({});

    SECTION("no edit") {
        rig.provider->answer(AdaptRig::keepNotes("Second"));
        REQUIRE(rig.finish());
        CHECK(rig.title() == "Second");
        CHECK(patternOf(*rig.track().current()) == expected);
        CHECK(rig.track().current()->adaptedFrom == "");
        CHECK(rig.status().message == message); // the repaired version also does not have the steps
    }
    SECTION("new notes in the repair") {
        const std::vector<Note> notes{{0.0, 0.5, 48, 0.9}, {1.0, 0.5, 51, 0.9}};
        rig.provider->answer(AdaptRig::answerWith("Second", notes));
        REQUIRE(rig.finish());
        CHECK(rig.title() == "Second");
        CHECK(rig.part().notes == notes);
        // The first adapted version still had the steps if it had the old notes.
        CHECK(rig.status().message == lostSteps + (hasNewNotes ? "1" : "2") + " are not in this version.");
    }
    SECTION("an edit") {
        rig.backend->checkGate.close();
        const int checks = rig.backend->checks();
        rig.provider->answer(AdaptRig::keepNotes("Second"));
        REQUIRE(rig.runUntil([&] { return rig.backend->checks() == checks + 1; }));
        rig.controller->toggleStep(rig.id(), 0);
        rig.backend->checkGate.open();
        REQUIRE(rig.finish());
        CHECK(rig.title() == "First");
        REQUIRE(rig.track().versions.size() == 3);
        const TrackVersion& second = rig.track().versions.back();
        CHECK(second.part.title == "Second");
        CHECK(patternOf(second) == patternOf(*rig.track().current()));
    }
}

TEST_CASE("A version of a different backend is not a source (F4, S3)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.controller->setKeepComposition(rig.id(), true);
    Session session = rig.controller->session();
    session.tracks[0].versions[0].backendId = "other";
    rig.controller->replaceSession(session);
    rig.controller->waitUntilIdle();
    REQUIRE(rig.track().current() != nullptr);
    CHECK_FALSE(isAdaptOn(rig.controller->session(), rig.track()));
    rig.generateWith("darker", AdaptRig::answerWith("New", kNewNotes));
    CHECK_FALSE(contains(rig.lastPrompt(), kCurrentSound));
    CHECK(rig.part().notes == kNewNotes);
    CHECK(rig.track().adapt == true);
    CHECK(rig.track().keepComposition);
    CHECK(isAdaptOn(rig.controller->session(), rig.track()));
}

TEST_CASE("The texts of a pasted part or a preset do not go to the model with an adaptation (F4, G2)") {
    AdaptRig rig;
    Part part = AdaptRig::makeSource("Lead of Somebody");
    part.code[0].text = "; like Somebody\na voice";
    SECTION("pasted part") {
        rig.controller->importPart(rig.id(), writePart(part, "lead like Somebody"));
    }
    SECTION("preset") {
        rig.controller->loadPreset(rig.id(), presetOf(part, "lead like Somebody"));
    }
    rig.controller->waitUntilIdle();
    REQUIRE(contains(rig.track().prompt, "Somebody"));
    rig.generateWith("darker", AdaptRig::keepNotes("Dark"));
    CHECK(soundIn(rig.provider->lastRequest())["voice"] == "a voice\n");
    CHECK(contains(rig.lastPrompt(), "- Write a new title."));
    CHECK(rig.track().current()->adaptedFrom == "");
    rig.generateWith("brighter", AdaptRig::keepNotes("Bright"));
    CHECK(contains(rig.lastPrompt(), "It was changed with the request \"darker\"."));
    CHECK(rig.track().current()->adaptedFrom == "");
    rig.controller->addTrack();
    rig.controller->setPrompt(rig.id(1), "bass");
    rig.controller->generate(rig.id(1));
    rig.answerNames("bass");
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 6; }));
    CHECK(contains(rig.lastPrompt(), ", changed with \"brighter\""));
    for (const ModelRequest& request : rig.provider->requests())
        CHECK_FALSE(contains(request.prompt + request.system, "Somebody"));
}

TEST_CASE("The source stays in a full list during the generation (F4, G9)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource("V1"));
    for (int i = 2; i <= kMaxVersions; ++i)
        rig.playVersion("V" + std::to_string(i));
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    const PatternData before = patternOf(*rig.track().current());
    rig.startWriting("darker");
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->waitUntilIdle();
    rig.playVersionNow("Pasted");
    CHECK(rig.track().versions.front().part.title == "V1");
    rig.provider->answer(AdaptRig::keepNotes("Dark"));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    CHECK(rig.track().versions.size() == kMaxVersions);
    CHECK(patternOf(*rig.track().current()) == before);
}

TEST_CASE("A duplicate and a track that comes back have the states for Adapt (F4)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.controller->setKeepComposition(rig.id(), true);
    rig.controller->setAdapt(rig.id(), false);
    REQUIRE(rig.controller->duplicateTrack(rig.id()));
    CHECK(rig.track(1).adapt == false);
    CHECK(rig.track(1).keepComposition);
    rig.controller->setAdapt(rig.id(1), true); // each track has its own states
    CHECK(rig.track().adapt == false);
    rig.controller->removeTrack(rig.id());
    CHECK(rig.track().adapt == true);
    rig.controller->undoRemove();
    CHECK(rig.track().adapt == false);
    CHECK(rig.track().keepComposition);
}

TEST_CASE("The check of an adapted sound without notes gets a test pattern (F4)") {
    AdaptRig rig;
    rig.controller->setScale({3, ScaleType::minor});
    Part source = AdaptRig::makeSource();
    const bool pitched = GENERATE(true, false);
    source.pitched = pitched;
    rig.playPart(source);
    for (const int step : {0, 4, 8})
        rig.controller->editPattern({rig.id(), 1}, 0, [&](PatternData& data, const Scale&) {
            return removeNotes(data, step);
        });
    REQUIRE(countNotes(rig.part()) == 0);
    const PatternData before = patternOf(*rig.track().current());
    rig.generateWith("darker", AdaptRig::keepNotes("Dark"));
    CHECK(soundIn(rig.provider->lastRequest())["notes"].empty());
    const Part checked = rig.backend->lastCheckedPart();
    CHECK(checked.title == "Dark");
    CHECK(checked.notes.size() == (pitched ? 4 : 12));
    CHECK(checked.notes[0].pitch == (pitched ? 51 : 36));
    CHECK(checked.mutedSteps.empty());
    CHECK(checked.steps == 16);
    CHECK(patternOf(*rig.track().current()) == before);
    CHECK(rig.playBar().empty());
}

TEST_CASE("An adaptation in an old session with 8 bars keeps all of its notes (F4)") {
    AdaptRig rig;
    Session session = rig.controller->session();
    session.bars = kLegacyBars;
    TrackVersion version;
    version.backendId = "fake";
    version.origin = VersionOrigin::generated;
    version.part = FakeBackend::makePart("Long");
    version.part.bars = kLegacyBars;
    version.part.steps = 128;
    version.part.scale = session.scale;
    version.part.notes = {{0.0, 1.0, 60, 0.8}, {17.0, 1.0, 63, 0.8}, {31.0, 1.0, 67, 0.8}};
    version.part.mutedSteps = {68};
    session.tracks[0].versions = {version};
    session.tracks[0].currentVersion = 0;
    session.tracks[0].adapt = true;
    rig.controller->replaceSession(session);
    rig.controller->waitUntilIdle();
    rig.startWriting("darker");
    CHECK(contains(rig.lastPrompt(), "- The notes repeat after 32 beats."));
    CHECK(contains(rig.lastPrompt(), "Each note starts before beat 32."));
    auto notes = soundIn(rig.provider->lastRequest())["notes"];
    REQUIRE(notes.size() == 2); // without the muted one
    auto answer = nlohmann::json::parse(AdaptRig::keepNotes("Dark"));
    answer["notes"] = notes;
    SECTION("the same notes") {
        rig.provider->answer(answer.dump());
        REQUIRE(rig.finish());
        REQUIRE(rig.title() == "Dark");
        CHECK(patternOf(*rig.track().current()) == patternOf(version));
    }
    SECTION("a new note in bar 6") {
        answer["notes"].push_back({{"t", 20}, {"dur", 1}, {"note", 65}, {"vel", 0.5}});
        answer["notes"].push_back({{"t", 32}, {"dur", 1}, {"note", 65}, {"vel", 0.5}});
        rig.provider->answer(answer.dump());
        REQUIRE(rig.finish());
        REQUIRE(rig.title() == "Dark");
        REQUIRE(rig.part().notes.size() == 3);
        CHECK(rig.part().notes[1].start == 20.0);
        CHECK(rig.part().steps == 128);
        CHECK(rig.part().bars == 8);
        CHECK(contains(rig.status().message, "The model wrote new notes."));
        CHECK(contains(rig.status().message, "1 of the notes start after bar 8"));
    }
}

TEST_CASE("Notes that the user changed stay, also if the model wrote new ones (F4)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.startWriting("busier");
    rig.controller->toggleStep(rig.id(), 0);
    const PatternData edited = patternOf(*rig.track().current());
    rig.provider->answer(AdaptRig::answerWith("Busy", kNewNotes));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Busy");
    CHECK(rig.part().notes == kNewNotes);
    CHECK(rig.part().mutedSteps.empty());
    CHECK(patternOf(rig.track().versions[0]) == edited);
}

TEST_CASE("The version of an adapted sound that did not load has the last edits (F4, G7)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.backend->setLoadError("no memory");
    rig.backend->loadGate.close();
    rig.startWriting("darker");
    rig.provider->answer(AdaptRig::keepNotes("Dark"));
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::loading; }));
    REQUIRE(rig.backend->loadGate.waitForArrivals(1));
    rig.controller->toggleStep(rig.id(), 0);
    rig.backend->loadGate.open();
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Source");
    REQUIRE(rig.track().versions.size() == 2);
    CHECK(patternOf(rig.track().versions[1]) == patternOf(rig.track().versions[0]));
}

// --- F5: an audio file in the prompt ---

namespace {

constexpr const char* kClipText = "THE AUDIO CLIP. ";
constexpr const char* kStillMeasures = "GrooveLM still measures the audio file. Try again in a moment.";
constexpr const char* kNoAudioNote =
    "The model got only the measured values of the audio file. It did not get the audio.";
constexpr const char* kSilentFile = "This part of the file is silent. Select a different start.";

AudioSource makeFile(const std::string& name = "loop.wav", double start = 0.0) {
    return {"/Users/somebody/Music/" + name, name, 120.0, start, {0.5f, 1.0f}};
}

/// The result of a good job. The length of the clip tells the tests which clip it is.
AudioResult makeResult(const AudioSource& source, double length = 8.5) {
    AudioResult result;
    result.source = source;
    result.clip = std::make_shared<AudioClip>(AudioClip{"RIFF " + source.name});
    result.values.length = length;
    result.values.peak = -1.0;
    result.values.notes = {{0.0, 0.5, 60, 0.8}, {1.6, 0.4, 62, 0.8}}; // beats 0 and 3.2 at 120 BPM
    result.values.notesConfidence = Confidence::high;
    return result;
}

AudioResult makeFailure(const std::string& error, bool isSilent = false) {
    AudioResult result;
    result.source = isSilent ? makeFile("silent.wav") : AudioSource{};
    result.error = error;
    result.isSilent = isSilent;
    return result;
}

struct AudioRig : AdaptRig {
    void loadFile(const AudioSource& source, double length = 8.5) {
        const auto job = controller->startAudio(id(), source, true);
        controller->finishAudio(id(), job, makeResult(source, length));
        REQUIRE(audio().clip);
    }
    const TrackAudio& audio(std::size_t index = 0) const {
        const TrackAudio* audio = controller->audio(id(index));
        REQUIRE(audio != nullptr);
        return *audio;
    }
};

} // namespace

TEST_CASE("With an audio file, an empty prompt starts the writing step (F5)") {
    AudioRig rig;
    rig.loadFile(makeFile());
    rig.controller->setPrompt(rig.id(), GENERATE("", " \n "));
    const bool imitates = GENERATE(false, true);
    if (imitates)
        rig.controller->setAudioMode(rig.id(), AudioMode::imitate);
    const bool sendsAudio = GENERATE(false, true);
    rig.controller->generate(rig.id(), sendsAudio);
    CHECK(rig.phase() == TrackPhase::writing);
    REQUIRE(rig.provider->waitForRequests(1));
    const ModelRequest request = rig.provider->lastRequest();
    CHECK_FALSE(request.isSimple); // no request for the names
    const std::string words =
        imitates ? "Imitate the audio clip." : "Write a part that fits with the audio clip.";
    CHECK(request.prompt.starts_with("THE REQUEST: \"" + words + "\"\n"));
    CHECK(countOf(request.prompt, kClipText) == 1);
    CHECK(contains(request.prompt, "- Length: 8.5 s."));
    CHECK(contains(request.prompt, "- Notes of the clip") == imitates);
    CHECK((request.clip != nullptr) == sendsAudio);
    if (sendsAudio)
        CHECK(request.clip->wav == "RIFF loop.wav");
    rig.provider->answerWithAudio(Rig::json("Fit"));
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Fit");
    CHECK(rig.status().message.empty());
    CHECK(rig.track().current()->prompt.empty());
    CHECK(rig.audio().clip); // the file stays
}

TEST_CASE("The request with an audio file has no path and no name of the file (F5)") {
    AudioRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.loadFile(makeFile("Somebody - Secret Song.mp3"));
    rig.controller->setAudioMode(rig.id(), AudioMode::imitate);
    rig.controller->generate(rig.id(), true);
    rig.answerNames();
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    for (const ModelRequest& request : rig.provider->requests())
        for (const char* text : {"Secret", "Somebody", "somebody", "mp3", "Music"}) {
            CHECK_FALSE(contains(request.prompt, text));
            CHECK_FALSE(contains(request.system, text));
        }
}

TEST_CASE("Only the text for the clip is different from a request without a file (F5)") {
    AudioRig rig;
    rig.startWriting("warm pad");
    const ModelRequest before = rig.provider->lastRequest();
    rig.controller->cancelWork(rig.id());
    rig.loadFile(makeFile());
    rig.startWriting("warm pad");
    const ModelRequest after = rig.provider->lastRequest();
    CHECK(after.system == before.system);
    CHECK(after.schema == before.schema);
    CHECK(after.prompt.starts_with(before.prompt + "\n" + kClipText));
    CHECK_FALSE(before.clip);
    CHECK_FALSE(after.clip); // sendsAudio is false
}

TEST_CASE("The request for the names has no clip and no values (F5, G2)") {
    AudioRig rig;
    rig.loadFile(makeFile());
    rig.controller->generate(rig.id(), true);
    REQUIRE(rig.provider->waitForRequests(1));
    const ModelRequest names = rig.provider->lastRequest();
    CHECK(names.isSimple);
    CHECK_FALSE(names.clip);
    CHECK_FALSE(contains(names.prompt, kClipText));
    rig.answerNames();
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    CHECK(rig.provider->lastRequest().clip);
    CHECK(contains(rig.provider->lastRequest().prompt, "THE REQUEST: \"warm pad\"\n"));
}

TEST_CASE("A repair has the values of the clip, but no clip (F5, G6, K7)") {
    AudioRig rig;
    rig.loadFile(makeFile());
    rig.controller->setPrompt(rig.id(), "");
    rig.controller->generate(rig.id(), true);
    SECTION("the answer has no structure") {
        rig.provider->answerWithAudio("nothing");
    }
    SECTION("the check fails") {
        rig.backend->setCheckError("too loud");
        rig.provider->answerWithAudio(Rig::json("Bad"));
    }
    SECTION("a knob does nothing") {
        rig.backend->setSilentKnobs({1});
        rig.provider->answerWithAudio(Rig::json("First"));
    }
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    const auto requests = rig.provider->requests();
    CHECK(requests[0].clip);
    CHECK_FALSE(requests[1].clip);
    CHECK(requests[1].prompt.starts_with(requests[0].prompt));
    rig.backend->setCheckError("");
    rig.backend->setSilentKnobs({});
    rig.provider->answer(Rig::json("Good")); // without audio, and without a note about it
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Good");
    CHECK(rig.status().message.empty());
}

TEST_CASE("The user knows if the model did not get the audio (F5)") {
    AudioRig rig;
    rig.loadFile(makeFile());
    rig.controller->setPrompt(rig.id(), "like Somebody");
    const bool sendsAudio = GENERATE(true, false);
    rig.controller->generate(rig.id(), sendsAudio);
    rig.answerNames("warm pad", true);
    std::string expected =
        "GrooveLM replaced the names of artists or songs in the prompt with a description of their sound.";
    SECTION("the first answer is good") {}
    SECTION("after a repair") {
        rig.provider->answer("nothing");
    }
    if (sendsAudio)
        expected += std::string(" ") + kNoAudioNote; // the user did not refuse, but a fallback was necessary
    rig.provider->answer(Rig::json("Pad"));
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Pad");
    CHECK(rig.status().message == expected);
    CHECK_FALSE(rig.status().failed);
}

TEST_CASE("Generate during the measurement tells to wait (F5)") {
    AudioRig rig;
    rig.controller->setPrompt(rig.id(), GENERATE("", "warm pad"));
    const bool hasClip = GENERATE(false, true);
    if (hasClip)
        rig.loadFile(makeFile());
    const auto job = rig.controller->startAudio(rig.id(), makeFile("loop.wav", 10.0), !hasClip);
    CHECK(job != 0);
    CHECK(rig.audio().needsMeasure);
    CHECK(rig.audio().job == job);
    CHECK(rig.audio().pending->source == makeFile("loop.wav", 10.0));
    CHECK((rig.audio().clip != nullptr) == hasClip);
    rig.controller->generate(rig.id());
    CHECK(rig.status().message == kStillMeasures);
    CHECK(rig.status().failed);
    CHECK_FALSE(rig.controller->hasPendingChange());
    CHECK(rig.provider->requests().empty());

    rig.controller->finishAudio(rig.id(), job, makeResult(makeFile("loop.wav", 10.0), 4.0));
    CHECK_FALSE(rig.audio().needsMeasure);
    CHECK(rig.audio().job == 0);
    CHECK_FALSE(rig.audio().pending);
    CHECK(rig.audio().source.start == 10.0);
    CHECK(rig.audio().values.length == 4.0);
    rig.controller->generate(rig.id());
    CHECK(rig.controller->hasPendingChange());
}

TEST_CASE("Without a provider, that is the first reason that Generate tells (F5, G12)") {
    AudioRig rig;
    rig.controller->startAudio(rig.id(), makeFile(), true);
    rig.controller->setProvider(nullptr, "");
    rig.controller->generate(rig.id());
    CHECK(contains(rig.status().message, "not connected to a model"));
}

TEST_CASE("A change of the file does not change a generation that runs (F5)") {
    AudioRig rig;
    rig.loadFile(makeFile("first.wav"), 5.0);
    rig.controller->setAudioMode(rig.id(), AudioMode::imitate);
    rig.controller->generate(rig.id(), true); // step 1, the names
    SECTION("a new file") {
        rig.loadFile(makeFile("second.wav"), 7.0);
        rig.controller->setAudioMode(rig.id(), AudioMode::match);
    }
    SECTION("no file") {
        rig.controller->removeAudio(rig.id());
        CHECK(rig.controller->audio(rig.id()) == nullptr);
    }
    rig.answerNames();
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    const ModelRequest request = rig.provider->lastRequest();
    REQUIRE(request.clip);
    CHECK(request.clip->wav == "RIFF first.wav");
    CHECK(contains(request.prompt, "- Length: 5.0 s."));
    CHECK(contains(request.prompt, "- Notes of the clip"));
}

TEST_CASE("Only the last job of a track has an effect (F5)") {
    AudioRig rig;
    const auto first = rig.controller->startAudio(rig.id(), makeFile("first.wav"), true);
    const auto second = rig.controller->startAudio(rig.id(), makeFile("second.wav"), true);
    CHECK(first != second);
    const auto revision = rig.controller->revision();
    rig.controller->finishAudio(rig.id(), first, makeResult(makeFile("first.wav")));
    CHECK(rig.controller->revision() == revision);
    CHECK_FALSE(rig.audio().clip);
    CHECK(rig.audio().job == second);
    rig.controller->finishAudio(rig.id(), second, makeResult(makeFile("second.wav")));
    CHECK(rig.audio().source.name == "second.wav");
    rig.controller->finishAudio(rig.id(), second, makeResult(makeFile("first.wav"))); // a second time
    rig.controller->finishAudio(rig.id(), 0, makeResult(makeFile("first.wav")));
    CHECK(rig.audio().source.name == "second.wav");

    const auto third = rig.controller->startAudio(rig.id(), makeFile("third.wav"), true);
    rig.controller->removeAudio(rig.id());
    rig.controller->finishAudio(rig.id(), third, makeResult(makeFile("third.wav")));
    CHECK(rig.controller->audio(rig.id()) == nullptr);
    rig.controller->finishAudio(999, third, makeResult(makeFile()));
    CHECK(rig.controller->startAudio(999, makeFile(), true) == 0);
    CHECK(rig.controller->audio(999) == nullptr);
}

TEST_CASE("The number of a job is unique in the program (F5)") {
    AudioRig rig;
    AudioRig other;
    const auto job = rig.controller->startAudio(rig.id(), makeFile(), true);
    CHECK(other.controller->startAudio(other.id(), makeFile(), true) != job);
    other.controller->finishAudio(other.id(), job, makeResult(makeFile()));
    CHECK(other.audio().needsMeasure);
}

TEST_CASE("After a failure, the clip from before stays (F5)") {
    AudioRig rig;
    rig.controller->setPrompt(rig.id(), "");
    rig.loadFile(makeFile("good.wav", 3.0));
    rig.controller->refuseAudioUpload(rig.id());
    const bool isNewFile = GENERATE(true, false);
    const auto job =
        rig.controller->startAudio(rig.id(), makeFile(isNewFile ? "bad.wav" : "good.wav", 50.0), isNewFile);
    const std::string error =
        isNewFile ? "The file is longer than 20 minutes. Use a shorter file." : kSilentFile;
    AudioResult failure = makeFailure(error, !isNewFile);
    rig.controller->finishAudio(rig.id(), job, failure);
    CHECK(rig.audio().source == makeFile("good.wav", 3.0));
    CHECK(rig.audio().problem == error);
    CHECK(rig.audio().isUploadRefused);
    CHECK_FALSE(rig.audio().needsMeasure);
    rig.controller->generate(rig.id(), true);
    REQUIRE(rig.provider->waitForRequests(1));
    REQUIRE(rig.provider->lastRequest().clip);
    CHECK(rig.provider->lastRequest().clip->wav == "RIFF good.wav");

    // The next job clears the text.
    rig.controller->startAudio(rig.id(), makeFile("good.wav", 4.0), false);
    CHECK(rig.audio().problem.empty());
}

TEST_CASE("A file without a clip gives its problem and no request (F5)") {
    AudioRig rig;
    rig.controller->setPrompt(rig.id(), GENERATE("", "warm pad"));
    std::string error = kSilentFile;
    SECTION("a new file that is silent replaces the file from before") {
        rig.loadFile(makeFile());
        rig.controller->refuseAudioUpload(rig.id());
        const auto job = rig.controller->startAudio(rig.id(), makeFile("silent.wav"), true);
        rig.controller->finishAudio(rig.id(), job, makeFailure(error, true));
        CHECK(rig.audio().source.name == "silent.wav");
        CHECK(rig.audio().values == ClipMeasurements{});
        CHECK_FALSE(rig.audio().isUploadRefused); // that was for the file from before
    }
    SECTION("the first file of the track is damaged") {
        error = "GrooveLM cannot open the file. Load it again.";
        const auto job = rig.controller->startAudio(rig.id(), makeFile("damaged.wav"), true);
        rig.controller->finishAudio(rig.id(), job, makeFailure(error));
        CHECK(rig.audio().source.name == "damaged.wav"); // the interface shows the name
    }
    SECTION("the job gave no reason") {
        error = "GrooveLM cannot read this file.";
        const auto job = rig.controller->startAudio(rig.id(), makeFile("damaged.wav"), true);
        rig.controller->finishAudio(rig.id(), job, makeFailure(""));
    }
    CHECK_FALSE(rig.audio().clip);
    rig.controller->generate(rig.id(), true);
    CHECK(rig.status().message == error);
    CHECK(rig.status().failed);
    CHECK_FALSE(rig.controller->hasPendingChange());
    CHECK(rig.provider->requests().empty());

    // Without the file, the track is as before.
    rig.controller->removeAudio(rig.id());
    rig.controller->setPrompt(rig.id(), "");
    rig.controller->generate(rig.id(), true);
    CHECK(rig.status().message == "The prompt is empty. Describe the track, then generate it.");
}

TEST_CASE("The choice \"Only measured values\" is for one file (F5)") {
    AudioRig rig;
    rig.loadFile(makeFile());
    rig.controller->setAudioMode(rig.id(), AudioMode::imitate);
    CHECK_FALSE(rig.audio().isUploadRefused);
    rig.controller->refuseAudioUpload(rig.id());
    CHECK(rig.audio().isUploadRefused);
    SECTION("a different start is the same file") {
        const auto job = rig.controller->startAudio(rig.id(), makeFile("loop.wav", 5.0), false);
        rig.controller->finishAudio(rig.id(), job, makeResult(makeFile("loop.wav", 5.0)));
        CHECK(rig.audio().isUploadRefused);
    }
    SECTION("a file from the dialog is new, also with the same path") {
        rig.loadFile(makeFile());
        CHECK_FALSE(rig.audio().isUploadRefused);
    }
    SECTION("a new file stays new if the user moves its start during the first job") {
        rig.controller->startAudio(rig.id(), makeFile("new.wav"), true);
        const auto job = rig.controller->startAudio(rig.id(), makeFile("new.wav", 5.0), false);
        rig.controller->finishAudio(rig.id(), job, makeResult(makeFile("new.wav", 5.0)));
        CHECK_FALSE(rig.audio().isUploadRefused);
    }
    CHECK(rig.audio().mode == AudioMode::imitate); // each new file keeps the mode
}

TEST_CASE("A duplicate has the file, and each track then has its own (F5)") {
    AudioRig rig;
    rig.loadFile(makeFile());
    rig.controller->setAudioMode(rig.id(), AudioMode::imitate);
    rig.controller->refuseAudioUpload(rig.id());
    REQUIRE(rig.controller->duplicateTrack(rig.id()));
    CHECK(rig.audio(1).source == makeFile());
    CHECK(rig.audio(1).clip == rig.audio(0).clip);
    CHECK(rig.audio(1).values == rig.audio(0).values);
    CHECK(rig.audio(1).mode == AudioMode::imitate);
    CHECK(rig.audio(1).isUploadRefused);
    rig.controller->removeAudio(rig.id(1));
    CHECK(rig.audio(0).clip);
}

TEST_CASE("A duplicate and a track that comes back during a job need a new job (F5)") {
    AudioRig rig;
    rig.controller->refuseAudioUpload(rig.id()); // without a file, nothing occurs
    CHECK(rig.controller->audio(rig.id()) == nullptr);
    const auto job = rig.controller->startAudio(rig.id(), makeFile(), true);
    std::size_t index = 0;
    SECTION("a duplicate") {
        REQUIRE(rig.controller->duplicateTrack(rig.id()));
        index = 1;
        rig.controller->finishAudio(rig.id(1), job, makeResult(makeFile("wrong.wav")));
        CHECK(rig.audio(0).job == job);
    }
    SECTION("a removed track") {
        const auto id = rig.id();
        rig.controller->removeTrack(id);
        CHECK(rig.controller->audio(id) == nullptr);
        rig.controller->finishAudio(id, job, makeResult(makeFile("wrong.wav")));
        if (GENERATE(true, false))
            rig.controller->undo();
        else
            rig.controller->undoRemove();
        REQUIRE(rig.id() == id);
        rig.controller->finishAudio(id, job, makeResult(makeFile("wrong.wav")));
    }
    const TrackAudio& audio = rig.audio(index);
    CHECK(audio.needsMeasure);
    CHECK(audio.job == 0);
    REQUIRE(audio.pending);
    CHECK(audio.pending->isNewFile);
    const AudioSource source = audio.pending->source;
    CHECK(source == makeFile());
    const auto next = rig.controller->startAudio(rig.id(index), source, audio.pending->isNewFile);
    rig.controller->finishAudio(rig.id(index), next, makeResult(source));
    CHECK(rig.audio(index).source == source);
    CHECK_FALSE(rig.audio(index).needsMeasure);
}

TEST_CASE("A track that comes back has its file, also after redo and undo (F5, F6)") {
    AudioRig rig;
    rig.loadFile(makeFile());
    const auto id = rig.id();
    rig.controller->removeTrack(id);
    rig.controller->undo();
    CHECK(rig.audio().source == makeFile());
    rig.controller->redo();
    CHECK(rig.controller->audio(id) == nullptr);
    rig.controller->undo();
    CHECK(rig.audio().clip);
}

TEST_CASE("A different session has no file, and the session never has it (F5)") {
    AudioRig rig;
    rig.playPart(AdaptRig::makeSource());
    const std::string saved = saveSession(rig.controller->session());
    const auto changes = rig.controller->versionChanges();
    const auto revision = rig.controller->revision();
    rig.loadFile(makeFile());
    rig.controller->setAudioMode(rig.id(), AudioMode::imitate);
    CHECK(saveSession(rig.controller->session()) == saved);
    CHECK(rig.controller->versionChanges() == changes); // the project of the host did not change
    CHECK(rig.controller->revision() > revision);
    const auto id = rig.id();
    if (GENERATE(true, false))
        rig.controller->newSession();
    else
        rig.controller->replaceSession(Session(rig.controller->session()));
    REQUIRE(rig.id() == id); // the ids start again
    CHECK(rig.controller->audio(id) == nullptr);
}

TEST_CASE("An adaptation with an audio file has the current sound and then the clip (F4, F5)") {
    AudioRig rig;
    rig.playPart(AdaptRig::makeSource()); // 12 steps
    rig.controller->setKnobLocked(rig.id(), 0, true);
    rig.loadFile(makeFile());
    rig.controller->setAudioMode(rig.id(), AudioMode::imitate);
    const bool keeps = GENERATE(false, true);
    rig.controller->setKeepComposition(rig.id(), keeps);
    rig.controller->setPrompt(rig.id(), "");
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    const std::string prompt = rig.lastPrompt();
    CHECK(prompt.starts_with("THE REQUEST: \"Change the sound so that it imitates the audio clip.\"\n"));
    CHECK(prompt.find(kCurrentSound) < prompt.find(kClipText));
    CHECK(prompt.find(kClipText) < prompt.find("LOCKED KNOBS"));
    CHECK(contains(prompt, "the length of this part (3 beats)"));
    CHECK(contains(prompt, "Change only the sound so that") == keeps);
    CHECK(contains(prompt, "This is also a request for different notes.") != keeps);
    CHECK(contains(prompt, "- Notes of the clip") != keeps);
    CHECK_FALSE(contains(prompt, "\"t\":3.2")); // the second note is after the end of the track

    rig.provider->answer(keeps ? AdaptRig::keepNotes("Near") : AdaptRig::answerWith("Near", kNewNotes));
    REQUIRE(rig.finish());
    CHECK(rig.title() == "Near");
    CHECK(rig.track().current()->prompt.empty());
    CHECK(rig.track().current()->adaptedFrom == ""); // the source is an imported part
}

TEST_CASE("A new part with a clip has the length of the session, and 16 beats at most (F5)") {
    AudioRig rig;
    rig.loadFile(makeFile());
    rig.controller->setPrompt(rig.id(), "");
    SECTION("2 bars") {
        rig.controller->setBars(2);
        rig.controller->generate(rig.id());
        REQUIRE(rig.provider->waitForRequests(1));
        CHECK(contains(rig.lastPrompt(), "the length of this part (8 beats)"));
    }
    SECTION("an old session with 8 bars") {
        Session session = rig.controller->session();
        session.bars = 8;
        rig.controller->replaceSession(std::move(session));
        rig.loadFile(makeFile());
        rig.controller->generate(rig.id());
        REQUIRE(rig.provider->waitForRequests(1));
        CHECK(contains(rig.lastPrompt(), "the length of this part (16 beats)"));
    }
}

TEST_CASE("The notes of the other tracks and the clip are in the same request (F2, F5)") {
    AudioRig rig;
    rig.playVersion("Chords");
    REQUIRE(rig.controller->addTrack());
    const auto id = rig.id(1);
    const auto job = rig.controller->startAudio(id, makeFile(), true);
    rig.controller->finishAudio(id, job, makeResult(makeFile()));
    rig.controller->generate(id);
    REQUIRE(rig.provider->waitForRequests(1));
    const std::string prompt = rig.lastPrompt();
    CHECK(contains(prompt, kNotesOfFakePart));
    CHECK(prompt.find(kNotesOfFakePart) < prompt.find(kClipText));
}

// --- F7: a sound with 4 knobs gets a new version with 16 ---

namespace {

constexpr const char* kFirstSentence = "This version has 16 knobs.";
/// Shows only if the sound before has 4 knobs.
constexpr const char* kAutomationSentence = " Automation of the knobs 1 to 4 now moves the Texture knobs.";

struct KnobRig : AdaptRig {
    /// The sound of AdaptRig::makeSource() with 4 knobs.
    static Part makeOld(const std::string& title = "Source") {
        Part part = makeSource(title);
        part.knobs = FakeBackend::makePart(title, kOldKnobCount).knobs;
        return part;
    }
    static std::string locksSentence(int version) {
        return " The locks of version " + std::to_string(version) + " are not in it.";
    }
    static std::string valuesSentence(int version) {
        return " The knob values of the steps of version " + std::to_string(version) + " are not in it.";
    }
    void lock(int knob) { controller->setKnobPosition(id(), knob, 0.875, true); }
};

} // namespace

TEST_CASE("A generated sound with a different number of knobs takes no lock and no step value (F4, F7)") {
    KnobRig rig;
    rig.playPart(FakeBackend::makePart("First"));
    Part old = KnobRig::makeOld();
    old.knobs[0].unit = "dB"; // an adapted knob at the same place would keep it
    rig.playPart(old);
    const bool hasLock = GENERATE(true, false);
    if (hasLock)
        rig.lock(1);
    const TrackVersion source = *rig.track().current();
    const int checks = rig.backend->checks();
    const bool keeps = GENERATE(true, false);
    rig.controller->setKeepComposition(rig.id(), keeps);
    rig.startWriting("darker");
    CHECK_FALSE(contains(rig.lastPrompt(), "LOCKED KNOBS"));
    CHECK(soundIn(rig.provider->lastRequest())["knobs"].size() == kOldKnobCount);
    rig.provider->answer(KnobRig::answerWith("Dark", {}));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    CHECK(rig.backend->checks() == checks + 1);
    CHECK(rig.part().knobs.size() == kKnobCount);
    for (const Knob& knob : rig.part().knobs)
        CHECK_FALSE(knob.locked);
    CHECK(rig.part().knobs[0].unit.empty());
    PatternData expected = patternOf(source);
    expected.stepSettings.at(0).values = {};
    CHECK(patternOf(*rig.track().current()) == expected);
    CHECK(rig.track().versions[1] == source);
    CHECK(rig.status().message == std::string(kFirstSentence) +
                                      (hasLock ? KnobRig::locksSentence(2) : "") +
                                      KnobRig::valuesSentence(2));
}

TEST_CASE("With new notes, the message about the lost steps comes first (F4, F7)") {
    KnobRig rig;
    rig.playPart(KnobRig::makeOld());
    rig.lock(0);
    const bool adapts = GENERATE(true, false);
    rig.controller->setAdapt(rig.id(), adapts);
    rig.startWriting("busier");
    CHECK_FALSE(contains(rig.lastPrompt(), "LOCKED KNOBS"));
    rig.provider->answer(KnobRig::answerWith("Busy", kNewNotes));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Busy");
    CHECK(rig.part().stepSettings.empty());
    CHECK(rig.status().message ==
          (adapts ? "The model wrote new notes. The muted steps and the step settings of version 1 are not "
                    "in this version. "
                  : "") +
              std::string(kFirstSentence) + KnobRig::locksSentence(1));
}

TEST_CASE("The locks and the step values count when the new version starts to play (K4, F7)") {
    KnobRig rig;
    Part source = KnobRig::makeOld();
    source.stepSettings.clear();
    rig.playPart(source);
    rig.backend->checkGate.close();
    rig.backend->loadGate.close();
    const int checks = rig.backend->checks();
    rig.startWriting("darker");
    rig.provider->answer(KnobRig::answerWith("Dark", {}));
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::checking; }));
    rig.lock(3);
    rig.backend->checkGate.open();
    REQUIRE(rig.runUntil([&] { return rig.phase() == TrackPhase::loading; }));
    rig.lock(0);
    rig.controller->editPattern({rig.id(), 1}, 0, [](PatternData& data, const Scale&) {
        return setStepValue(data, 4, 2, 0.75);
    });
    rig.backend->loadGate.open();
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    CHECK(rig.backend->checks() == checks + 1); // no lock starts the check again
    for (const Knob& knob : rig.part().knobs)
        CHECK_FALSE(knob.locked);
    CHECK(rig.part().stepSettings.empty());
    CHECK(rig.status().message ==
          std::string(kFirstSentence) + KnobRig::locksSentence(1) + KnobRig::valuesSentence(1));
}

TEST_CASE("The source gives the message, and the version that plays the sentence about automation (F7)") {
    KnobRig rig;
    rig.controller->setPlugin(true);
    const bool startsWithOld = GENERATE(true, false);
    CAPTURE(startsWithOld);
    const Part same = AdaptRig::makeSource("Same");
    rig.playPart(startsWithOld ? KnobRig::makeOld() : same);
    rig.lock(0);
    rig.playPart(startsWithOld ? same : KnobRig::makeOld());
    rig.controller->setKnobLocked(rig.id(), 0, true);
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.startWriting("darker");
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->waitUntilIdle();
    rig.provider->answer(KnobRig::answerWith("Dark", {}));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Dark");
    std::string expected;
    if (startsWithOld)
        expected = std::string(kFirstSentence) + KnobRig::locksSentence(1) + KnobRig::valuesSentence(1);
    else
        expected = std::string(kFirstSentence) + kAutomationSentence;
    CHECK(rig.status().message == expected);
    CHECK(rig.part().knobs[0].locked != startsWithOld);
}

TEST_CASE("The repaired version also tells what it does not have (F7, K7)") {
    KnobRig rig;
    rig.controller->setPlugin(true);
    rig.playPart(KnobRig::makeOld());
    rig.lock(2);
    rig.backend->setSilentKnobs({1});
    rig.startWriting("darker");
    rig.provider->answer(KnobRig::answerWith("First", {}));
    REQUIRE(rig.runUntil([&] { return rig.title() == "First"; }));
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
    const std::string message = std::string(kFirstSentence) + KnobRig::locksSentence(1) +
                                KnobRig::valuesSentence(1) + kAutomationSentence;
    CHECK(rig.status().message.starts_with(message + " "));
    rig.backend->setSilentKnobs({});
    rig.provider->answer(KnobRig::answerWith("Second", {}));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Second");
    CHECK(rig.status().message == message); // the number is the one of the first source
}

TEST_CASE("The version that keeps the locks stays in a full list (F7, G9)") {
    KnobRig rig;
    rig.playPart(KnobRig::makeOld());
    rig.lock(0);
    for (int i = 2; i <= kMaxVersions; ++i)
        rig.playPart(KnobRig::makeOld("V" + std::to_string(i)));
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    const TrackVersion source = *rig.track().current();
    REQUIRE(source.number == 1);
    const auto hasSource = [&] {
        const auto& versions = rig.track().versions;
        return versions.size() == kMaxVersions && versions.front() == source;
    };
    const std::string message = std::string(kFirstSentence) + KnobRig::locksSentence(1);

    SECTION("The user selects a different version while the model writes") {
        rig.startWriting("darker");
        rig.controller->selectVersion(rig.id(), 5);
        rig.controller->waitUntilIdle();
        rig.provider->answer(KnobRig::answerWith("Dark", {}));
        REQUIRE(rig.finish());
        REQUIRE(rig.title() == "Dark");
        CHECK(rig.status().message.starts_with(message));
        CHECK(hasSource());
    }
    SECTION("The model repairs a silent knob") { // K7
        rig.backend->setSilentKnobs({1});
        rig.startWriting("darker");
        rig.provider->answer(KnobRig::answerWith("First", {}));
        REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
        REQUIRE(rig.title() == "First");
        CHECK(hasSource());
        rig.backend->setSilentKnobs({});
        const bool isForList = GENERATE(false, true);
        if (isForList)
            rig.lock(5);
        rig.provider->answer(KnobRig::answerWith("Second", {}));
        REQUIRE(rig.finish());
        CHECK(rig.title() == (isForList ? "First" : "Second"));
        CHECK(rig.track().versions.back().part.title == "Second");
        if (!isForList)
            CHECK(rig.status().message.starts_with(message));
        CHECK(hasSource());
    }
    SECTION("The new version does not load") { // G7
        rig.startWriting("darker");
        rig.controller->selectVersion(rig.id(), 5);
        rig.controller->waitUntilIdle();
        rig.backend->setLoadError("busy");
        rig.provider->answer(KnobRig::answerWith("Dark", {}));
        REQUIRE(rig.finish());
        CHECK(rig.track().versions.back().part.title == "Dark");
        CHECK(contains(rig.status().message, message));
        CHECK(hasSource());
    }
}

TEST_CASE("An audio prompt works with a source of a different number of knobs (F5, F7)") {
    AudioRig rig;
    rig.playPart(KnobRig::makeOld());
    rig.controller->setKnobLocked(rig.id(), 0, true);
    rig.loadFile(makeFile());
    rig.controller->setPrompt(rig.id(), "");
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    CHECK(contains(rig.lastPrompt(), kClipText));
    CHECK(soundIn(rig.provider->lastRequest())["knobs"].size() == kOldKnobCount);
    CHECK_FALSE(contains(rig.lastPrompt(), "LOCKED KNOBS"));
    rig.provider->answer(KnobRig::answerWith("Near", {}));
    REQUIRE(rig.finish());
    REQUIRE(rig.title() == "Near");
    CHECK(rig.part().knobs.size() == kKnobCount);
    CHECK(contains(rig.status().message, std::string(kFirstSentence) + KnobRig::locksSentence(1)));
}

// --- F7, K7: a knob that a locked knob hides ---

TEST_CASE("A knob that a locked knob hides starts no repair (K7, F7)") {
    AdaptRig rig;
    rig.playPart(AdaptRig::makeSource());
    rig.controller->setKnobLocked(rig.id(), 0, true);
    rig.backend->setHiddenKnobs({1});
    rig.generateWith("darker", AdaptRig::keepNotes("Dark"));
    CHECK(rig.title() == "Dark");
    CHECK(rig.provider->requests().size() == 2); // one for the names and one for the part
    CHECK(rig.phase() == TrackPhase::ready);
    CHECK(rig.status().message == "Texture 2 (Knob B) has no effect now, because of a locked knob.");
}

TEST_CASE("Only the silent knobs go to the model and count for the repair (K7, F7)") {
    Rig rig;
    rig.backend->setSilentKnobs({1, 2});
    rig.backend->setHiddenKnobs({3});
    rig.answerNames();
    rig.provider->answer(Rig::json("First"));
    rig.controller->generate(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.title() == "First"; }));
    REQUIRE(rig.provider->waitForRequests(3));
    CHECK(rig.status().message ==
          "These knobs do not change the sound: Texture 2 (Knob B), Texture 3 (Knob C). "
          "Texture 4 (Knob D) has no effect now, because of a locked knob. GrooveLM repairs the part while "
          "version 1 plays.");
    const std::string prompt = rig.provider->lastRequest().prompt;
    CHECK(contains(prompt, "Texture 2 (kK2, \"Knob B\") does not change the sound. Texture 3 "
                           "(kK3, \"Knob C\") does not change the sound. GrooveLM compared"));
    CHECK_FALSE(contains(prompt, "locked knob."));
    const bool isBetter = GENERATE(true, false);
    rig.backend->setSilentKnobs(isBetter ? std::vector<std::size_t>{2} : std::vector<std::size_t>{0, 2});
    rig.backend->setHiddenKnobs({1, 3}); // more hidden knobs are not worse
    rig.provider->answer(Rig::json("Second"));
    REQUIRE(rig.finish());
    CHECK(rig.title() == (isBetter ? "Second" : "First"));
    CHECK(rig.provider->requests().size() == 3); // one repair at most
}
