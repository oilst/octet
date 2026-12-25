#include "FakeBackend.h"
#include "octet/core/SessionCodec.h"
#include "octet/core/SessionController.h"
#include <atomic>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <limits>
#include <set>
#include <thread>

using namespace octet;
using namespace octet::test;

namespace {

using Param = SessionController::Param;

struct Change {
    int slot;
    Param param;
    float value;
    bool operator==(const Change&) const = default;
};

/// A controller with two installed backends, "fake" and "other", and a real engine.
struct Rig {
    Rig() {
        auto first = std::make_unique<FakeBackend>("fake");
        auto second = std::make_unique<FakeBackend>("other");
        fake = first.get();
        other = second.get();
        registry.add(std::move(first));
        registry.add(std::move(second));
        engine.prepare(48000.0, 512);
        controller = std::make_unique<SessionController>(registry, engine);
        controller->onParameterChanged = [this](int slot, Param param, float value) {
            changes.push_back({slot, param, value});
        };
    }

    const Session& session() const { return controller->session(); }
    const Track& track(std::size_t index = 0) const { return session().tracks[index]; }
    std::uint64_t id(std::size_t index = 0) const { return track(index).id; }
    TrackStatus status(std::size_t index = 0) const { return controller->status(id(index)); }
    const Part& part(std::size_t index = 0) const { return track(index).current()->part; }
    std::string title(std::size_t index = 0) const {
        return track(index).current() != nullptr ? part(index).title : "none";
    }

    void import(const std::string& title, std::size_t index = 0) {
        controller->importPart(id(index), json(title));
        controller->waitUntilIdle();
    }
    static std::string json(const std::string& title, const std::string& prompt = "") {
        return writePart(FakeBackend::makePart(title), prompt);
    }

    /// Plays from `beat` and returns the output of the slot. The engine and this thread share all calls.
    std::vector<float> play(int slot, int samples = 24000, double beat = 0.0) {
        std::vector<float> left(static_cast<std::size_t>(samples)), right(left);
        for (int done = 0; done < samples; done += 512) {
            Transport transport;
            transport.playing = true;
            transport.beat = beat + done * 2.0 / 48000.0;
            OutputBuffers outputs;
            outputs.slots[static_cast<std::size_t>(slot)] = {left.data() + done, right.data() + done};
            engine.process(transport, outputs, std::min(512, samples - done));
        }
        return left;
    }
    bool sounds(int slot) { return peak(play(slot)) > 0.001f; }
    static float peak(const std::vector<float>& samples) {
        float highest = 0.0f;
        for (const float sample : samples)
            highest = std::max(highest, std::abs(sample));
        return highest;
    }
    /// Plays silence until all tails have ended, and frees them.
    void finishTails() {
        for (int i = 0; i < 1000; ++i)
            engine.process({}, {}, 512);
        controller->update();
    }

    BackendRegistry registry;
    FakeBackend* fake = nullptr;
    FakeBackend* other = nullptr;
    Engine engine{FakeClock::now};
    std::vector<Change> changes;
    std::unique_ptr<SessionController> controller; // last: it stops before the rest goes
};

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

/// The last value that the controller sent for the parameter, or NaN.
float lastValue(const std::vector<Change>& changes, int slot, Param param) {
    float value = std::numeric_limits<float>::quiet_NaN();
    for (const Change& change : changes)
        if (change.slot == slot && change.param == param)
            value = change.value;
    return value;
}

bool hasAllParameters(const std::vector<Change>& changes, int slot) {
    std::set<Param> seen;
    for (const Change& change : changes)
        if (change.slot == slot)
            seen.insert(change.param);
    return seen.size() == 8;
}

} // namespace

TEST_CASE("Each track phase has a name") {
    std::set<std::string_view> names;
    for (const auto phase :
         {TrackPhase::empty, TrackPhase::ready, TrackPhase::loading, TrackPhase::reading, TrackPhase::writing,
          TrackPhase::checking, TrackPhase::repairing, TrackPhase::needsGeneration, TrackPhase::unavailable})
        names.insert(name(phase));
    CHECK(names.size() == 9);
    CHECK_FALSE(names.contains(""));
}

TEST_CASE("The controller starts with one empty track for the first backend (T1)") {
    Rig rig;
    REQUIRE(rig.session().tracks.size() == 1);
    CHECK(rig.session().backendId == "fake");
    CHECK(rig.status().phase == TrackPhase::empty);
    CHECK_FALSE(rig.controller->isBusy());
    CHECK_FALSE(rig.controller->canUndoRemove());
}

TEST_CASE("A part is checked, added, loaded and played (G5, G8, G11)") {
    Rig rig;
    rig.controller->setPrompt(rig.id(), "a warm pad");
    rig.fake->checkGate.close();
    rig.fake->loadGate.close();
    rig.controller->importPart(rig.id(), Rig::json("Pad"));
    CHECK(rig.status().phase == TrackPhase::checking);
    CHECK(rig.track().versions.empty());
    CHECK(rig.controller->isBusy());

    REQUIRE(rig.fake->checkGate.waitForArrivals(1));
    rig.fake->checkGate.open();
    while (rig.status().phase == TrackPhase::checking)
        rig.controller->update();
    CHECK(rig.status().phase == TrackPhase::loading);

    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().message.empty());
    CHECK_FALSE(rig.controller->isBusy());

    REQUIRE(rig.track().versions.size() == 1);
    const TrackVersion& version = *rig.track().current();
    CHECK(version.number == 1);
    CHECK(version.prompt == "a warm pad");
    CHECK(version.backendId == "fake");
    CHECK(version.provider.empty());
    CHECK(version.model.empty());
    CHECK(version.origin == VersionOrigin::imported);
    CHECK(version.part.gain == 0.75);
    CHECK(rig.sounds(rig.track().slot));
}

TEST_CASE("The check gets the session tempo, and the prompt in the JSON goes to the track") {
    Rig rig;
    rig.controller->setTempo(93.0);
    rig.controller->setPrompt(rig.id(), "old text");
    rig.controller->importPart(rig.id(), Rig::json("Bass", "a deep bass"), VersionOrigin::generated);
    CHECK(rig.track().prompt == "old text"); // the part can still fail
    rig.controller->waitUntilIdle();
    CHECK(rig.fake->lastCheckTempo() == 93.0);
    CHECK(rig.track().prompt == "a deep bass");
    CHECK(rig.track().current()->prompt == "a deep bass");
    CHECK(rig.track().current()->origin == VersionOrigin::generated);
}

TEST_CASE("The old version plays until the new one is loaded (G5)") {
    Rig rig;
    rig.import("Old");
    rig.fake->loadGate.close();
    rig.controller->importPart(rig.id(), Rig::json("New"));
    while (rig.status().phase == TrackPhase::checking)
        rig.controller->update();
    CHECK(rig.title() == "Old");
    CHECK(rig.sounds(0));
    CHECK_FALSE(rig.fake->lastLoad("Old")->instrument->heard().empty());

    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "New");
    CHECK(rig.track().current()->number == 2);
    rig.play(0);
    CHECK_FALSE(rig.fake->lastLoad("New")->instrument->heard().empty());
}

TEST_CASE("Each failure keeps the previous version and gives the reason (G7)") {
    Rig rig;
    SECTION("with a previous version") {
        rig.import("Good");
        const Session before = rig.session();
        const int loads = rig.fake->loadCount();

        SECTION("text that is not a part") {
            rig.controller->importPart(rig.id(), "no JSON here");
            CHECK(contains(rig.status().message, "no JSON object"));
            CHECK(rig.session() == before);
        }
        SECTION("the check fails") {
            rig.fake->setCheckError("the instrument is silent");
            rig.import("Bad");
            CHECK(contains(rig.status().message, "the instrument is silent."));
            CHECK(rig.session() == before);
        }
        SECTION("the check fails without a reason") {
            rig.fake->checkGate.close();
            rig.fake->setCheckError(" ");
            rig.fake->checkGate.open();
            rig.import("Bad");
            CHECK(contains(rig.status().message, "gave no reason"));
        }
        SECTION("the backend throws") {
            rig.fake->setThrows(true);
            rig.import("Bad");
            CHECK(contains(rig.status().message, "The fake backend threw."));
            CHECK(rig.session() == before);
        }
        SECTION("the load fails after a good check") {
            rig.fake->setLoadError("no memory");
            rig.import("Bad");
            CHECK(contains(rig.status().message, "Version 2 did not load. Reason: no memory."));
            CHECK(*rig.track().current() == *before.tracks[0].current());
            // The new version passed its check. It stays in the list, so the user can try it again.
            REQUIRE(rig.track().versions.size() == 2);
            rig.fake->setLoadError("");
            rig.controller->selectVersion(rig.id(), 1);
            rig.controller->waitUntilIdle();
            CHECK(rig.title() == "Bad");
            return;
        }
        SECTION("the load of an example fails") {
            rig.fake->setLoadError("no memory");
            rig.controller->loadExample(rig.id(), 0);
            rig.controller->waitUntilIdle();
            CHECK(*rig.track().current() == *before.tracks[0].current());
        }
        CHECK(rig.status().failed);
        CHECK(rig.status().phase == TrackPhase::ready);
        CHECK(contains(rig.status().message, "Version 1 continues."));
        CHECK(rig.fake->loadCount() == loads);
        CHECK(rig.fake->lastLoad("Good")->isAlive);
        CHECK(rig.sounds(0));

        rig.fake->setCheckError("");
        rig.fake->setLoadError("");
        rig.fake->setThrows(false);
        rig.import("Better");
        CHECK_FALSE(rig.status().failed);
        CHECK(rig.status().message.empty());
    }
    SECTION("without a previous version") {
        rig.fake->setCheckError("bad code");
        rig.import("Bad");
        CHECK(rig.status().failed);
        CHECK(rig.status().phase == TrackPhase::empty);
        CHECK(contains(rig.status().message, "bad code. The track stays empty."));
        CHECK(rig.track().versions.empty());
    }
}

