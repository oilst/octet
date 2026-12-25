// The generation steps of the controller, with a fake model and a fake backend (G1 to G7, G10, G11, K4, K7).
#include "FakeBackend.h"
#include "FakeProvider.h"
#include "octet/core/SessionController.h"
#include <catch2/catch_test_macros.hpp>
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
    CHECK(contains(rig.status().message, "Octet replaced the names"));
    CHECK_FALSE(rig.status().failed);
    REQUIRE(rig.provider->waitForRequests(2));
    CHECK(contains(rig.provider->lastRequest().prompt, "round funk bass"));
    CHECK_FALSE(contains(rig.provider->lastRequest().prompt, "Somebody"));
    rig.provider->answer(Rig::json("Bass"));
    REQUIRE(rig.finish());
    CHECK(rig.track().current()->prompt == "round funk bass");
    CHECK(contains(rig.status().message, "Octet replaced the names"));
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
        backend->setKnobAudible({true, false, true, true});
        answerNames();
        provider->answer(json("First"));
        controller->generate(id());
        REQUIRE(runUntil([&] { return title() == "First"; }));
        REQUIRE(provider->waitForRequests(3));
    }
    void answerRepair() {
        backend->setKnobAudible({true, true, true, true});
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

constexpr const char* kSilentKnob = "Knob 2 (Knob B) does not change the sound.";

} // namespace

TEST_CASE("A part with a knob that does nothing plays while the model repairs it (K7)") {
    RepairRig rig;
    CHECK(rig.phase() == TrackPhase::repairing);
    CHECK(rig.track().current()->origin == VersionOrigin::generated);
    CHECK(rig.controller->waitingForModel() == 1);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().message ==
          std::string(kSilentKnob) + " Octet repairs the part while version 1 plays.");
    CHECK(contains(rig.provider->lastRequest().prompt, kSilentKnob));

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
        result += "did not work. Octet cannot use the answer of the model.";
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
        CHECK(rig.status().message == "Octet repairs version 1.");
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
        rig.backend->setKnobAudible({true, true, false, true});
        rig.playVersionNow("Pasted");
        message = "Knob 3 (Knob C) does not change the sound.";
        REQUIRE(rig.status().message == message + " Octet repairs version 1.");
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
    CHECK(contains(rig.status().message, "Octet replaced the names"));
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
        rig.backend->setKnobAudible({true, false, true, true});
        rig.provider->answer(Rig::json("New"));
    }
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 3; }));
    const std::string text = rig.provider->lastRequest().prompt;
    CHECK(contains(text, "- Knob 2 (kK2): label \"Knob B\", min 0, max 1, value 0.2"));
    CHECK_FALSE(contains(text, "- Knob 1 (kK1)"));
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
    CHECK(contains(text, "- Knob 1 (kK1)"));
    CHECK_FALSE(contains(text, "- Knob 3 (kK3)"));
}

TEST_CASE("The names in the prompt of a pasted part do not go to the model (G2)") {
    Rig rig;
    rig.controller->importPart(rig.id(), writePart(FakeBackend::makePart("Lead"), "lead like Somebody"));
    rig.controller->waitUntilIdle();
    rig.controller->addTrack();
    rig.controller->setPrompt(rig.id(1), "bass");
    rig.answerNames("bass");
    rig.controller->generate(rig.id(1));
    REQUIRE(rig.runUntil([&] { return rig.provider->requests().size() == 2; }));
    CHECK(contains(rig.provider->lastRequest().prompt, "\"Lead\""));
    CHECK_FALSE(contains(rig.provider->lastRequest().prompt, "Somebody"));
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
        CHECK(contains(rig.status().message, "The prompt is empty"));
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
    rig.provider->answer(
        R"({"title":"Pad","pitched":true,"voice":"code","fx":"","notes":[{"t":0,"dur":1,"note":60,"vel":0.8}],"knobs":[{"label":"A","min":0,"max":1,"value":0.5,"unit":""},{"label":"B","min":0,"max":1,"value":0.5,"unit":""},{"label":"C","min":0,"max":1,"value":0.5,"unit":""},{"label":"D","min":0,"max":1,"value":0.5,"unit":""}]})");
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
        rig.backend->setKnobAudible({true, false, true, true}); // a repair would come next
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
