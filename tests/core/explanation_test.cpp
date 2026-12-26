// The explanation of a version by the controller, with a fake model and a fake backend (F12).
#include "FakeBackend.h"
#include "FakeProvider.h"
#include "octet/core/SessionController.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <string>
#include <thread>

using namespace octet;
using namespace octet::test;

namespace {

constexpr const char* kAnswer = R"({"soundDesign":"A tone.","composition":"A rhythm."})";

/// A session with one track, whose version 1 plays.
struct Rig {
    Rig() {
        auto installed = std::make_unique<FakeBackend>("fake");
        backend = installed.get();
        registry.add(std::move(installed));
        engine.prepare(48000.0, 512);
        controller = std::make_unique<SessionController>(registry, engine, FakeClock::now);
        controller->setProvider(provider, "model-1");
        play("First");
    }

    const Track& track() const { return controller->session().tracks.front(); }
    std::uint64_t id() const { return track().id; }
    TrackStatus status() const { return controller->status(id()); }
    const std::optional<Explanation>& explanation(int version = 1) const {
        return track().versions.at(static_cast<std::size_t>(version - 1)).explanation;
    }
    void play(const std::string& title) {
        controller->importPart(id(), writePart(FakeBackend::makePart(title), ""));
        controller->waitUntilIdle();
        REQUIRE(track().current()->part.title == title);
    }
    void startExplanation() {
        const std::size_t before = provider->requests().size();
        controller->explain(id());
        REQUIRE(status().isExplaining);
        REQUIRE(provider->waitForRequests(before + 1));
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
        return runUntil([&] { return !status().isExplaining; });
    }

    BackendRegistry registry;
    FakeBackend* backend = nullptr;
    std::shared_ptr<FakeProvider> provider = std::make_shared<FakeProvider>();
    Engine engine{FakeClock::now};
    std::unique_ptr<SessionController> controller;
};

} // namespace

TEST_CASE("Explain puts the text of the model into the version (F12)") {
    Rig rig;
    const auto changes = rig.controller->versionChanges();
    const auto revision = rig.controller->revision();
    rig.startExplanation();
    CHECK(rig.controller->revision() > revision);
    CHECK(rig.status().phase == TrackPhase::ready); // the track plays on
    CHECK(rig.status().explainedVersion == 1);
    CHECK(rig.controller->waitingForModel() == 1);
    CHECK_FALSE(rig.controller->hasPendingChange());
    CHECK(rig.controller->versionChanges() == changes);
    const ModelRequest request = rig.provider->lastRequest();
    CHECK(request.model == "model-1");
    CHECK(request.schema.find("soundDesign") != std::string::npos);
    CHECK(request.prompt.find("THE TRACK") != std::string::npos);
    CHECK_FALSE(request.isSimple);

    rig.provider->answer(kAnswer, "model-1-exact");
    REQUIRE(rig.finish());
    CHECK(rig.explanation() == Explanation{"A tone.", "A rhythm.", "model-1-exact", false});
    CHECK(rig.controller->versionChanges() == changes + 1); // the host stores the project (H6)
    CHECK(rig.controller->waitingForModel() == 0);
    CHECK(rig.track().versions.size() == 1);
    CHECK(rig.status().explanationProblem.empty());
}

TEST_CASE("The explanation has the model of the request if the provider does not tell it (F12, M6)") {
    Rig rig;
    rig.provider->answer(kAnswer);
    rig.controller->explain(rig.id());
    REQUIRE(rig.finish());
    REQUIRE(rig.explanation());
    CHECK(rig.explanation()->model == "model-1");
}

TEST_CASE("A failure of the explanation keeps the old text and has a reason (F12)") {
    Rig rig;
    rig.provider->answer(kAnswer);
    rig.controller->explain(rig.id());
    REQUIRE(rig.finish());
    const auto old = rig.explanation();
    const auto changes = rig.controller->versionChanges();

    rig.provider->answerError("The network is down.");
    rig.controller->explain(rig.id());
    REQUIRE(rig.finish());
    CHECK(rig.status().explanationProblem == "The network is down.");
    CHECK(rig.explanation() == old);
    CHECK(rig.controller->versionChanges() == changes);
    CHECK_FALSE(rig.status().failed); // the track itself is good

    rig.provider->answer("no JSON");
    rig.controller->explain(rig.id());
    CHECK(rig.status().explanationProblem.empty());
    REQUIRE(rig.finish());
    CHECK(rig.status().explanationProblem ==
          "The model did not give an explanation that GrooveLM can use. Try again.");
    CHECK(rig.provider->requests().size() == 3); // no second try

    rig.play("Second"); // the problem is about version 1
    CHECK(rig.status().explanationProblem.empty());
}