TEST_CASE("A version that cannot load again after a failed session load gives its reason") {
    Rig rig;
    rig.import("Good");
    const Session saved = rig.session();
    rig.fake->setLoadError("no memory");
    rig.controller->replaceSession(saved);
    rig.controller->waitUntilIdle();
    CHECK(rig.session() == saved);
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(rig.status().failed);
    CHECK(contains(rig.status().message, "Version 1 did not load. Reason: no memory."));

    rig.fake->setLoadError("");
    rig.controller->selectVersion(rig.id(), 0);
    CHECK(rig.status().phase == TrackPhase::loading);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
}

TEST_CASE("A runtime error is shown, and the version can be loaded again") {
    Rig rig;
    rig.import("Good");
    rig.fake->lastLoad("Good")->hasFailed = true;
    rig.controller->update();
    const auto revision = rig.controller->revision();
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(rig.status().failed);
    CHECK(contains(rig.status().message, "runtime error"));
    rig.controller->update();
    CHECK(rig.controller->revision() == revision);

    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK(rig.status().message.empty());
    CHECK(rig.fake->loadCount() == 2);
}

TEST_CASE("After a reset of the host, a track with a runtime error is ready again") {
    Rig rig;
    rig.fake->setCpuLoad(0.7);
    rig.import("Good");
    const auto load = rig.fake->lastLoad("Good");
    for (int pass = 0; pass < 2; ++pass) {
        load->hasFailed = true;
        rig.controller->update();
        CHECK(rig.status().phase == TrackPhase::unavailable);
        CHECK(contains(rig.status().message, "runtime error"));
        load->hasFailed = false; // Instrument::reset() does this
        const auto revision = rig.controller->revision();
        rig.controller->update();
        CHECK(rig.controller->revision() > revision);
        CHECK(rig.status().phase == TrackPhase::ready);
        CHECK_FALSE(rig.status().failed);
        CHECK(contains(rig.status().message, "The tracks together need 70 percent")); // its load counts again
        CHECK_FALSE(contains(rig.status().message, "runtime error"));
    }
}

TEST_CASE("A knob without an effect is information, not a failure (K7)") {
    Rig rig;
    rig.fake->setKnobAudible({true, false, true, true});
    rig.import("Pad");
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().message == "Knob 2 (Knob B) does not change the sound.");
}

TEST_CASE("The user sees how many notes a pasted part lost (T6)") {
    Rig rig;
    Part part = FakeBackend::makePart("Long");
    part.notes.push_back({4.0, 0.25, 60, 0.8}); // after its only bar
    rig.controller->importPart(rig.id(), writePart(part, ""));
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(contains(rig.status().message, "1 of the notes start after bar 1"));
}

// --- processor load ---

TEST_CASE("Only a part that did not pass a check here is measured when it loads") {
    Rig rig;
    const auto wasMeasured = [&](const std::string& title) {
        return rig.fake->lastLoad(title)->settings.measureLoad;
    };
    rig.import("One");
    CHECK_FALSE(wasMeasured("One"));
    rig.import("Two");
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK_FALSE(wasMeasured("One"));
    rig.controller->duplicateTrack(rig.id());
    rig.controller->waitUntilIdle();
    CHECK_FALSE(wasMeasured("One"));
    rig.controller->removeTrack(rig.id(1));

    rig.controller->prepare({48000.0, 64});
    CHECK_FALSE(wasMeasured("One"));
    rig.controller->prepare({96000.0, 64}); // twice the work for each second
    CHECK(wasMeasured("One"));
    rig.controller->prepare({96000.0, 512});
    CHECK_FALSE(wasMeasured("One"));

    rig.controller->loadExample(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK(wasMeasured("Example 1"));

    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    REQUIRE_FALSE(wasMeasured("One"));
    rig.controller->replaceSession(Session(rig.session())); // as from a file
    rig.controller->waitUntilIdle();
    CHECK(wasMeasured("One"));
    CHECK(rig.status().phase == TrackPhase::ready);
}

TEST_CASE("A part from a file that needs more than the full processor time does not play (Q9)") {
    Rig rig;
    Session session = makeNewSession("fake");
    session.tracks[0].versions.push_back({1, "", "fake", "", "", {}, FakeBackend::makePart("Heavy")});
    session.tracks[0].currentVersion = 0;
    rig.fake->setCpuLoad(1.01);
    SECTION("the worker loads it") {
        rig.controller->replaceSession(session);
        rig.controller->waitUntilIdle();
    }
    SECTION("prepare loads it") {
        rig.fake->checkGate.close();
        rig.controller->replaceSession(session);
        rig.controller->prepare({44100.0, 512});
        rig.controller->prepare({44100.0, 512});
        rig.controller->waitUntilIdle();
    }
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(rig.status().failed);
    CHECK(contains(rig.status().message, "Version 1 did not load."));
    CHECK(contains(rig.status().message, "The part needs 101 percent of the processor time"));
    CHECK_FALSE(rig.sounds(0));
    CHECK(rig.fake->liveInstruments() == 0);
    CHECK(rig.session() == session); // the user can still remove notes or copy the part

    // The user selects it: it is measured again.
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::unavailable);
    rig.fake->setCpuLoad(0.99);
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.sounds(0));
}

TEST_CASE("A part from a file with short moments of too much work does not play (Q9)") {
    Rig rig;
    rig.import("Peaks");
    const Session session = rig.session();
    rig.fake->setCpuLoad(0.2);
    rig.fake->setPeakLoad(1.01);
    rig.controller->replaceSession(session);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(contains(rig.status().message, "too much processor time in some short moments"));
    CHECK_FALSE(rig.sounds(0));
    SECTION("a peak below the limit") {
        rig.fake->setPeakLoad(0.99);
    }
    SECTION("a slow computer, where the average is also high") {
        rig.fake->setCpuLoad(0.3);
        rig.fake->setPeakLoad(1.1);
    }
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
}

TEST_CASE("If all tracks together need much processor time, the message names the most expensive one") {
    Rig rig;
    rig.fake->setCpuLoad(0.25);
    rig.import("Light");
    rig.controller->addTrack();
    rig.fake->setCpuLoad(0.35);
    rig.import("Heavy", 1);
    CHECK(rig.status(0).message.empty()); // 60 percent is permitted
    CHECK(rig.status(1).message.empty());

    rig.controller->addTrack();
    rig.fake->setCpuLoad(0.05);
    rig.fake->setKnobAudible({false, true, true, true});
    rig.import("Small", 2);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(rig.status(i).phase == TrackPhase::ready); // no part is rejected
        CHECK_FALSE(rig.status(i).failed);
        CHECK(contains(rig.status(i).message, "The tracks together need 65 percent of the processor time."));
        CHECK(contains(rig.status(i).message, "The most expensive track is \"Heavy\" with 35 percent."));
        CHECK(rig.sounds(static_cast<int>(i)));
    }
    CHECK(contains(rig.status(2).message, "Knob 1 (Knob A) does not change the sound. The tracks"));

    const Session saved = rig.session();
    rig.controller->removeTrack(rig.id(1));
    CHECK(rig.status(0).message.empty());

    // The load of a session is measured and gives the same message.
    rig.fake->setCpuLoad(0.3);
    rig.controller->replaceSession(saved);
    rig.controller->waitUntilIdle();
    CHECK(contains(rig.status(0).message, "The tracks together need 90 percent"));

    // At a new sample rate the load can be different, also if all tracks still play.
    const auto revision = rig.controller->revision();
    rig.fake->setCpuLoad(0.1);
    rig.controller->prepare({44100.0, 512});
    CHECK(rig.status(0).message.empty());
    CHECK(rig.controller->revision() > revision);
}

TEST_CASE("A track that the overload protection stopped has a message, and loads again on request") {
    Rig rig;
    rig.engine.setOverloadProtection(true);
    rig.fake->setRenderLoad(0.9);
    rig.import("Heavy");
    rig.controller->addTrack();
    rig.fake->setRenderLoad(0.3);
    rig.import("Light", 1);
    rig.play(0, 48000);
    rig.controller->update();
    CHECK(rig.status(0).phase == TrackPhase::unavailable);
    CHECK(rig.status(0).failed);
    CHECK(contains(rig.status(0).message, "Version 1 stopped, because the tracks together needed more"));
    CHECK(contains(rig.status(0).message, "Then select this version to start it again."));
    CHECK(rig.status(1).phase == TrackPhase::ready);
    CHECK_FALSE(rig.sounds(0));
    CHECK(rig.sounds(1));
    const auto revision = rig.controller->revision();
    rig.controller->update();
    CHECK(rig.controller->revision() == revision);

    SECTION("the user selects the version again") {
        const int loads = rig.fake->loadCount();
        rig.controller->selectVersion(rig.id(), 0);
        CHECK(rig.status().phase == TrackPhase::loading);
        rig.controller->waitUntilIdle();
        CHECK(rig.fake->loadCount() == loads + 1);
    }
    SECTION("the host prepares a render without the protection") {
        rig.engine.setOverloadProtection(false);
        rig.controller->prepare({48000.0, 512});
        rig.play(0, 96000);
        rig.controller->update();
    }
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK(rig.status().message.empty());
    CHECK(rig.sounds(0));
}

TEST_CASE("A cancelled part changes nothing (G10)") {
    Rig rig;
    rig.import("Good");
    const Session before = rig.session();
    SECTION("during the check") {
        rig.fake->checkGate.close();
        rig.controller->importPart(rig.id(), Rig::json("New", "new prompt"));
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        rig.controller->cancelWork(rig.id());
        CHECK(rig.status().phase == TrackPhase::ready);
        rig.controller->waitUntilIdle(); // the gate stays closed: the cancel flag must stop the check
        CHECK(rig.fake->cancelledChecks() == 1);
    }
    SECTION("before the check starts") {
        rig.controller->addTrack();
        rig.fake->checkGate.close();
        rig.controller->importPart(rig.id(1), Rig::json("Blocker"));
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        const int checks = rig.fake->checks();
        rig.controller->importPart(rig.id(0), Rig::json("New"));
        rig.controller->cancelWork(rig.id(0));
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.fake->checks() == checks);
        CHECK(rig.title(1) == "Blocker");
        rig.controller->removeTrack(rig.id(1));
        CHECK(rig.track() == before.tracks[0]);
        return;
    }
    SECTION("during the load") {
        rig.fake->loadGate.close();
        rig.controller->loadExample(rig.id(), 1);
        REQUIRE(rig.fake->loadGate.waitForArrivals(1));
        rig.controller->cancelWork(rig.id());
        rig.fake->loadGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.fake->liveInstruments() == 1); // the instrument that came too late is unloaded
    }
    CHECK(rig.session() == before);
    CHECK_FALSE(rig.status().failed);
    CHECK(contains(rig.status().message, "Version 1 continues."));
    CHECK(rig.sounds(0));
}

TEST_CASE("Cancel without work, and cancel during a session load, do nothing") {
    Rig rig;
    rig.import("Good");
    const auto revision = rig.controller->revision();
    rig.controller->cancelWork(rig.id());
    CHECK(rig.controller->revision() == revision);

    rig.fake->loadGate.close();
    rig.controller->replaceSession(Session(rig.session()));
    rig.controller->cancelWork(rig.id());
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
}

TEST_CASE("Results that are out of date are dropped") {
    Rig rig;
    rig.import("One");
    rig.import("Two");
    rig.fake->checkGate.close();
    rig.controller->importPart(rig.id(), Rig::json("Late"));
    REQUIRE(rig.fake->checkGate.waitForArrivals(1));

    SECTION("the track was removed") {
        rig.controller->removeTrack(rig.id());
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.session().tracks.empty());
        rig.controller->undoRemove();
        rig.controller->waitUntilIdle();
        CHECK(rig.track().versions.size() == 2);
        CHECK(rig.title() == "Two");
    }
    SECTION("the user selected a different version") {
        rig.controller->selectVersion(rig.id(), 0);
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.track().versions.size() == 2);
        CHECK(rig.title() == "One");
    }
    SECTION("a newer part replaces it") {
        rig.controller->importPart(rig.id(), Rig::json("Newer"));
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.track().versions.size() == 3);
        CHECK(rig.title() == "Newer");
    }
    SECTION("the backend changed") {
        rig.controller->setBackend("other");
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.track().versions.size() == 2);
        CHECK(rig.status().phase == TrackPhase::needsGeneration);
    }
    SECTION("the session changed to one with the same track id") {
        Session next = makeNewSession("fake");
        REQUIRE(next.tracks[0].id == rig.id());
        rig.controller->replaceSession(next);
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.session() == next);
        CHECK(rig.status().phase == TrackPhase::empty);
    }
}

TEST_CASE("A result that is ready but not applied is also dropped") {
    Rig rig;
    rig.import("One");
    rig.fake->loadGate.close();
    rig.controller->loadExample(rig.id(), 0);
    REQUIRE(rig.fake->loadGate.waitForArrivals(1));
    rig.fake->loadGate.open();
    while (rig.fake->loadCount() < 2)
        std::this_thread::yield();
    rig.controller->cancelWork(rig.id());
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "One");
    CHECK(rig.track().versions.size() == 1);
    CHECK(rig.fake->liveInstruments() == 1);
}

TEST_CASE("Scale, loop length and muted steps keep the instrument (T4, T6, T8)") {
    Rig rig;
    rig.import("Pad");
    const auto load = rig.fake->lastLoad("Pad");
    const auto& heard = load->instrument->heard();
    rig.play(0, 24000);
    REQUIRE(heard.size() == 1);
    CHECK(heard[0].pitch == 60);

    rig.controller->setScale({2, ScaleType::minor});
    rig.play(0, 24000);
    CHECK(heard.back().pitch == 62);

    rig.controller->toggleStep(rig.id(), 0);
    CHECK(rig.part().mutedSteps == std::vector<int>{0});
    const auto count = heard.size();
    rig.play(0, 24000);
    CHECK(heard.size() == count);

    rig.controller->toggleStep(rig.id(), 4);
    rig.controller->toggleStep(rig.id(), 2);
    CHECK(rig.part().mutedSteps == std::vector<int>{0, 2, 4});
    rig.controller->toggleStep(rig.id(), 0);
    CHECK(rig.part().mutedSteps == std::vector<int>{2, 4});
    rig.play(0, 24000);
    CHECK(heard.size() == count + 1);

    rig.controller->setBars(8);
    rig.controller->setTempo(90.0);
    CHECK_FALSE(rig.controller->isBusy());
    CHECK(rig.fake->loadCount() == 1);
    CHECK(load->isAlive);
}

TEST_CASE("Values outside their limits do not get into the session") {
    Rig rig;
    rig.import("Pad");
    rig.controller->setTempo(500.0);
    CHECK(rig.session().tempo == kMaxTempo);
    rig.controller->setTempo(1.0);
    CHECK(rig.session().tempo == kMinTempo);
    rig.controller->setVolume(rig.id(), 7.0);
    CHECK(rig.track().volume == 1.0);
    rig.controller->setPan(rig.id(), -7.0);
    CHECK(rig.track().pan == -1.0);
    rig.controller->setScale({-1, ScaleType::major});
    CHECK(rig.session().scale == Scale{11, ScaleType::major});
    rig.controller->setKnobPosition(rig.id(), 0, 9.0, false);
    CHECK(rig.part().knobs[0].value == 1.0);

    const Session before = rig.session();
    const auto revision = rig.controller->revision();
    const double nan = std::nan("");
    rig.controller->setTempo(nan);
    rig.controller->setVolume(rig.id(), nan);
    rig.controller->setPan(rig.id(), nan);
    rig.controller->setKnobPosition(rig.id(), 0, nan, true);
    rig.controller->setKnobPosition(rig.id(), 4, 0.1, true);
    rig.controller->setKnobPosition(rig.id(), -1, 0.1, true);
    rig.controller->resetKnob(rig.id(), 4);
    rig.controller->setKnobLocked(rig.id(), -1, true);
    rig.controller->setBars(3);
    rig.controller->toggleStep(rig.id(), -1);
    rig.controller->toggleStep(rig.id(), 16);
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->selectVersion(rig.id(), -1);
    rig.controller->loadExample(rig.id(), 99);
    rig.controller->loadExample(rig.id(), -1);
    CHECK(rig.session() == before);
    CHECK(rig.controller->revision() == revision);
}

TEST_CASE("Calls for a track that does not exist do nothing") {
    Rig rig;
    const Session before = rig.session();
    const auto revision = rig.controller->revision();
    constexpr std::uint64_t none = 999;
    auto& c = *rig.controller;
    c.removeTrack(none);
    c.moveTrack(none, 0);
    c.setPrompt(none, "text");
    c.toggleStep(none, 0);
    c.setVolume(none, 0.1);
    c.setPan(none, 0.1);
    c.setMute(none, true);
    c.setSolo(none, true);
    c.setKnobPosition(none, 0, 0.1, true);
    c.resetKnob(none, 0);
    c.setKnobLocked(none, 0, true);
    c.importPart(none, Rig::json("Pad"));
    c.loadExample(none, 0);
    c.cancelWork(none);
    c.selectVersion(none, 0);
    c.undoRemove();
    CHECK_FALSE(c.duplicateTrack(none));
    CHECK(c.status(none).phase == TrackPhase::empty);
    CHECK(rig.session() == before);
    CHECK(c.revision() == revision);
}