TEST_CASE("Cancel stops an explanation, and a new click starts it again (F12, G10)") {
    Rig rig;
    rig.startExplanation();
    rig.controller->cancelExplanation(rig.id());
    CHECK_FALSE(rig.status().isExplaining);
    CHECK(rig.status().explanationProblem.empty());
    CHECK(rig.controller->waitingForModel() == 0);
    REQUIRE(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
    const auto revision = rig.controller->revision();
    rig.controller->cancelExplanation(rig.id()); // nothing to stop
    CHECK(rig.controller->revision() == revision);

    rig.provider->answer(kAnswer);
    rig.controller->explain(rig.id());
    REQUIRE(rig.finish());
    CHECK(rig.explanation());
}

TEST_CASE("An explanation has a time limit of 150 seconds (F12, G10)") {
    Rig rig;
    rig.startExplanation();
    FakeClock::moveSeconds(149.0);
    rig.controller->update();
    CHECK(rig.status().isExplaining);
    FakeClock::moveSeconds(2.0);
    rig.controller->update();
    CHECK_FALSE(rig.status().isExplaining);
    CHECK(rig.status().explanationProblem ==
          "The model did not finish the explanation in 150 seconds. Try again.");
    CHECK(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
}

TEST_CASE("Without a provider, there is no request for an explanation (F12, Q8)") {
    Rig rig;
    rig.startExplanation();
    rig.controller->setProvider(nullptr, "");
    CHECK_FALSE(rig.status().isExplaining);
    CHECK(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
    rig.controller->explain(rig.id());
    CHECK_FALSE(rig.status().isExplaining);
    CHECK(rig.status().explanationProblem ==
          "GrooveLM is not connected to a model. Open the model settings.");
}

TEST_CASE("The explanation goes to its version, also if a different version plays (F12)") {
    Rig rig;
    rig.startExplanation();
    for (int i = 0; i < 2 * kMaxVersions; ++i) // the version must stay in the list
        rig.play("Next " + std::to_string(i));
    CHECK(rig.status().explainedVersion == 1);
    CHECK(rig.track().versions.size() == kMaxVersions);
    rig.provider->answer(kAnswer);
    REQUIRE(rig.finish());
    CHECK(rig.track().versions.front().number == 1);
    CHECK(rig.explanation());
    CHECK_FALSE(rig.track().current()->explanation);
}

TEST_CASE("An edit by the user marks the explanation of this version (F12)") {
    Rig rig;
    rig.provider->answer(kAnswer);
    rig.controller->explain(rig.id());
    REQUIRE(rig.finish());
    const auto isOutdated = [&] { return rig.explanation()->isOutdated; };
    SECTION("Automation of the host, the mix and the session are not an edit") {
        rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
        rig.controller->setVolume(rig.id(), 0.3);
        rig.controller->setTempo(99.0);
        CHECK_FALSE(isOutdated());
    }
    SECTION("A knob") {
        rig.controller->setKnobPosition(rig.id(), 0, 0.9, true);
        CHECK(isOutdated());
    }
    SECTION("The starting value of a knob") {
        rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
        rig.controller->resetKnob(rig.id(), 0);
        CHECK(isOutdated());
    }
    SECTION("The lock of a knob is not an edit, because the sound stays the same") {
        rig.controller->setKnobLocked(rig.id(), 0, true);
        const double position = [&] {
            const Knob& knob = rig.track().current()->part.knobs[1];
            return knob.toNormalised(knob.value);
        }();
        rig.controller->setKnobPosition(rig.id(), 1, position, true); // it only sets the lock
        CHECK(rig.track().current()->part.knobs[1].locked);
        CHECK_FALSE(isOutdated());
        rig.controller->setKnobPosition(rig.id(), 0, 0.9, true); // a locked knob moves also
        CHECK(isOutdated());
    }
    SECTION("A step, also of undo") {
        rig.controller->toggleStep(rig.id(), 0);
        CHECK(isOutdated());
        rig.provider->answer(kAnswer);
        rig.controller->explain(rig.id());
        REQUIRE(rig.finish());
        CHECK_FALSE(isOutdated()); // it is about the present notes
        rig.controller->undo();
        CHECK(isOutdated());
    }
    SECTION("Only the version that the user changed") {
        rig.play("Second");
        rig.controller->toggleStep(rig.id(), 0);
        CHECK_FALSE(isOutdated());
    }
}

TEST_CASE("An edit during the request marks the new explanation (F12)") {
    Rig rig;
    rig.startExplanation();
    SECTION("Of the explained version") {
        rig.controller->toggleStep(rig.id(), 0);
        rig.provider->answer(kAnswer);
        REQUIRE(rig.finish());
        CHECK(rig.explanation()->isOutdated);
    }
    SECTION("Of a different version") {
        rig.play("Second");
        rig.controller->toggleStep(rig.id(), 0);
        rig.provider->answer(kAnswer);
        REQUIRE(rig.finish());
        CHECK_FALSE(rig.explanation()->isOutdated);
    }
}

TEST_CASE("An explanation and a generation of the same track can run together (F12)") {
    Rig rig;
    rig.controller->setPrompt(rig.id(), "warm pad");
    rig.startExplanation();
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(2));
    CHECK(rig.status().phase == TrackPhase::reading);
    CHECK(rig.status().isExplaining);
    CHECK(rig.controller->waitingForModel() == 1); // one track
    rig.controller->cancelWork(rig.id());          // it stops only the generation
    CHECK(rig.status().isExplaining);
    REQUIRE(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
    rig.provider->answer(kAnswer);
    REQUIRE(rig.finish());
    CHECK(rig.explanation());
}

TEST_CASE("A new version starts without an explanation (F12)") {
    Rig rig;
    rig.provider->answer(kAnswer);
    rig.controller->explain(rig.id());
    REQUIRE(rig.finish());
    SECTION("From a preset that keeps the sound or the notes") {
        const TrackVersion source = *rig.track().current();
        for (const auto content : {PresetContent::patch, PresetContent::composition}) {
            rig.controller->loadPreset(rig.id(), makePreset(source, content));
            rig.controller->waitUntilIdle();
            CHECK_FALSE(rig.track().current()->explanation);
        }
        CHECK(rig.track().versions.size() == 3);
    }
    SECTION("But a duplicate of the track has a copy") {
        const auto copy = rig.controller->duplicateTrack(rig.id());
        REQUIRE(copy);
        CHECK(rig.controller->session().find(*copy)->current()->explanation == rig.explanation());
    }
    SECTION("And the text for the clipboard has none") {
        CHECK(writePart(rig.track().current()->part, "").find("A tone.") == std::string::npos);
    }
}

TEST_CASE("The end of a track or a session stops its explanation (F12)") {
    Rig rig;
    rig.startExplanation();
    SECTION("The track goes away and comes back") {
        rig.controller->removeTrack(rig.id());
        CHECK(rig.controller->waitingForModel() == 0);
        rig.controller->undoRemove();
        CHECK_FALSE(rig.status().isExplaining);
    }
    SECTION("A different session opens") {
        rig.controller->newSession();
        CHECK_FALSE(rig.status().isExplaining);
    }
    SECTION("The controller goes away") {
        rig.controller.reset();
        CHECK(rig.provider->cancelledRequests() == 1);
        return;
    }
    CHECK(rig.runUntil([&] { return rig.provider->cancelledRequests() == 1; }));
}

TEST_CASE("A track without a sound has no explanation and no line with modules (F12)") {
    Rig rig;
    const std::uint64_t empty = *rig.controller->addTrack();
    CHECK(rig.controller->modulesLine(empty).empty());
    CHECK(rig.controller->modulesLine(1234).empty());
    rig.controller->explain(empty);
    rig.controller->explain(1234);
    CHECK_FALSE(rig.controller->status(empty).isExplaining);
    CHECK(rig.provider->requests().empty());

    CHECK(rig.controller->modulesLine(rig.id()) ==
          "Modules: none. The sound is written directly in Fake fake.");
    rig.backend->setModules({{"syn_one", "Alpha", "Ann", "makes a tone"}});
    CHECK(rig.controller->modulesLine(rig.id()) == "Modules: Alpha (open source code by Ann).");
}

TEST_CASE("The log has the step of an explanation (F12, F13)") {
    Rig rig;
    const auto log = std::make_shared<RequestLog>();
    rig.controller->setRequestLog(log);
    rig.provider->answer(kAnswer);
    rig.controller->explain(rig.id());
    REQUIRE(rig.finish());
    const auto entries = log->entries();
    REQUIRE(entries.size() == 1);
    CHECK(entries.front()->source.step == RequestStep::explain);
    CHECK(entries.front()->source.trackNumber == 1);
    CHECK(entries.front()->source.trackTitle == "First");
}