TEST_CASE("The revision increases only on real changes") {
    Rig rig;
    rig.import("Pad");
    auto& c = *rig.controller;
    const auto id = rig.id();
    const auto changesRevision = [&](auto action) {
        const auto before = c.revision();
        action();
        return c.revision() > before;
    };
    const auto twice = [&](auto action) { // the second call has no effect
        CHECK(changesRevision(action));
        CHECK_FALSE(changesRevision(action));
    };
    twice([&] { c.setTempo(100.0); });
    twice([&] { c.setScale({5, ScaleType::blues}); });
    twice([&] { c.setBars(2); });
    twice([&] { c.setPrompt(id, "text"); });
    twice([&] { c.setVolume(id, 0.3); });
    twice([&] { c.setPan(id, 0.3); });
    twice([&] { c.setMute(id, true); });
    twice([&] { c.setSolo(id, true); });
    twice([&] { c.setKnobPosition(id, 1, 0.3, false); });
    twice([&] { c.setKnobPosition(id, 1, 0.3, true); }); // the lock is a change
    twice([&] { c.setKnobLocked(id, 1, false); });
    twice([&] { c.resetKnob(id, 1); });
    twice([&] { c.setBackend("other"); });
    c.setBackend("fake");
    c.waitUntilIdle();
    CHECK_FALSE(changesRevision([&] { c.update(); }));
    CHECK_FALSE(changesRevision([&] { c.waitUntilIdle(); }));
    CHECK_FALSE(changesRevision([&] { c.moveTrack(id, 0); }));
    CHECK_FALSE(changesRevision([&] { c.selectVersion(id, 0); }));
    CHECK_FALSE(changesRevision([&] { c.prepare({}); }));

    // The host sends the values back as float. That is not a change.
    c.setVolume(id, 0.7);
    c.setPan(id, 0.123456789);
    c.setKnobPosition(id, 0, 0.123456789, false);
    const Session before = rig.session();
    CHECK_FALSE(changesRevision([&] {
        c.setVolume(id, 0.7f);
        c.setPan(id, static_cast<float>((0.123456789 + 1.0) * 0.5) * 2.0 - 1.0);
        c.setKnobPosition(id, 0, 0.123456789f, false);
    }));
    CHECK(rig.session() == before);
}

TEST_CASE("The controller tells when a track waits for a version, and when the version arrives (H6)") {
    Rig rig;
    SessionController& controller = *rig.controller;
    CHECK_FALSE(controller.hasPendingChange());

    rig.fake->checkGate.close();
    controller.importPart(rig.id(), Rig::json("One"));
    CHECK(controller.hasPendingChange()); // during the check
    CHECK(controller.versionChanges() == 0);
    rig.fake->loadGate.close();
    rig.fake->checkGate.open();
    while (rig.status().phase != TrackPhase::loading)
        controller.update();
    CHECK(controller.hasPendingChange()); // during the load
    rig.fake->loadGate.open();
    controller.waitUntilIdle();
    CHECK_FALSE(controller.hasPendingChange());
    CHECK(controller.versionChanges() == 1);

    // A version that does not load stays in the list, so the session is different.
    rig.fake->setLoadError("no memory");
    rig.import("Two");
    REQUIRE(rig.track().versions.size() == 2);
    CHECK(controller.versionChanges() == 2);
    rig.fake->setLoadError("");

    rig.fake->setCheckError("too loud");
    rig.import("Three");
    CHECK(controller.versionChanges() == 2);
    controller.selectVersion(rig.id(), 1);
    CHECK(controller.hasPendingChange());
    controller.cancelWork(rig.id());
    CHECK_FALSE(controller.hasPendingChange());
    controller.selectVersion(rig.id(), 1);
    controller.waitUntilIdle();
    CHECK(controller.versionChanges() == 3);

    // These change the revision, but no version arrives.
    const auto revision = controller.revision();
    controller.setVolume(rig.id(), 0.1);
    controller.setTempo(99.0);
    CHECK(controller.revision() > revision);
    const Session copy = rig.session();
    rig.fake->loadGate.close();
    controller.replaceSession(copy);
    CHECK(controller.isBusy());
    CHECK_FALSE(controller.hasPendingChange());
    rig.fake->loadGate.open();
    controller.waitUntilIdle();
    CHECK(controller.versionChanges() == 3);
}

TEST_CASE("A knob changes the session and the sound, and only the user locks it (K2, K4)") {
    Rig rig;
    rig.import("Pad");
    rig.play(0, 512); // the first block has the start position of the version
    rig.changes.clear();
    rig.controller->setKnobPosition(rig.id(), 0, 0.25, false);
    CHECK(rig.part().knobs[0].value == 0.25);
    CHECK_FALSE(rig.part().knobs[0].locked);
    rig.play(0, 512);
    CHECK(rig.fake->lastLoad("Pad")->instrument->lastKnobs()[0] == 0.25);

    rig.controller->setKnobPosition(rig.id(), 0, 0.75, true);
    CHECK(rig.part().knobs[0].locked);
    CHECK(rig.changes.empty());

    rig.controller->resetKnob(rig.id(), 0);
    CHECK(rig.part().knobs[0].value == 0.5);
    CHECK(rig.changes == std::vector<Change>{{0, Param::knob1, 0.5f}});
    rig.play(0, 512);
    CHECK(rig.fake->lastLoad("Pad")->instrument->lastKnobs()[0] == 0.5);
    CHECK(rig.fake->loadCount() == 1);
}

TEST_CASE("Mix values go to the engine without a callback (T7, T9)") {
    Rig rig;
    rig.import("Pad");
    rig.changes.clear();
    rig.controller->setMute(rig.id(), true);
    rig.play(0, 4800);
    CHECK_FALSE(rig.sounds(0));
    rig.controller->setMute(rig.id(), false);
    CHECK(rig.sounds(0));
    const auto second = rig.controller->addTrack();
    rig.changes.clear();
    rig.controller->setSolo(*second, true);
    rig.play(0, 4800);
    CHECK_FALSE(rig.sounds(0));
    CHECK(rig.changes.empty());
}

TEST_CASE("A locked knob stays through a new part (K4)") {
    Rig rig;
    rig.import("One");
    rig.controller->setKnobPosition(rig.id(), 2, 0.9, true);
    const Knob locked = rig.part().knobs[2];

    Part next = FakeBackend::makePart("Two");
    for (Knob& knob : next.knobs) {
        knob.label = "New";
        knob.unit = "Hz";
        knob.min = 20.0;
        knob.max = 2000.0;
        knob.def = knob.value = 200.0;
    }
    rig.fake->checkGate.close();
    rig.controller->importPart(rig.id(), writePart(next, ""));
    SECTION("it does not move during the check") {
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.part().knobs[2] == locked);
    }
    SECTION("the user moves it during the check") {
        rig.controller->setKnobPosition(rig.id(), 2, 0.1, true);
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.part().knobs[2].value == Catch::Approx(0.1));
        CHECK(rig.part().knobs[2].label == locked.label);
    }
    CHECK(rig.title() == "Two");
    CHECK(rig.part().knobs[0].label == "New");
    CHECK(rig.track().versions[0].part.knobs[2].label == locked.label);

    rig.controller->setKnobLocked(rig.id(), 2, false);
    rig.controller->importPart(rig.id(), writePart(next, ""));
    rig.controller->waitUntilIdle();
    CHECK(rig.part().knobs[2].label == "New");
}

TEST_CASE("A knob that the user locks after the import also stays (K4)") {
    Rig rig;
    rig.import("One");
    const auto importTwo = [&] {
        Part next = FakeBackend::makePart("Two");
        for (Knob& knob : next.knobs)
            knob = {"New", 20.0, 2000.0, 200.0, 200.0, "Hz", false};
        rig.controller->importPart(rig.id(), writePart(next, ""));
    };
    const int checks = rig.fake->checks();
    SECTION("during the check") {
        rig.fake->checkGate.close();
        importTwo();
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        rig.controller->setKnobPosition(rig.id(), 1, 0.9, true);
        rig.fake->checkGate.open();
    }
    SECTION("during the load") {
        rig.fake->loadGate.close();
        importTwo();
        while (rig.status().phase == TrackPhase::checking)
            rig.controller->update();
        REQUIRE(rig.fake->loadGate.waitForArrivals(1));
        rig.controller->setKnobPosition(rig.id(), 1, 0.9, true);
        rig.fake->loadGate.open();
    }
    const Knob locked = rig.part().knobs[1];
    REQUIRE(locked.value == Catch::Approx(0.9));
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Two");
    CHECK(rig.part().knobs[1] == locked);
    CHECK(rig.part().knobs[0].label == "New");
    // The first check did not know this knob.
    CHECK(rig.fake->checks() == checks + 2);
    CHECK(rig.fake->lastCheckedPart().knobs[1] == locked);
    CHECK(rig.track().versions.size() == 2);
}

TEST_CASE("If the new part does not work with a knob that is locked late, the old version continues (K4)") {
    Rig rig;
    rig.import("One");
    rig.fake->loadGate.close();
    rig.controller->importPart(rig.id(), Rig::json("Two"));
    while (rig.status().phase == TrackPhase::checking)
        rig.controller->update();
    rig.controller->setKnobPosition(rig.id(), 1, 0.9, true);
    rig.fake->setCheckError("the instrument is silent");
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "One");
    CHECK(contains(rig.status().message, "the instrument is silent. Version 1 continues."));
    CHECK(rig.track().versions.size() == 1);
}

TEST_CASE("A knob that the user unlocks during the check stays in the new part, without the lock (K4)") {
    Rig rig;
    rig.import("One");
    rig.controller->setKnobPosition(rig.id(), 1, 0.9, true);
    Part next = FakeBackend::makePart("Two");
    next.knobs[1] = {"New", 20.0, 2000.0, 200.0, 200.0, "Hz", false};
    rig.fake->checkGate.close();
    rig.controller->importPart(rig.id(), writePart(next, ""));
    rig.controller->setKnobLocked(rig.id(), 1, false);
    rig.fake->checkGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Two");
    CHECK(rig.part().knobs[1].label == "Knob B");
    CHECK(rig.part().knobs[1].value == Catch::Approx(0.9));
    CHECK_FALSE(rig.part().knobs[1].locked);
}

TEST_CASE("A version comes back with its knobs (G9, K6)") {
    Rig rig;
    rig.import("One");
    rig.controller->setKnobPosition(rig.id(), 0, 0.2, false);
    rig.import("Two");
    rig.play(0, 512);
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
    rig.play(0, 512);
    const auto two = rig.fake->lastLoad("Two");
    REQUIRE(two->instrument->lastKnobs()[0] == Catch::Approx(0.9));

    // A block can start at any time during the switch. Here it starts in each callback.
    rig.changes.clear();
    std::vector<double> oldKnob;
    rig.controller->onParameterChanged = [&](int slot, Param param, float value) {
        rig.changes.push_back({slot, param, value});
        rig.play(0, 64);
        oldKnob.push_back(two->instrument->lastKnobs()[0]);
    };
    rig.controller->selectVersion(rig.id(), 0);
    CHECK(rig.title() == "Two"); // plays until the other one is loaded
    CHECK(rig.status().phase == TrackPhase::loading);
    CHECK(rig.changes.empty());
    rig.controller->waitUntilIdle();

    CHECK(rig.title() == "One");
    CHECK(rig.part().knobs[0].value == Catch::Approx(0.2));
    CHECK(rig.track().versions[1].part.knobs[0].value == Catch::Approx(0.9));
    REQUIRE(rig.changes.size() == 4);
    CHECK(lastValue(rig.changes, 0, Param::knob1) == Catch::Approx(0.2f));
    for (const double value : oldKnob)
        CHECK(value == Catch::Approx(0.9)); // the old sound does not jump
    rig.play(0, 512);
    CHECK(rig.fake->lastLoad("One")->instrument->lastKnobs()[0] == Catch::Approx(0.2));
}

TEST_CASE("A new version starts with its own knobs, also if a host parameter still has the old value") {
    Rig rig;
    rig.import("One");
    rig.play(0, 512);
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
    rig.import("Two");
    rig.engine.setKnob(0, 0, 0.9f); // the plugin writes its parameters at the start of each block
    rig.play(0, 512);
    CHECK(rig.fake->lastLoad("Two")->instrument->lastKnobs()[0] == 0.5);
}

TEST_CASE("Automation and the user win over the start positions of a new version (H3)") {
    Rig rig;
    rig.import("One");
    rig.play(0, 512);
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
    rig.import("Two");
    SECTION("automation") {
        rig.engine.setKnob(0, 0, 0.7f);
    }
    SECTION("the user") {
        rig.controller->setKnobPosition(rig.id(), 0, 0.7, true);
    }
    rig.play(0, 512);
    CHECK(rig.fake->lastLoad("Two")->instrument->lastKnobs()[0] == Catch::Approx(0.7));
}

TEST_CASE("A knob that moves between prepare and the first block acts from the first block (H3, C9)") {
    Rig rig;
    rig.import("One");
    const auto bounce = [&](int block) {
        std::vector<float> left(4096), right(left);
        for (int done = 0; done < 4096; done += block) {
            Transport transport;
            transport.playing = true;
            transport.beat = done * 2.0 / 48000.0;
            OutputBuffers outputs;
            outputs.slots[0] = {left.data() + done, right.data() + done};
            rig.engine.process(transport, outputs, block);
        }
        return left;
    };
    std::vector<std::vector<float>> passes;
    for (const int block : {64, 512}) {
        rig.controller->setKnobPosition(rig.id(), 0, 0.5, false); // the value of the session
        rig.engine.prepare(48000.0, 512);
        rig.controller->prepare({48000.0, 512});
        rig.engine.setKnob(0, 0, 1.0f); // the host starts its automation
        passes.push_back(bounce(block));
        rig.engine.reset();
        passes.push_back(bounce(block));
    }
    CHECK(Rig::peak(passes[0]) > 0.001f);
    CHECK(passes[1] == passes[0]); // the second pass
    CHECK(passes[2] == passes[0]); // a different block size
    CHECK(passes[3] == passes[0]);
}

TEST_CASE("Only the current versions stay loaded") {
    Rig rig;
    for (const char* title : {"One", "Two", "Three"})
        rig.import(title);
    rig.play(0, 512);
    rig.finishTails();
    CHECK(rig.fake->liveInstruments() == 1);
    CHECK(rig.fake->lastLoad("Three")->isAlive);
}

TEST_CASE("The prompt follows the selected version, but typed text stays") {
    Rig rig;
    rig.controller->importPart(rig.id(), Rig::json("One", "first"));
    rig.controller->waitUntilIdle();
    rig.controller->importPart(rig.id(), Rig::json("Two", "second"));
    rig.controller->waitUntilIdle();
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK(rig.track().prompt == "first");
    rig.controller->setPrompt(rig.id(), "typed");
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->waitUntilIdle();
    CHECK(rig.track().prompt == "typed");
}

TEST_CASE("The current version stays if the user selects it during a load") {
    Rig rig;
    rig.import("One");
    rig.import("Two");
    rig.fake->loadGate.close();
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->selectVersion(rig.id(), 1);
    CHECK(rig.status().phase == TrackPhase::ready);
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Two");
}

TEST_CASE("A track keeps ten versions, and the current one is never removed (G9)") {
    Rig rig;
    for (int i = 1; i <= 12; ++i)
        rig.import("Part " + std::to_string(i));
    REQUIRE(rig.track().versions.size() == 10);
    CHECK(rig.track().versions.front().number == 3);
    CHECK(rig.track().current()->number == 12);

    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    REQUIRE(rig.track().current()->number == 3);
    rig.fake->setLoadError("no memory");
    rig.import("Part 13");
    REQUIRE(rig.track().versions.size() == 10);
    CHECK(rig.track().current()->number == 3);
    CHECK(rig.track().versions[1].number == 5);
    CHECK(rig.track().versions.back().number == 13);
}

TEST_CASE("The versions of a different backend do not count (S3, S4)") {
    Rig rig;
    rig.import("One");
    rig.import("Two");
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.controller->setBackend("other");
    for (int i = 1; i <= 12; ++i)
        rig.import("Part " + std::to_string(i));
    REQUIRE(rig.track().versions.size() == 12);
    CHECK(rig.track().versions[2].part.title == "Part 3");
    CHECK(rig.title() == "Part 12");

    const auto loaded = loadSession(saveSession(rig.session()));
    REQUIRE(loaded.session);
    CHECK(*loaded.session == rig.session());

    rig.controller->setBackend("fake");
    CHECK(rig.title() == "One");
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
}

TEST_CASE("Tracks can be added up to 16, each with its own slot (T1)") {
    Rig rig;
    std::set<std::uint64_t> ids{rig.id()};
    std::set<int> slots{rig.track().slot};
    for (int i = 1; i < kMaxTracks; ++i) {
        rig.changes.clear();
        const auto id = rig.controller->addTrack();
        REQUIRE(id);
        ids.insert(*id);
        slots.insert(rig.track(static_cast<std::size_t>(i)).slot);
        CHECK(hasAllParameters(rig.changes, i));
    }
    CHECK(ids.size() == 16);
    CHECK(slots.size() == 16);
    const auto revision = rig.controller->revision();
    CHECK_FALSE(rig.controller->addTrack());
    CHECK_FALSE(rig.controller->duplicateTrack(rig.id()));
    CHECK(rig.controller->revision() == revision);

    for (std::size_t i = 0; i < 16; ++i)
        rig.controller->importPart(rig.id(i), Rig::json("Part " + std::to_string(i)));
    rig.controller->waitUntilIdle();
    for (std::size_t i = 0; i < 16; ++i) {
        CHECK(rig.title(i) == "Part " + std::to_string(i));
        CHECK(rig.status(i).phase == TrackPhase::ready);
        CHECK(rig.sounds(static_cast<int>(i)));
    }
}

TEST_CASE("Reorder keeps slot, sound and automation (T2)") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    const auto tracks = rig.session().tracks;
    const auto order = [&] {
        std::vector<int> slots;
        for (const Track& track : rig.session().tracks) {
            CHECK(track == tracks[static_cast<std::size_t>(track.slot)]);
            slots.push_back(track.slot);
        }
        return slots;
    };
    rig.changes.clear();
    rig.controller->moveTrack(tracks[0].id, 2);
    CHECK(order() == std::vector<int>{1, 2, 0, 3});
    rig.controller->moveTrack(tracks[3].id, 0);
    CHECK(order() == std::vector<int>{3, 1, 2, 0});
    rig.controller->moveTrack(tracks[3].id, 99);
    CHECK(order() == std::vector<int>{1, 2, 0, 3});
    rig.controller->moveTrack(tracks[3].id, -5);
    CHECK(order() == std::vector<int>{3, 1, 2, 0});
    CHECK(rig.changes.empty());
    CHECK(rig.fake->loadCount() == 4);
}

TEST_CASE("A duplicate has the same state, a new id and a new slot (T2)") {
    Rig rig;
    rig.import("One");
    rig.import("Two");
    rig.controller->addTrack();
    rig.controller->setVolume(rig.id(), 0.25);
    rig.controller->setPan(rig.id(), -0.5);
    rig.controller->setKnobPosition(rig.id(), 3, 0.1, true);
    rig.changes.clear();
    const auto id = rig.controller->duplicateTrack(rig.id());
    REQUIRE(id);
    REQUIRE(rig.session().tracks.size() == 3);
    CHECK(rig.id(1) == *id);
    CHECK(rig.track(1).slot == 2);
    Track copy = rig.track(1);
    copy.id = rig.track().id;
    copy.slot = rig.track().slot;
    CHECK(copy == rig.track());

    CHECK(hasAllParameters(rig.changes, 2));
    CHECK(lastValue(rig.changes, 2, Param::volume) == 0.25f);
    CHECK(lastValue(rig.changes, 2, Param::pan) == -0.5f);
    CHECK(lastValue(rig.changes, 2, Param::knob4) == Catch::Approx(0.1f));
    rig.controller->waitUntilIdle();
    CHECK(rig.status(1).phase == TrackPhase::ready);
    CHECK(rig.sounds(2));

    rig.controller->setKnobPosition(*id, 3, 0.8, true);
    CHECK(rig.part(0).knobs[3].value == Catch::Approx(0.1)); // the tracks are independent
}

TEST_CASE("Undo brings a removed track back completely (T2)") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    rig.controller->loadExample(rig.id(1), 4);
    rig.controller->waitUntilIdle();
    rig.controller->setMute(rig.id(1), true);
    rig.controller->setSolo(rig.id(1), true);
    rig.controller->setKnobPosition(rig.id(1), 0, 0.3, true);
    const Session before = rig.session();
    const int slot = rig.track(1).slot;
    const auto id = rig.id(1);

    rig.changes.clear();
    rig.controller->removeTrack(id);
    CHECK(rig.session().tracks.size() == 3);
    CHECK(rig.controller->canUndoRemove());
    CHECK(lastValue(rig.changes, slot, Param::solo) == 0.0f);
    rig.play(slot, 48000);
    CHECK_FALSE(rig.sounds(slot));
    CHECK(rig.sounds(0)); // the solo of the removed track must not silence the others

    SECTION("into the same slot") {
        rig.changes.clear();
        rig.controller->undoRemove();
        CHECK(rig.session() == before);
        CHECK(hasAllParameters(rig.changes, slot));
        CHECK(lastValue(rig.changes, slot, Param::knob1) == Catch::Approx(0.3f));
        CHECK(lastValue(rig.changes, slot, Param::solo) == 1.0f);
        rig.controller->waitUntilIdle();
        CHECK(rig.status(1).phase == TrackPhase::ready);
        CHECK_FALSE(rig.controller->canUndoRemove());
    }
    SECTION("into a free slot, if a new track has the old one") {
        const auto added = rig.controller->addTrack();
        REQUIRE(rig.session().find(*added)->slot == slot);
        CHECK(*added != id);
        rig.controller->undoRemove();
        CHECK(rig.id(1) == id);
        CHECK(rig.track(1).slot == 4);
        CHECK(rig.track(1).versions == before.tracks[1].versions);
    }
    SECTION("not while the session is full") {
        while (rig.controller->addTrack()) {
        }
        CHECK_FALSE(rig.controller->canUndoRemove());
        rig.controller->undoRemove();
        CHECK(rig.session().tracks.size() == 16);
        rig.controller->removeTrack(rig.session().tracks.back().id);
        CHECK(rig.controller->canUndoRemove());
    }
    SECTION("several tracks, the last one first") {
        rig.controller->removeTrack(rig.id(0));
        rig.controller->undoRemove();
        rig.controller->undoRemove();
        CHECK(rig.session() == before);
    }
    SECTION("after a change of the backend") {
        rig.controller->setBackend("other");
        rig.controller->undoRemove();
        CHECK(rig.status(1).phase == TrackPhase::needsGeneration);
        rig.controller->setBackend("fake");
        CHECK(rig.session() == before);
        rig.controller->waitUntilIdle();
        CHECK(rig.status(1).phase == TrackPhase::ready);
    }
    SECTION("not after a new session") {
        rig.controller->newSession();
        CHECK_FALSE(rig.controller->canUndoRemove());
    }
}

TEST_CASE("The tail of a silent track stays silent when a new track takes its slot (T9)") {
    // Each track starts its note in the first block, and the note has a long release.
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    const auto id = rig.id(2);
    float level = 0.0f;
    switch (GENERATE(0, 1, 2)) {
    case 0:
        rig.controller->setMute(id, true);
        break;
    case 1:
        rig.controller->setSolo(rig.id(0), true);
        break;
    default:
        rig.controller->setVolume(id, 0.004);
        level = 0.004f;
    }
    rig.play(2, 4800);
    CHECK(Rig::peak(rig.play(2, 2048)) <= level);

    SECTION("remove and add") {
        rig.controller->setSolo(rig.id(0), false);
        rig.controller->setMute(id, true); // for the case of the solo
        rig.play(2, 4800);
        rig.play(2, 2048); // a new note
        rig.controller->removeTrack(id);
        const auto added = rig.controller->addTrack();
        REQUIRE(rig.session().find(*added)->slot == 2);
    }
    SECTION("a session with a track in the same slot") {
        Session next = makeNewSession("fake");
        next.tracks[0].slot = 2;
        rig.controller->replaceSession(next);
    }
    SECTION("a new session") {
        rig.controller->newSession();
    }
    CHECK(rig.fake->lastLoad("Example 3")->isAlive); // it still rings out
    CHECK(Rig::peak(rig.play(2, 24000)) <= level);
}

TEST_CASE("The tail of a removed track keeps its volume, and then the slot has default values") {
    Rig rig;
    rig.import("Pad");
    rig.controller->setMute(rig.id(), true);
    rig.play(0, 4800);
    rig.controller->removeTrack(rig.id());
    rig.controller->update();
    CHECK(Rig::peak(rig.play(0, 4800)) == 0.0f);
    rig.finishTails();
    CHECK(rig.fake->liveInstruments() == 0);

    // A program that does not come from the controller shows the mix of the free slot.
    FakeInstrument::Options options;
    options.sound = FakeSound::constant;
    rig.engine.setProgram(0, {std::make_shared<FakeInstrument>(options), {}, 1.0, {}});
    CHECK(rig.play(0, 4800).back() == Catch::Approx(0.5f));
}

TEST_CASE("The example session has four tracks with parts (G12)") {
    Rig rig;
    rig.changes.clear();
    rig.controller->loadExampleSession();
    REQUIRE(rig.session().tracks.size() == 4);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(rig.track(i).slot == static_cast<int>(i));
        CHECK(rig.track(i).prompt == "example prompt " + std::to_string(i + 1));
        CHECK(rig.track(i).current()->origin == VersionOrigin::example);
        CHECK(rig.status(i).phase == TrackPhase::loading);
        CHECK(hasAllParameters(rig.changes, static_cast<int>(i)));
    }
    rig.controller->waitUntilIdle();
    for (std::size_t i = 0; i < 4; ++i)
        CHECK(rig.sounds(static_cast<int>(i)));
    CHECK(rig.fake->checks() == 0);
}

TEST_CASE("An example becomes a new version of the track") {
    Rig rig;
    rig.import("One");
    rig.controller->loadExample(rig.id(), 2);
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Example 3");
    CHECK(rig.track().current()->number == 2);
    CHECK(rig.track().prompt == "example prompt 3");
    CHECK(rig.track().current()->origin == VersionOrigin::example);
}

TEST_CASE("A replaced session sends all values and stops the old sounds") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    rig.controller->setSolo(rig.id(2), true);
    rig.play(0, 512);

    Session next = makeNewSession("fake");
    next.tracks[0].slot = 7;
    next.tracks[0].volume = 0.1;
    rig.changes.clear();
    rig.controller->replaceSession(next);
    CHECK(rig.session() == next);
    CHECK(hasAllParameters(rig.changes, 7));
    CHECK(lastValue(rig.changes, 7, Param::volume) == 0.1f);
    CHECK(lastValue(rig.changes, 2, Param::solo) == 0.0f);
    rig.finishTails();
    CHECK(rig.fake->liveInstruments() == 0);
    for (int slot = 0; slot < kMaxTracks; ++slot)
        CHECK_FALSE(rig.sounds(slot));

    rig.controller->importPart(rig.id(), Rig::json("Pad"));
    rig.controller->waitUntilIdle();
    CHECK(rig.sounds(7)); // no hidden solo from the old session
}

TEST_CASE("A session from code with bad slots and ids is repaired") {
    Rig rig;
    Session bad;
    bad.backendId = "fake";
    bad.tracks.resize(18);
    bad.tracks[0].slot = 40;
    bad.tracks[1].currentVersion = 5;
    bad.tracks[2].id = 3;
    bad.tracks[3].id = 3;
    rig.controller->replaceSession(bad);
    REQUIRE(rig.session().tracks.size() == 16);
    std::set<std::uint64_t> ids;
    std::set<int> slots;
    for (const Track& track : rig.session().tracks) {
        ids.insert(track.id);
        slots.insert(track.slot);
        CHECK(track.id < rig.session().nextTrackId);
        CHECK(track.currentVersion == -1);
    }
    CHECK(ids.size() == 16);
    CHECK_FALSE(ids.contains(0));
    CHECK(slots.size() == 16);
    CHECK(*slots.begin() == 0);
    CHECK(*slots.rbegin() == 15);
}

TEST_CASE("A new session has one empty track and default values") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->setTempo(90.0);
    rig.controller->newSession();
    rig.controller->waitUntilIdle();
    CHECK(rig.session() == makeNewSession("fake"));
    CHECK(rig.status().phase == TrackPhase::empty);
}

TEST_CASE("A backend round trip leaves the session as it was (S3, S4)") {
    Rig rig;
    rig.import("One");
    rig.import("Two");
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.controller->addTrack(); // empty
    const Session before = rig.session();

    rig.controller->setBackend("other");
    CHECK(rig.session().backendId == "other");
    CHECK(rig.status(0).phase == TrackPhase::needsGeneration);
    CHECK_FALSE(rig.status(0).failed);
    CHECK_FALSE(rig.status(0).message.empty());
    CHECK(rig.status(1).phase == TrackPhase::empty);
    CHECK(rig.title() == "One"); // title and notes stay
    CHECK(rig.track().versions == before.tracks[0].versions);
    rig.controller->waitUntilIdle();
    rig.play(0, 48000);
    CHECK_FALSE(rig.sounds(0));
    CHECK(rig.other->loadCount() == 0);

    SECTION("without edits") {
        rig.controller->setBackend("fake");
        CHECK(rig.session() == before);
        rig.controller->waitUntilIdle();
        CHECK(rig.status().phase == TrackPhase::ready);
        CHECK(rig.sounds(0));
    }
    SECTION("through a file") {
        const auto loaded = loadSession(saveSession(rig.session()));
        REQUIRE(loaded.session);
        rig.controller->replaceSession(*loaded.session);
        CHECK(rig.status().phase == TrackPhase::needsGeneration);
        rig.controller->setBackend("fake");
        CHECK(rig.session() == before);
    }
    SECTION("with a new version in between, each backend shows its own version") {
        rig.import("Three");
        CHECK(rig.track().current()->backendId == "other");
        CHECK(rig.status().phase == TrackPhase::ready);
        const Session changed = rig.session();

        rig.changes.clear();
        rig.controller->setBackend("fake");
        CHECK(rig.title() == "One"); // not the latest one: the user had selected it
        CHECK(lastValue(rig.changes, 0, Param::knob1) == 0.5f);
        rig.controller->setBackend("other");
        CHECK(rig.session() == changed);
        rig.controller->waitUntilIdle();
        CHECK(rig.sounds(0));
    }
    SECTION("with a new version in between, and through a file") {
        rig.import("Three");
        const auto loaded = loadSession(saveSession(rig.session()));
        REQUIRE(loaded.session);
        CHECK(*loaded.session == rig.session());
        rig.controller->replaceSession(*loaded.session);
        CHECK(rig.title() == "Three");
        rig.controller->setBackend("fake");
        CHECK(rig.title() == "One"); // not the latest one: the user had selected it
    }
    SECTION("a version of a different backend cannot be selected") {
        rig.controller->selectVersion(rig.id(), 1);
        rig.controller->waitUntilIdle();
        CHECK(rig.title() == "One");
        CHECK(rig.status().failed);
        CHECK(contains(rig.status().message, "Version 2 needs the backend \"fake\"."));
        CHECK(rig.status().phase == TrackPhase::needsGeneration);
    }
}

TEST_CASE("Without a memory, a backend shows its latest version (S3)") {
    Rig rig;
    Session session = makeNewSession("other");
    for (const char* backend : {"fake", "fake", "other"}) {
        TrackVersion version;
        version.number = static_cast<int>(session.tracks[0].versions.size()) + 1;
        version.backendId = backend;
        version.part = FakeBackend::makePart("V" + std::to_string(version.number));
        session.tracks[0].versions.push_back(version);
    }
    session.tracks[0].currentVersion = 2;
    rig.controller->replaceSession(session);
    rig.controller->setBackend("fake");
    CHECK(rig.title() == "V2");
    rig.controller->setBackend("other");
    CHECK(rig.session() == session);
}

TEST_CASE("After an edit, a backend without versions shows the title of the new version") {
    Rig rig;
    rig.import("One");
    rig.controller->setBackend("other");
    rig.controller->setBackend("fake");
    rig.import("Two");
    rig.controller->setBackend("other");
    CHECK(rig.title() == "Two");
}

TEST_CASE("A session for a backend that is not installed opens and saves without loss (S5)") {
    Rig rig;
    rig.import("One");
    Session session = rig.session();
    session.backendId = "missing";
    session.tracks[0].versions[0].backendId = "missing";
    rig.controller->replaceSession(session);
    rig.controller->waitUntilIdle();
    CHECK(rig.session() == session);
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(contains(rig.status().message, "\"missing\" is not installed"));
    const auto loaded = loadSession(saveSession(rig.session()));
    REQUIRE(loaded.session);
    CHECK(*loaded.session == session);

    const auto revision = rig.controller->revision();
    rig.controller->importPart(rig.id(), Rig::json("Two"));
    rig.controller->loadExample(rig.id(), 0);
    rig.controller->selectVersion(rig.id(), 0);
    CHECK(rig.controller->revision() == revision);
    rig.controller->prepare({44100.0, 256});

    rig.controller->setBackend("fake");
    CHECK(rig.status().phase == TrackPhase::needsGeneration);
    rig.import("Two");
    CHECK(rig.status().phase == TrackPhase::ready);
    rig.controller->setBackend("missing");
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(rig.title() == "One");

    rig.controller->newSession(); // a new session uses a backend that is installed
    CHECK(rig.session().backendId == "fake");
}

TEST_CASE("A backend that cannot start gives its reason (B10)") {
    Rig rig;
    rig.import("One");
    rig.other->setUnavailable("The library is too old");
    rig.controller->setBackend("other");
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(rig.status().failed);
    CHECK(contains(rig.status().message, "Fake other cannot start. Reason: The library is too old."));
    rig.controller->setBackend("fake");
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
}

TEST_CASE("A registry without backends does not stop the app") {
    BackendRegistry registry;
    Engine engine;
    SessionController controller(registry, engine);
    controller.loadExampleSession();
    controller.prepare({});
    controller.waitUntilIdle();
    REQUIRE(controller.session().tracks.size() == 1);
    CHECK(controller.status(controller.session().tracks[0].id).phase == TrackPhase::unavailable);
}

TEST_CASE("Prepare loads all current versions with the new settings before it returns") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    const auto revision = rig.controller->revision();
    rig.controller->prepare({44100.0, 128});
    CHECK(rig.controller->revision() == revision);
    CHECK_FALSE(rig.controller->isBusy());
    CHECK(rig.fake->loadCount() == 8);
    CHECK(rig.fake->liveInstruments() == 4);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(rig.status(i).phase == TrackPhase::ready);
        const auto load = rig.fake->lastLoad(rig.title(i));
        CHECK(load->settings.sampleRate == 44100.0);
        CHECK(load->settings.maxBlockSize == 128);
        CHECK(load->isAlive);
    }
    rig.import("New");
    CHECK(rig.fake->lastLoad("New")->settings.sampleRate == 44100.0);
}

TEST_CASE("Prepare does not wait for work in the queue and does not lose it") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    SECTION("a check that runs, and a check that waits") {
        rig.fake->checkGate.close();
        rig.controller->importPart(rig.id(0), Rig::json("Checked"));
        rig.controller->importPart(rig.id(1), Rig::json("Waits"));
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        rig.controller->prepare({96000.0, 64});
        CHECK(rig.title(0) == "Example 1");
        CHECK(rig.status(0).phase == TrackPhase::checking);
        CHECK(rig.fake->lastLoad("Example 1")->settings.sampleRate == 96000.0);
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.title(0) == "Checked");
        CHECK(rig.title(1) == "Waits");
        CHECK(rig.fake->lastLoad("Checked")->settings.sampleRate == 96000.0);
    }
    SECTION("a version that loads with the old settings") {
        // The worker is in a check, so the load is still in the queue.
        rig.fake->checkGate.close();
        rig.controller->importPart(rig.id(0), Rig::json("Checked"));
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        rig.controller->loadExample(rig.id(1), 4);
        rig.controller->prepare({96000.0, 64});
        CHECK(rig.title(1) == "Example 5");
        CHECK(rig.status(1).phase == TrackPhase::ready);
        const auto loads = rig.fake->loads();
        CHECK(std::count_if(loads.begin(), loads.end(),
                            [](const auto& load) { return load->title == "Example 5"; }) == 1);
        CHECK(rig.fake->lastLoad("Example 5")->settings.sampleRate == 96000.0);
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.title(0) == "Checked");
    }
    SECTION("a session that is not loaded yet") {
        Session next = rig.session();
        rig.fake->checkGate.close();
        rig.controller->importPart(rig.id(0), Rig::json("Checked"));
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        rig.controller->replaceSession(next);
        rig.controller->prepare({96000.0, 64});
        for (std::size_t i = 0; i < 4; ++i)
            CHECK(rig.status(i).phase == TrackPhase::ready);
        rig.fake->checkGate.open();
        rig.controller->waitUntilIdle();
        CHECK(rig.session() == next);
    }
}

TEST_CASE("A load for old settings that ends after prepare is dropped") {
    Rig rig;
    rig.import("One");
    rig.fake->loadGate.close();
    rig.controller->loadExample(rig.id(), 0);
    REQUIRE(rig.fake->loadGate.waitForArrivals(1));
    std::thread opener([&] {
        // The worker holds one load. Prepare adds two: the current version and the example.
        rig.fake->loadGate.waitForArrivals(3);
        rig.fake->loadGate.open();
    });
    rig.controller->prepare({44100.0, 512});
    opener.join();
    CHECK(rig.title() == "Example 1");
    CHECK(rig.track().versions.size() == 2);
    rig.controller->waitUntilIdle();
    CHECK(rig.track().versions.size() == 2);
    CHECK(rig.fake->liveInstruments() == 1);
    for (const auto& load : rig.fake->loads())
        CHECK((!load->isAlive || load->settings.sampleRate == 44100.0));
}

TEST_CASE("Prepare reports a load that fails, and starts it again only for a new sample rate") {
    Rig rig;
    rig.import("One");
    rig.controller->addTrack();
    rig.import("Two", 1);
    rig.fake->setLoadError("no memory");
    rig.controller->prepare({44100.0, 512});
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(contains(rig.status().message, "Version 1 did not load."));
    CHECK(rig.track().versions.size() == 1);

    // Each load of such a part can cost memory that stays in use. The same load gives the same error.
    rig.fake->setLoadError("");
    const int calls = rig.fake->loadCalls();
    rig.controller->prepare({44100.0, 64});
    CHECK(rig.fake->loadCalls() == calls);
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(contains(rig.status().message, "Version 1 did not load."));

    double rate = 44100.0;
    SECTION("a new sample rate") {
        rate = 96000.0;
        rig.controller->prepare({rate, 64});
        CHECK(rig.status(1).phase == TrackPhase::ready);
    }
    SECTION("the user selects the version") {
        rig.controller->selectVersion(rig.id(), 0);
        rig.controller->waitUntilIdle();
        CHECK(rig.status(1).phase == TrackPhase::unavailable); // each track is separate
    }
    SECTION("prepare comes while the version that the user selected waits for its load") {
        rig.fake->checkGate.close();
        rig.controller->importPart(rig.id(1), Rig::json("Blocker"));
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        rig.controller->selectVersion(rig.id(), 0);
        rig.controller->prepare({44100.0, 64});
        rig.fake->checkGate.open();
    }
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK(rig.status().message.empty());
    rig.controller->prepare({rate, 64}); // a version that loaded starts again each time
    CHECK(rig.status().phase == TrackPhase::ready);
}

TEST_CASE("A change between sample rates does not load a failed version again") {
    Rig rig;
    rig.import("One");
    const auto prepare = [&](double rate, const std::string& error) {
        rig.fake->setLoadError(error);
        const int before = rig.fake->loadCalls();
        rig.controller->prepare({rate, 512});
        return rig.fake->loadCalls() - before;
    };
    CHECK(prepare(48000.0, "no memory") == 1);
    CHECK(prepare(96000.0, "too slow") == 1);
    CHECK(prepare(44100.0, "") == 1);
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK(rig.sounds(0));
    for (int i = 0; i < 2; ++i) {
        CHECK(prepare(48000.0, "") == 0);
        CHECK(rig.status().phase == TrackPhase::unavailable);
        CHECK(contains(rig.status().message, "no memory"));
        CHECK_FALSE(rig.sounds(0));
        CHECK(prepare(96000.0, "") == 0);
        CHECK(contains(rig.status().message, "too slow"));
        CHECK(prepare(44100.0, "") == 1);
        CHECK(rig.status().phase == TrackPhase::ready);
        CHECK(rig.status().message.empty());
        CHECK(rig.sounds(0));
    }

    SECTION("the user selects the version") {
        CHECK(prepare(48000.0, "") == 0);
        rig.controller->selectVersion(rig.id(), 0);
        rig.controller->waitUntilIdle();
        CHECK(rig.status().phase == TrackPhase::ready);
        CHECK(prepare(96000.0, "") == 1);
    }
    SECTION("a different version") {
        rig.import("Two");
        CHECK(prepare(48000.0, "") == 1);
    }
    CHECK(rig.status().phase == TrackPhase::ready);
}

TEST_CASE("Playback after prepare is the same each time (H3)") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    const auto bounce = [&] {
        rig.engine.prepare(48000.0, 512);
        rig.controller->prepare({48000.0, 512});
        return rig.play(1, 48000, 1.0);
    };
    const auto first = bounce();
    rig.play(1, 2048, 0.0); // stops in the middle of a note, so the old instrument still has sound
    const auto second = bounce();
    CHECK(Rig::peak(first) > 0.001f);
    CHECK(first == second);
}

TEST_CASE("The controller stops while the worker is busy") {
    Rig rig;
    rig.import("One");
    SECTION("in a check") {
        rig.fake->checkGate.close();
        rig.controller->importPart(rig.id(), Rig::json("Two"));
        rig.controller->addTrack();
        rig.controller->loadExample(rig.id(1), 0);
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        rig.controller.reset(); // the gate stays closed
        CHECK(rig.fake->cancelledChecks() == 1);
        CHECK(rig.fake->loadCount() == 1);
    }
    SECTION("in a load") {
        rig.fake->loadGate.close();
        rig.controller->loadExample(rig.id(), 0);
        REQUIRE(rig.fake->loadGate.waitForArrivals(1));
        std::thread opener([&] { rig.fake->loadGate.open(); });
        rig.controller.reset();
        opener.join();
        CHECK(rig.fake->liveInstruments() == 1); // the one in the engine
    }
}

TEST_CASE("Edits during playback are safe for the audio thread") {
    Rig rig;
    rig.controller->loadExampleSession();
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        std::vector<float> left(256), right(256);
        Transport transport;
        transport.playing = true;
        while (!stop) {
            OutputBuffers outputs;
            outputs.main = {left.data(), right.data()};
            rig.engine.process(transport, outputs, 256);
            transport.beat += 256 * 2.0 / 48000.0;
        }
    });
    auto& c = *rig.controller;
    for (int i = 0; i < 60; ++i) {
        const auto index = static_cast<std::size_t>(i % 3);
        c.importPart(rig.id(index), Rig::json("Part " + std::to_string(i)));
        c.setKnobPosition(rig.id(index), 0, (i % 10) / 10.0, true);
        c.setScale({i % 12, ScaleType::minor});
        c.toggleStep(rig.id(index), i % 16);
        if (i % 7 == 0)
            c.removeTrack(rig.id(3));
        if (i % 7 == 3)
            c.undoRemove();
        if (i % 11 == 0)
            c.setBackend(i % 2 == 0 ? "other" : "fake");
        if (i % 5 == 0)
            c.selectVersion(rig.id(index), 0);
        if (i % 4 == 0)
            c.waitUntilIdle();
        c.update();
        if (rig.session().tracks.size() < 4)
            c.duplicateTrack(rig.id(0));
    }
    c.waitUntilIdle();
    stop = true;
    audio.join();
    CHECK(rig.session().tracks.size() >= 4);
    CHECK_FALSE(c.isBusy());
}
