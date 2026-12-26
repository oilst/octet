#include "FakeBackend.h"
#include "octet/core/SessionCodec.h"
#include "octet/core/SessionController.h"
#include <array>
#include <atomic>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>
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
    return seen.size() == 4 + kKnobCount; // volume, pan, mute and solo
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

TEST_CASE("The message of a failed change is correct after the track has its sound again") {
    Rig rig;
    rig.import("Good");
    SECTION("the version loads at a different sample rate") {
        rig.fake->setLoadError("no memory");
        rig.controller->prepare({96000.0, 512});
        rig.controller->importPart(rig.id(), "no JSON here");
        CHECK(contains(rig.status().message, "The track still has no sound."));
        rig.fake->setLoadError("");
        rig.controller->prepare({44100.0, 512});
    }
    SECTION("the host does a reset after a runtime error") {
        rig.fake->lastLoad("Good")->hasFailed = true;
        rig.controller->update();
        rig.controller->importPart(rig.id(), "no JSON here");
        CHECK(contains(rig.status().message, "The track still has no sound."));
        rig.fake->lastLoad("Good")->hasFailed = false;
        rig.controller->update();
    }
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK(rig.status().failed); // the paste did not work
    CHECK(contains(rig.status().message, "no JSON object"));
    CHECK(rig.status().message.ends_with("Version 1 continues."));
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
    rig.fake->setSilentKnobs({1});
    rig.import("Pad");
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().message == "Texture 2 (Knob B) does not change the sound.");
}

TEST_CASE("The user sees how many notes a pasted part lost (T6)") {
    Rig rig;
    Part part = FakeBackend::makePart("Long");
    part.notes.push_back({4.0, 0.25, 60, 0.8}); // after its only bar
    rig.controller->importPart(rig.id(), writePart(part, ""));
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.part().notes.size() == 5); // the text has the length, so the note after the end stays
    CHECK(rig.status().message.empty());

    auto json = nlohmann::json::parse(writePart(part, ""));
    json.erase("steps"); // from a GrooveLM without the track length
    rig.controller->importPart(rig.id(), json.dump());
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().message == "1 of the notes start after bar 1, which is the last bar of the part. "
                                  "The part does not have these notes.");

    // With its own length, the part keeps the notes up to bar 8.
    part.notes.push_back({33.0, 0.25, 60, 0.8});
    rig.controller->importPart(rig.id(), writePart(part, ""));
    rig.controller->waitUntilIdle();
    CHECK(rig.part().notes.size() == 5);
    CHECK(rig.status().message == "1 of the notes start after bar 8. GrooveLM cannot store later notes. "
                                  "The part does not have these notes.");
}

TEST_CASE("A pasted part without its own length gets the global length (T6)") {
    Rig rig;
    auto json = nlohmann::json::parse(Rig::json("Pad"));
    json.erase("bars");
    json.erase("steps");
    for (const int bars : {2, 3}) {
        CAPTURE(bars);
        rig.controller->setBars(bars);
        rig.controller->importPart(rig.id(), json.dump());
        rig.controller->waitUntilIdle();
        CHECK(rig.part().bars == bars);
        CHECK(rig.part().steps == bars * kStepsPerBar);
    }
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
    session.tracks[0].versions.push_back(
        {1, "", "fake", "", "", {}, FakeBackend::makePart("Heavy"), {}, {}, {}});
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
    rig.fake->setSilentKnobs({0});
    rig.import("Small", 2);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(rig.status(i).phase == TrackPhase::ready); // no part is rejected
        CHECK_FALSE(rig.status(i).failed);
        CHECK(contains(rig.status(i).message, "The tracks together need 65 percent of the processor time."));
        CHECK(contains(rig.status(i).message, "The most expensive track is \"Heavy\" with 35 percent."));
        CHECK(rig.sounds(static_cast<int>(i)));
    }
    CHECK(contains(rig.status(2).message, "Texture 1 (Knob A) does not change the sound. The tracks"));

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

TEST_CASE("Scale, length and muted steps keep the instrument (T4, T6, T8)") {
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

    rig.controller->setBars(3);
    CHECK(rig.session().bars == 3);
    rig.controller->setTempo(90.0);
    CHECK_FALSE(rig.controller->isBusy());
    CHECK(rig.fake->loadCount() == 1);
    CHECK(load->isAlive);
}

/// The version that the interface shows.
PatternTarget targetOf(const Rig& rig, std::size_t index = 0) {
    return {rig.id(index), rig.track(index).current()->number};
}

PatternAction adding(int step, int pitch) {
    return [=](PatternData& data, const Scale& scale) { return addNote(data, step, pitch, scale); };
}

PatternAction shifting(int step, double shift) {
    return [=](PatternData& data, const Scale&) { return setShift(data, step, shift); };
}

TEST_CASE("An edit changes the notes and the sound, but not the instrument or the version (F6)") {
    Rig rig;
    rig.import("Pad");
    const auto load = rig.fake->lastLoad("Pad");
    const auto versionChanges = rig.controller->versionChanges();
    const auto revision = rig.controller->revision();
    const TrackVersion before = *rig.track().current();
    CHECK(rig.controller->editPattern(targetOf(rig), 0, adding(1, 72)).changed);
    CHECK(rig.controller->revision() > revision);
    CHECK(rig.part().notes.size() == 5);
    rig.play(0, 24000);
    const auto& heard = load->instrument->heard();
    REQUIRE(heard.size() == 2);
    CHECK(heard[1].pitch == 72);
    CHECK(heard[1].sample == 6000);
    CHECK(rig.controller->editPattern(targetOf(rig), 0, shifting(1, 0.5)).changed);
    rig.play(0, 24000);
    CHECK(heard.back().sample - heard[heard.size() - 2].sample == 9000);

    CHECK_FALSE(rig.controller->isBusy());
    CHECK(rig.fake->loadCount() == 1);
    CHECK(load->isAlive);
    CHECK(rig.track().versions.size() == 1);
    CHECK(rig.controller->versionChanges() == versionChanges);

    // The notes from before the first change stay, also after more changes.
    REQUIRE(rig.track().current()->modelNotes);
    CHECK(*rig.track().current()->modelNotes ==
          NoteSet{before.part.notes, before.part.scale, before.part.bars, before.part.steps});
    CHECK(rig.controller->editPattern(targetOf(rig), 0, adding(2, 74)).changed);
    CHECK(rig.track().current()->modelNotes->notes == before.part.notes);
    const auto reset = [](PatternData& data, const Scale&) { return resetNotes(data); };
    CHECK(rig.controller->editPattern(targetOf(rig), 0, reset).changed);
    CHECK(rig.part().notes == before.part.notes);
    CHECK_FALSE(rig.track().current()->modelNotes);
    CHECK(rig.part().stepSettings.size() == 1);
}

TEST_CASE("A step value for a knob that the sound does not have is refused (F7)") {
    Rig rig;
    rig.controller->importPart(rig.id(), writePart(FakeBackend::makePart("Pad", kOldKnobCount), ""));
    rig.controller->waitUntilIdle();
    const Session before = rig.session();
    const auto edit = [&](int knob) {
        return rig.controller->editPattern(targetOf(rig), 0, [knob](PatternData& data, const Scale&) {
            setShift(data, 0, 0.25); // the complete edit is refused
            return setStepValue(data, 0, knob, 0.5);
        });
    };
    for (const int knob : {4, 8, 15}) {
        CAPTURE(knob);
        CHECK_FALSE(edit(knob).changed);
        CHECK(rig.session() == before);
        CHECK_FALSE(rig.controller->canUndo());
    }
    CHECK(edit(3).changed);
    CHECK(rig.part().stepSettings.size() == 1);
}

TEST_CASE("The stored notes have the scale and the length from before the first change (F6)") {
    Rig rig;
    rig.import("Pad"); // in C minor, with E flat in step 4
    const Part before = rig.part();
    const auto reset = [](PatternData& data, const Scale&) { return resetNotes(data); };
    const auto isBeforeAgain = [&] {
        REQUIRE(rig.controller->editPattern(targetOf(rig), 0, reset).changed);
        return rig.part() == before;
    };
    SECTION("a new note in a different scale") {
        rig.controller->setScale({2, ScaleType::major});
        REQUIRE(rig.controller->editPattern(targetOf(rig), 0, adding(1, 74)).changed);
        REQUIRE(rig.part().scale != before.scale);
        CHECK(isBeforeAgain());
    }
    SECTION("copied pages") {
        const auto copy = [](PatternData& data, const Scale&) { return setPages(data, 4, 4); };
        REQUIRE(rig.controller->editPattern(targetOf(rig), 0, copy).changed);
        REQUIRE(rig.part().notes.size() == 16);
        CHECK(isBeforeAgain());
    }
    SECTION("a new pitch that gives the same number in the new scale") {
        rig.controller->setScale({0, ScaleType::major});
        const auto change = [](PatternData& data, const Scale& scale) {
            // The four notes are the steps 1, 3, 5 and 7 of the scale, so 63 sounds as 64 and 70 as 71.
            Note third{1.0, 0.25, 64, 0.7};
            Note seventh{3.0, 0.25, 71, 0.5};
            const bool changed = changeNote(data, third, {1.0, 0.25, 63, 0.7}, scale).changed;
            return PatternResult{changed && changeNote(data, seventh, {3.0, 0.25, 70, 0.5}, scale).changed,
                                 {}};
        };
        REQUIRE(rig.controller->editPattern(targetOf(rig), 0, change).changed);
        REQUIRE(rig.part().notes == before.notes); // only the scale is different
        CHECK(isBeforeAgain());
    }
}

TEST_CASE("An edit without a change of a note does not store the notes of the model") {
    Rig rig;
    rig.import("Pad");
    rig.controller->toggleStep(rig.id(), 0);
    CHECK(rig.controller->editPattern(targetOf(rig), 0, shifting(0, 0.1)).changed);
    CHECK(rig.controller
              ->editPattern(targetOf(rig), 0,
                            [](PatternData& data, const Scale&) { return setSteps(data, 12, 4); })
              .changed);
    CHECK_FALSE(rig.track().current()->modelNotes);
}

TEST_CASE("A paste of a step is one change, and Reset notes takes back its notes (F6)") {
    Rig rig;
    rig.import("Pad");
    rig.controller->editPattern(targetOf(rig), 0, shifting(0, 0.25));
    auto& c = *rig.controller;
    const Session before = rig.session();
    const TrackVersion version = *rig.track().current();
    const auto copy = copyStep(patternOf(version), 0, version.part.knobs);
    REQUIRE(copy);
    const auto pasteOn = [&](int step) {
        return c.editPattern(targetOf(rig), 0, [&, step](PatternData& data, const Scale& scale) {
            return pasteStep(data, step, *copy, version.part.knobs, scale).edit;
        });
    };
    CHECK_FALSE(pasteOn(0).changed); // equal content makes no entry
    CHECK(rig.session() == before);
    CHECK(pasteOn(4).changed); // it has a note
    CHECK(rig.part().notes.size() == version.part.notes.size());
    CHECK(rig.part().stepSettings.size() == 2);
    REQUIRE(rig.track().current()->modelNotes);
    CHECK(rig.track().current()->modelNotes->notes == version.part.notes);
    const Session pasted = rig.session();
    CHECK(c.undo() == rig.id());
    CHECK(rig.session() == before);
    CHECK(c.redo() == rig.id());
    CHECK(rig.session() == pasted);
    c.editPattern(targetOf(rig), 0, [](PatternData& data, const Scale&) { return resetNotes(data); });
    CHECK(rig.part().notes == version.part.notes);
    CHECK(rig.part().stepSettings.size() == 2); // the settings stay
}

TEST_CASE("An edit that cannot be done changes nothing") {
    Rig rig;
    rig.import("One");
    rig.import("Two");
    const Session before = rig.session();
    const auto revision = rig.controller->revision();
    auto& c = *rig.controller;
    const auto mustNotRun = [](PatternData&, const Scale&) -> PatternResult {
        FAIL("The version is not the current one.");
        return {};
    };
    CHECK_FALSE(c.editPattern({rig.id(), 1}, 0, mustNotRun).changed);
    CHECK_FALSE(c.editPattern({999, 1}, 0, mustNotRun).changed);
    CHECK_FALSE(c.editPattern(targetOf(rig), 0, shifting(0, 0.0)).changed);
    // An action that fails can leave anything in its data.
    const PatternResult result = c.editPattern(targetOf(rig), 0, [](PatternData& data, const Scale&) {
        data.notes.clear();
        return PatternResult{false, "A problem."};
    });
    CHECK_FALSE(result.changed);
    CHECK(result.problem == "A problem.");
    CHECK_FALSE(c.editPattern(targetOf(rig), 0, [](PatternData&, const Scale&) {
                     return PatternResult{true, {}};
                 }).changed);
    CHECK(rig.session() == before);
    CHECK(c.revision() == revision);
    CHECK_FALSE(c.canUndo());
    CHECK_FALSE(c.canRedo());
    CHECK_FALSE(c.undo());
    CHECK_FALSE(c.redo());
}

/// The test moves the clock of the controller.
struct ClockRig : Rig {
    ClockRig() { controller = std::make_unique<SessionController>(registry, engine, FakeClock::now); }
    void wait(double seconds) {
        FakeClock::moveSeconds(seconds);
        controller->update();
    }
    void edit(int pitch) { REQUIRE(controller->editPattern(targetOf(*this), 0, adding(1, pitch)).changed); }
    bool wasMeasured(const std::string& title) const { return fake->lastLoad(title)->settings.measureLoad; }
};

TEST_CASE("The load of an edited version is measured 2 seconds after the last edit (F6)") {
    ClockRig rig;
    rig.import("Pad");
    const auto playing = rig.fake->lastLoad("Pad");
    CHECK_FALSE(rig.wasMeasured("Pad"));
    rig.wait(10.0); // without an edit, there is nothing to measure
    CHECK_FALSE(rig.controller->isBusy());

    rig.edit(72);
    rig.wait(1.9);
    rig.edit(73);
    rig.wait(1.9);
    CHECK_FALSE(rig.controller->isBusy());
    const auto versionChanges = rig.controller->versionChanges();
    const Session before = rig.session();
    rig.wait(0.2);
    CHECK(rig.controller->isBusy());
    CHECK_FALSE(rig.controller->hasPendingChange());
    CHECK(rig.status().phase == TrackPhase::ready);
    rig.controller->waitUntilIdle();
    CHECK(rig.fake->loadCount() == 2);
    CHECK(rig.wasMeasured("Pad"));
    CHECK(rig.fake->checks() == 1);

    // Only the number stays. The instrument plays on.
    CHECK(playing->isAlive);
    CHECK(rig.fake->liveInstruments() == 1);
    CHECK(rig.sounds(0));
    CHECK(rig.session() == before);
    CHECK(rig.controller->versionChanges() == versionChanges);
    CHECK(rig.status().message.empty());
    rig.wait(10.0);
    CHECK_FALSE(rig.controller->isBusy());

    rig.controller->undo(); // also an edit
    rig.wait(2.1);
    rig.controller->waitUntilIdle();
    CHECK(rig.fake->loadCount() == 3);
}

TEST_CASE("A track that needs too much time after an edit has a message and plays on (F6)") {
    ClockRig rig;
    rig.import("Pad");
    const auto playing = rig.fake->lastLoad("Pad");
    const auto measure = [&](double load, double peak) {
        rig.fake->setCpuLoad(load);
        rig.fake->setPeakLoad(peak);
        rig.controller->toggleStep(rig.id(), 1);
        rig.wait(2.1);
        rig.controller->waitUntilIdle();
        return rig.status();
    };
    const std::string message = " percent of the processor time. The audio can have breaks. "
                                "Use fewer notes or slower retrigs.";
    TrackStatus status = measure(1.2, 1.3);
    CHECK(status.message == "After your changes, the track needs 120" + message);
    CHECK(status.phase == TrackPhase::ready);
    CHECK_FALSE(status.failed);
    CHECK(rig.sounds(0));
    CHECK(playing->isAlive);
    CHECK(measure(0.2, 1.5).message == "After your changes, the track needs 150" + message);
    CHECK(measure(0.4, 1.5).message.empty()); // a slow computer, where the average is also high
    CHECK(contains(measure(0.7, 0.7).message, "The tracks together need 70 percent"));
    const auto revision = rig.controller->revision();
    CHECK(measure(0.1, 0.1).message.empty());
    CHECK(rig.controller->revision() > revision + 1); // for the edit and for the new status

    // The message is about one version.
    measure(1.2, 1.2);
    rig.fake->setCpuLoad(0.1);
    rig.import("Next");
    CHECK(rig.status().message.empty());

    // The user sees each change of the message, also if the average stays the same.
    measure(0.2, 0.2);
    const auto before = rig.controller->revision();
    CHECK(contains(measure(0.2, 1.5).message, "needs 150 percent"));
    CHECK(rig.controller->revision() > before + 1);
}

TEST_CASE("If the measurement after an edit does not work, the user sees it and the track plays on (F6)") {
    ClockRig rig;
    rig.import("Pad");
    const auto playing = rig.fake->lastLoad("Pad");
    rig.edit(72);
    rig.fake->setLoadError("no memory");
    rig.wait(2.1);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().message ==
          "After your changes, the track did not load in a test. Reason: no memory. "
          "It plays on, but it can be silent when you open the session again.");
    CHECK(playing->isAlive);
    CHECK(rig.sounds(0));
    // The known load is from before the edit, so it does not count.
    rig.fake->setLoadError({});
    rig.controller->prepare({48000.0, 512});
    CHECK(rig.wasMeasured("Pad"));
    CHECK(rig.status().message.empty());
}

TEST_CASE("An edited track plays on, also if a reload measures it before the measurement (F6)") {
    ClockRig rig;
    rig.import("One");
    rig.import("Pad");
    rig.edit(72);
    std::string percent = "110";
    SECTION("the average is too high") {
        rig.fake->setCpuLoad(1.1);
    }
    SECTION("only the peak is too high") {
        rig.fake->setCpuLoad(0.2);
        rig.fake->setPeakLoad(1.5);
        percent = "150";
    }
    const std::string message = "After your changes, the track needs " + percent + " percent";
    rig.controller->prepare({48000.0, 256}); // for example, the host has a new block size
    CHECK(rig.wasMeasured("Pad"));
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK_FALSE(rig.status().failed);
    CHECK(contains(rig.status().message, message));
    CHECK(rig.sounds(0));

    // The same if the user selects a different version and comes back.
    rig.edit(73);
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK_FALSE(contains(rig.status().message, "After your changes"));
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "Pad");
    CHECK(rig.status().phase == TrackPhase::ready);
    CHECK(contains(rig.status().message, message));
    // And for a duplicate, which has the same edits.
    rig.edit(74);
    rig.controller->duplicateTrack(rig.id());
    rig.controller->waitUntilIdle();
    CHECK(rig.status(1).phase == TrackPhase::ready);
    CHECK(contains(rig.status(1).message, message));
    rig.controller->removeTrack(rig.id(1));

    // The message goes away when a reload measures a good load.
    rig.edit(75);
    rig.fake->setCpuLoad(0.1);
    rig.fake->setPeakLoad(0.1);
    const auto revision = rig.controller->revision();
    rig.controller->prepare({48000.0, 512});
    CHECK(rig.status().message.empty());
    CHECK(rig.controller->revision() > revision);
}

TEST_CASE("An edit does not start a track that did not play (F6, Q9)") {
    ClockRig rig;
    rig.import("Pad");
    rig.fake->setCpuLoad(1.1);
    SECTION("the session has a part that is too slow") {
        rig.controller->replaceSession(Session(rig.session()));
        rig.controller->waitUntilIdle();
    }
    SECTION("the new sample rate needs too much time") {
        rig.controller->prepare({96000.0, 512});
    }
    REQUIRE(rig.status().phase == TrackPhase::unavailable);
    rig.edit(72);
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().phase == TrackPhase::unavailable);
    CHECK(contains(rig.status().message, "did not load. Reason: The part needs 110 percent"));
}

TEST_CASE("An older failure does not hide the message about the load after an edit (F6)") {
    ClockRig rig;
    rig.import("Pad");
    rig.controller->importPart(rig.id(), "no part");
    REQUIRE(rig.status().failed);
    rig.edit(72);
    rig.wait(2.1);
    rig.controller->waitUntilIdle();
    CHECK(rig.status().failed); // a good load says nothing about the failure
    for (int i = 0; i < 2; ++i) { // the second time, the message about the load is the same
        rig.fake->setCpuLoad(1.2);
        rig.controller->importPart(rig.id(), "no part");
        REQUIRE(rig.status().failed);
        rig.edit(73 + i);
        const auto revision = rig.controller->revision();
        rig.wait(2.1);
        rig.controller->waitUntilIdle();
        CHECK_FALSE(rig.status().failed);
        CHECK(rig.status().message.starts_with("After your changes, the track needs 120 percent"));
        CHECK(rig.controller->revision() > revision);
    }
}

TEST_CASE("After an edit, the next load measures again (F6)") {
    ClockRig rig;
    rig.import("One");
    rig.import("Two");
    rig.controller->prepare({48000.0, 64});
    CHECK_FALSE(rig.wasMeasured("Two"));
    rig.edit(72);
    rig.controller->prepare({48000.0, 512});
    CHECK(rig.wasMeasured("Two"));
    rig.wait(2.1); // this load was the measurement
    CHECK_FALSE(rig.controller->isBusy());
    rig.controller->prepare({48000.0, 64});
    CHECK_FALSE(rig.wasMeasured("Two"));

    rig.edit(73);
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    rig.wait(2.1); // the other version has no edit
    CHECK_FALSE(rig.controller->isBusy());
    CHECK_FALSE(rig.wasMeasured("One"));
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->waitUntilIdle();
    CHECK(rig.wasMeasured("Two"));

    rig.edit(74);
    rig.wait(2.1);
    rig.controller->waitUntilIdle();
    rig.controller->prepare({48000.0, 512});
    CHECK_FALSE(rig.wasMeasured("Two"));
    rig.edit(75);
    rig.controller->duplicateTrack(rig.id());
    rig.controller->waitUntilIdle();
    CHECK(rig.wasMeasured("Two"));
}

TEST_CASE("A new edit cancels the measurement (F6)") {
    ClockRig rig;
    rig.import("Pad");
    rig.fake->setCpuLoad(1.2);
    rig.fake->loadGate.close();
    rig.edit(72);
    rig.wait(2.1);
    REQUIRE(rig.fake->loadGate.waitForArrivals(1));
    SECTION("an edit") {
        rig.edit(73);
    }
    SECTION("a removal of the track") {
        rig.controller->removeTrack(rig.id());
        rig.controller->addTrack();
    }
    SECTION("a different session") {
        rig.controller->newSession();
    }
    SECTION("a different backend") {
        rig.controller->setBackend("other");
    }
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.status().message.find("After your changes") == std::string::npos);
    CHECK(rig.fake->liveInstruments() <= 1);
    const bool wasEdited = rig.track().current() != nullptr && rig.session().backendId == "fake";
    rig.wait(2.1);
    rig.controller->waitUntilIdle();
    CHECK(contains(rig.status().message, "After your changes") == wasEdited);
}

TEST_CASE("The measurement after an edit waits for the other work of the track (F6)") {
    ClockRig rig;
    rig.import("Pad");
    const auto playing = rig.fake->lastLoad("Pad");
    SECTION("a new part") {
        rig.fake->checkGate.close();
        rig.controller->importPart(rig.id(), Rig::json("New"));
        rig.edit(72);
        rig.wait(2.1);
        rig.controller->cancelWork(rig.id());
        rig.fake->checkGate.open();
        CHECK(rig.fake->loadCount() == 1);
    }
    SECTION("a runtime error") {
        rig.edit(72);
        playing->hasFailed = true;
        rig.wait(0.1);
        rig.wait(2.1);
        rig.controller->waitUntilIdle();
        CHECK(rig.fake->loadCount() == 1);
        playing->hasFailed = false; // after a reset of the host
    }
    rig.wait(0.1);
    rig.controller->waitUntilIdle();
    CHECK(rig.fake->loadCount() == 2);
    CHECK(rig.fake->lastLoad("Pad") != playing);
    CHECK(rig.wasMeasured("Pad"));
}

TEST_CASE("An edit during a load is measured after the load (F6)") {
    ClockRig rig;
    rig.import("Pad");
    rig.fake->loadGate.close();
    rig.controller->replaceSession(Session(rig.session()));
    REQUIRE(rig.fake->loadGate.waitForArrivals(1));
    rig.edit(72);
    rig.wait(2.1);
    CHECK(rig.fake->loadCalls() == 2);
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle(); // the load of the session, and then the measurement
    CHECK(rig.fake->loadCount() == 3);
    rig.controller->prepare({48000.0, 512});
    CHECK_FALSE(rig.wasMeasured("Pad"));
    // Without the measurement, the load from before the edit does not count.
    rig.fake->loadGate.close();
    rig.controller->replaceSession(Session(rig.session()));
    REQUIRE(rig.fake->loadGate.waitForArrivals(1));
    rig.edit(73);
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    rig.controller->prepare({48000.0, 512});
    CHECK(rig.wasMeasured("Pad"));
}

TEST_CASE("Each track has its own probabilities, also a duplicate (F6)") {
    Rig rig;
    rig.import("Pad");
    const auto half = [](PatternData& data, const Scale&) { return setCondition(data, 0, StepCondition{}); };
    REQUIRE(rig.controller->editPattern(targetOf(rig), 0, half).changed);
    rig.controller->duplicateTrack(rig.id());
    rig.controller->waitUntilIdle();
    std::array<std::vector<int>, 2> cycles;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto load = rig.fake->loads()[i];
        for (int cycle = 0; cycle < 16; ++cycle) {
            const auto count = load->instrument->heard().size();
            rig.play(rig.track(i).slot, 6000, cycle * 4.0);
            const bool plays = load->instrument->heard().size() > count;
            CHECK(plays == isTrue(StepCondition{}, rig.id(i), 0, cycle));
            if (plays)
                cycles[i].push_back(cycle);
        }
    }
    CHECK_FALSE(cycles[0].empty());
    CHECK(cycles[0] != cycles[1]);
}

TEST_CASE("Undo and redo of each edit give exactly the same version") {
    Rig rig;
    rig.import("Pad");
    rig.controller->setScale({2, ScaleType::major}); // an edit of a pitch also changes the scale of the part
    const std::vector<PatternAction> actions{
        adding(1, 72),
        [](PatternData& d, const Scale& s) {
            Note note = d.notes[1]; // the new one: its pitch is already in the scale of the session
            return changeNote(d, note, {0.0, 0.5, 74, 0.3}, s);
        },
        [](PatternData& d, const Scale& s) { return removeNote(d, d.notes[1], s); },
        [](PatternData& d, const Scale&) { return removeNotes(d, 4); },
        [](PatternData& d, const Scale&) { return setStepMuted(d, 3, true); },
        [](PatternData& d, const Scale&) { return exchangeSteps(d, 0, 3); },
        shifting(0, -0.25),
        [](PatternData& d, const Scale&) { return setRetrig(d, 8, Retrig{}); },
        [](PatternData& d, const Scale&) { return setCondition(d, 8, StepCondition{}); },
        [](PatternData& d, const Scale&) { return setStepValue(d, 8, 1, 0.25); },
        [](PatternData& d, const Scale&) { return clearStepValues(d, 8); },
        [](PatternData& d, const Scale&) { return setSteps(d, 12, 4); },
        [](PatternData& d, const Scale&) { return setPages(d, 2, 4); },
        [](PatternData& d, const Scale&) { return resetNotes(d); }};
    std::vector<Session> states{rig.session()};
    for (const PatternAction& action : actions) {
        CAPTURE(states.size());
        REQUIRE(rig.controller->editPattern(targetOf(rig), 0, action).changed);
        states.push_back(rig.session());
    }
    for (std::size_t i = states.size() - 1; i > 0; --i) {
        CAPTURE(i);
        CHECK(rig.controller->undo() == rig.id());
        CHECK(rig.session() == states[i - 1]);
    }
    CHECK_FALSE(rig.controller->canUndo());
    for (std::size_t i = 1; i < states.size(); ++i) {
        CAPTURE(i);
        CHECK(rig.controller->redo() == rig.id());
        CHECK(rig.session() == states[i]);
    }
    CHECK_FALSE(rig.controller->canRedo());
    CHECK(rig.fake->loadCount() == 1);
}

TEST_CASE("Undo changes the sound at once") {
    Rig rig;
    rig.import("Pad");
    const auto& heard = rig.fake->lastLoad("Pad")->instrument->heard();
    rig.controller->toggleStep(rig.id(), 0);
    rig.play(0, 24000);
    CHECK(heard.empty());
    rig.controller->undo();
    rig.play(0, 24000);
    CHECK(heard.size() == 1);
    rig.controller->redo();
    rig.play(0, 24000);
    CHECK(heard.size() == 1);
}

TEST_CASE("One gesture is one change for undo") {
    Rig rig;
    rig.import("Pad");
    auto& c = *rig.controller;
    const Session before = rig.session();
    for (const double shift : {0.1, 0.2, 0.3})
        c.editPattern(targetOf(rig), 7, shifting(0, shift));
    const Session dragged = rig.session();
    c.editPattern(targetOf(rig), 8, shifting(0, 0.4));
    const Session second = rig.session();
    c.editPattern(targetOf(rig), 0, shifting(0, 0.45));
    c.editPattern(targetOf(rig), 0, shifting(0, 0.5));
    c.undo();
    c.undo();
    CHECK(rig.session() == second);
    c.undo();
    CHECK(rig.session() == dragged);
    c.undo();
    CHECK(rig.session() == before);
    CHECK_FALSE(c.canUndo());
    c.redo();
    CHECK(rig.session() == dragged);

    // The number of a gesture counts only for one version of one track.
    c.addTrack();
    rig.import("Other", 1);
    rig.import("Next");
    const Session versions = rig.session();
    c.editPattern(targetOf(rig, 1), 5, shifting(0, 0.1));
    const Session other = rig.session();
    c.editPattern(targetOf(rig), 5, shifting(0, 0.1));
    CHECK(c.undo() == rig.id());
    CHECK(rig.session() == other);
    CHECK(c.undo() == rig.id(1));
    CHECK(rig.session() == versions);
    c.editPattern(targetOf(rig), 6, shifting(0, 0.1));
    c.selectVersion(rig.id(), 0);
    c.waitUntilIdle();
    const Session first = rig.session();
    c.editPattern(targetOf(rig), 6, shifting(0, 0.35));
    CHECK(c.undo() == rig.id());
    CHECK(rig.session() == first);
}

TEST_CASE("A drag that comes back to its start is no change for undo") {
    Rig rig;
    rig.import("Pad");
    auto& c = *rig.controller;
    c.toggleStep(rig.id(), 0);
    const Session before = rig.session();
    Note note = rig.part().notes.at(0);
    const double start = note.velocity;
    const auto drag = [&](double velocity) {
        c.editPattern(targetOf(rig), 7, [&](PatternData& data, const Scale& scale) {
            Note wanted = note;
            wanted.velocity = velocity;
            return changeNote(data, note, wanted, scale);
        });
    };
    drag(0.31);
    REQUIRE_FALSE(rig.session() == before);
    drag(start);
    CHECK(rig.session() == before); // also "Reset notes" has nothing to bring back
    SECTION("and undo takes back the change before it") {
        CHECK(c.undo() == rig.id());
        CHECK(rig.part().mutedSteps.empty());
        CHECK_FALSE(c.canUndo());
    }
    SECTION("and the rest of the drag is one change") {
        drag(0.32);
        drag(0.33);
        CHECK(c.undo() == rig.id());
        CHECK(rig.session() == before);
    }
}

TEST_CASE("Each session has its own number, also with the same tracks") {
    Rig rig;
    auto& c = *rig.controller;
    const auto first = c.sessionNumber();
    c.setBars(2);
    c.addTrack();
    c.undo();
    CHECK(c.sessionNumber() == first);
    c.replaceSession(rig.session());
    CHECK(c.sessionNumber() == first + 1);
    c.newSession();
    CHECK(c.sessionNumber() == first + 2);
}

TEST_CASE("A drag that continues after an undo is a new change") {
    Rig rig;
    rig.import("Pad");
    auto& c = *rig.controller;
    c.editPattern(targetOf(rig), 7, shifting(0, 0.1));
    const Session dragged = rig.session();
    c.editPattern(targetOf(rig), 0, shifting(0, 0.2));
    c.undo();
    for (const double shift : {0.15, 0.17}) {
        c.editPattern(targetOf(rig), 9, shifting(0, shift));
        CHECK_FALSE(c.canRedo());
        c.undo();
        CHECK(rig.session() == dragged);
    }
}

TEST_CASE("Undo goes across the tracks and returns the track that changed") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    auto& c = *rig.controller;
    CHECK_FALSE(c.canUndo());
    const Session before = rig.session();
    c.toggleStep(rig.id(0), 0);
    c.setBars(2);
    c.toggleStep(rig.id(2), 4);
    const Session after = rig.session();
    CHECK(c.undo() == rig.id(2));
    CHECK_FALSE(c.undo()); // the global length has no track
    CHECK(rig.session().bars == 4);
    CHECK(c.undo() == rig.id(0));
    CHECK(rig.session() == before);
    c.redo();
    c.redo();
    CHECK(rig.session().bars == 2);
    c.redo();
    CHECK(rig.session() == after);

    c.undo();
    REQUIRE(c.canRedo());
    c.setBars(3); // a new change
    CHECK_FALSE(c.canRedo());
    c.undo();
    CHECK(rig.session().bars == 2);
}

TEST_CASE("Undo brings the 8 bars of an old session back") { // T6
    Rig rig;
    Session session = rig.session();
    session.bars = kLegacyBars;
    rig.controller->replaceSession(session);
    rig.controller->setBars(4);
    rig.controller->undo();
    CHECK(rig.session().bars == 8);
    rig.controller->redo();
    CHECK(rig.session().bars == 4);
}

TEST_CASE("An edit of a different version waits in the history until the user selects this version") {
    Rig rig;
    auto& c = *rig.controller;
    rig.import("One");
    c.setBars(3);
    c.toggleStep(rig.id(), 0);
    c.toggleStep(rig.id(), 4);
    rig.import("Two");
    c.toggleStep(rig.id(), 8);
    c.undo();
    CHECK(rig.part().mutedSteps.empty());
    CHECK(c.canUndo());
    c.undo(); // the edits of version 1 are not usable
    CHECK(rig.session().bars == 4);
    CHECK_FALSE(c.canUndo());
    CHECK(rig.track().versions[0].part.mutedSteps == std::vector<int>{0, 4});

    c.selectVersion(rig.id(), 0);
    c.waitUntilIdle();
    c.undo();
    CHECK(rig.part().mutedSteps == std::vector<int>{0});
    c.undo();
    CHECK(rig.part().mutedSteps.empty());
    CHECK_FALSE(c.canUndo());
    c.redo();
    CHECK(rig.part().mutedSteps == std::vector<int>{0});
}

TEST_CASE("The history has the removal of a track in its order (T2)") {
    Rig rig;
    rig.controller->loadExampleSession();
    rig.controller->waitUntilIdle();
    auto& c = *rig.controller;
    const auto id = rig.id(1);
    const Session before = rig.session();
    c.toggleStep(id, 0);
    const Session edited = rig.session();
    c.removeTrack(id);
    const Session removed = rig.session();
    c.toggleStep(rig.id(0), 4);

    SECTION("undo and redo") {
        c.undo();
        CHECK(rig.session() == removed);
        CHECK(c.undo() == id);
        CHECK(rig.session() == edited);
        CHECK(c.undo() == id);
        CHECK(rig.session() == before);
        CHECK(c.redo() == id);
        CHECK(rig.session() == edited);
        CHECK_FALSE(c.redo()); // the track is not in the session any more
        CHECK(rig.session() == removed);
        CHECK(c.canUndoRemove());
        c.redo();
        CHECK(rig.part(0).mutedSteps == std::vector<int>{4});
        c.undo();
        CHECK(c.undo() == id);
        CHECK(rig.session() == edited);
        c.waitUntilIdle();
        CHECK(rig.status(1).phase == TrackPhase::ready);
    }
    SECTION("the button takes the track back before the newer changes") {
        c.undoRemove();
        CHECK_FALSE(c.canUndoRemove());
        CHECK(rig.session().find(id) != nullptr);
        CHECK(rig.part(0).mutedSteps == std::vector<int>{4});
        CHECK(c.undo() == rig.id(0));
        CHECK(c.undo() == id); // the edit from before the removal
        CHECK(rig.session() == before);
        CHECK_FALSE(c.canUndo());
    }
    SECTION("the edits of a removed track are not usable, and a removal needs a free slot") {
        while (c.addTrack()) {
        }
        c.undo();
        CHECK_FALSE(c.canUndo());
        c.removeTrack(rig.session().tracks.back().id);
        CHECK(c.canUndo());
    }
}

TEST_CASE("The history has 100 changes") {
    Rig rig;
    rig.import("Pad");
    auto& c = *rig.controller;
    for (int i = 0; i < 120; ++i)
        c.toggleStep(rig.id(), i % 16);
    int count = 0;
    for (; c.canUndo(); ++count)
        c.undo();
    CHECK(count == 100);
    CHECK(rig.part().mutedSteps == std::vector<int>{4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
}

TEST_CASE("The last 16 removed tracks can come back (T2)") {
    Rig rig;
    auto& c = *rig.controller;
    std::vector<std::uint64_t> ids;
    for (int i = 0; i < 20; ++i) {
        ids.push_back(*c.addTrack());
        c.removeTrack(ids.back());
    }
    c.removeTrack(rig.id());
    for (int i = 0; i < 16; ++i)
        c.undoRemove();
    CHECK(rig.session().tracks.size() == 16);
    for (std::size_t i = 5; i < ids.size(); ++i)
        CHECK(rig.session().find(ids[i]) != nullptr);
}

TEST_CASE("A different session clears the history") {
    Rig rig;
    rig.import("Pad");
    auto& c = *rig.controller;
    c.toggleStep(rig.id(), 0);
    c.toggleStep(rig.id(), 1);
    c.undo();
    REQUIRE(c.canUndo());
    REQUIRE(c.canRedo());
    SECTION("a new one") {
        c.newSession();
    }
    SECTION("a state from the host with the same tracks") {
        c.replaceSession(rig.session());
    }
    SECTION("the examples") {
        c.loadExampleSession();
    }
    CHECK_FALSE(c.canUndo());
    CHECK_FALSE(c.canRedo());
}

TEST_CASE("Edits of a version for a different backend work and stay silent") {
    Rig rig;
    Session session = rig.session();
    TrackVersion version;
    version.part = FakeBackend::makePart("Old");
    version.backendId = "gone";
    session.tracks[0].versions = {version};
    session.tracks[0].currentVersion = 0;
    rig.controller->replaceSession(session);
    rig.controller->waitUntilIdle();
    CHECK(rig.controller->editPattern(targetOf(rig), 0, adding(1, 72)).changed);
    CHECK(rig.part().notes.size() == 5);
    CHECK_FALSE(rig.sounds(0));
    CHECK(rig.controller->undo() == rig.id());
    CHECK(rig.session() == session);
}

TEST_CASE("Values outside their limits do not get into the session") {
    Rig rig;
    rig.controller->importPart(rig.id(), writePart(FakeBackend::makePart("Pad", kOldKnobCount), ""));
    rig.controller->waitUntilIdle();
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
    rig.controller->setKnobPosition(rig.id(), 15, 0.1, true); // the host has 16 knobs for each track (F7)
    rig.controller->resetKnob(rig.id(), 4);
    rig.controller->resetKnob(rig.id(), 15);
    rig.controller->setKnobLocked(rig.id(), -1, true);
    rig.controller->setKnobLocked(rig.id(), 4, true);
    rig.controller->setKnobLocked(rig.id(), 15, true);
    rig.controller->setBars(8); // only an old session has them
    rig.controller->setBars(0);
    rig.controller->setBars(5);
    rig.controller->toggleStep(rig.id(), -1);
    rig.controller->toggleStep(rig.id(), 16);
    rig.controller->selectVersion(rig.id(), 1);
    rig.controller->selectVersion(rig.id(), -1);
    rig.controller->loadExample(rig.id(), 99);
    rig.controller->loadExample(rig.id(), -1);
    CHECK(rig.session() == before);
    CHECK(rig.controller->revision() == revision);
}

TEST_CASE("An old session keeps its 8 bars until the user selects a different length") {
    Rig rig;
    Session session = rig.session();
    session.bars = kLegacyBars;
    rig.controller->replaceSession(session);
    CHECK(rig.session().bars == 8);
    rig.import("Pad"); // the text has its own length
    CHECK(rig.part().bars == 1);
    auto json = nlohmann::json::parse(Rig::json("Lead"));
    json.erase("bars");
    json.erase("steps");
    rig.controller->importPart(rig.id(), json.dump());
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Lead");
    CHECK(rig.part().bars == 4); // a new part has 4 bars at most
    CHECK(rig.part().steps == 64);
    rig.controller->setBars(4);
    CHECK(rig.session().bars == 4);
    rig.controller->setBars(8);
    CHECK(rig.session().bars == 4);
}

TEST_CASE("A track repeats its own length (T6)") {
    Rig rig;
    Part part = FakeBackend::makePart("Twelve"); // a note on each beat
    part.steps = 12;
    rig.controller->importPart(rig.id(), writePart(part, ""));
    rig.controller->waitUntilIdle();
    rig.play(0, 6 * 24000);
    std::vector<int> pitches;
    for (const auto& note : rig.fake->lastLoad("Twelve")->instrument->heard())
        pitches.push_back(note.pitch);
    CHECK(pitches == std::vector<int>{60, 63, 67, 60, 63, 67});
}

TEST_CASE("A new lock removes the step values of the knob that it replaces (K4)") {
    Rig rig;
    rig.import("Old");
    Part part = FakeBackend::makePart("New");
    part.knobs[0].label = "Other";
    StepSettings settings;
    settings.values = {0.25, 0.75, std::nullopt, std::nullopt};
    part.stepSettings = {settings};
    rig.fake->checkGate.close();
    rig.controller->importPart(rig.id(), writePart(part, ""));
    REQUIRE(rig.fake->checkGate.waitForArrivals(1));
    rig.controller->setKnobLocked(rig.id(), 0, true);
    rig.controller->setKnobLocked(rig.id(), 1, true);
    rig.fake->checkGate.open();
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "New");
    CHECK(rig.part().knobs[0].label == "Knob A");
    REQUIRE(rig.part().stepSettings.size() == 1);
    CHECK_FALSE(rig.part().stepSettings[0].values[0]);
    CHECK(rig.part().stepSettings[0].values[1] == 0.75); // the knob has the same meaning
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
    c.setMatchHarmony(none, false);
    c.setAdapt(none, true);
    c.setKeepComposition(none, true);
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
    twice([&] { c.setMatchHarmony(id, false); });
    twice([&] { c.setAdapt(id, false); });
    twice([&] { c.setKeepComposition(id, true); });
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

TEST_CASE("A track is audible in the session only if the engine gives its sound (F2, T7)") {
    Rig rig;
    rig.import("One");
    rig.controller->addTrack();
    rig.import("Two", 1);
    rig.controller->addTrack(); // empty: its solo also silences the others
    for (int bits = 0; bits < 128; ++bits) {
        CAPTURE(bits);
        const auto isOn = [&](int bit) { return (bits >> bit & 1) != 0; };
        for (std::size_t i = 0; i < 2; ++i) {
            const int first = static_cast<int>(i) * 3;
            rig.controller->setMute(rig.id(i), isOn(first));
            rig.controller->setSolo(rig.id(i), isOn(first + 1));
            rig.controller->setVolume(rig.id(i), isOn(first + 2) ? 0.0 : 0.8);
        }
        rig.controller->setSolo(rig.id(2), isOn(6));
        rig.finishTails(); // also the ramps of the mixer
        for (std::size_t i = 0; i < 2; ++i) {
            const Track& track = rig.track(i);
            CHECK(rig.sounds(track.slot) == isAudible(rig.session(), track));
        }
    }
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

TEST_CASE("A version that did not load has the last state of a locked knob (K4, G7)") {
    Rig rig;
    rig.import("One");
    rig.controller->setKnobPosition(rig.id(), 2, 0.2, true);
    rig.fake->loadGate.close();
    rig.controller->importPart(rig.id(), Rig::json("Two"));
    while (rig.status().phase == TrackPhase::checking)
        rig.controller->update();
    SECTION("the user moves it during the load") {
        rig.controller->setKnobPosition(rig.id(), 2, 0.9, true);
    }
    SECTION("the user unlocks it during the load") {
        rig.controller->setKnobLocked(rig.id(), 2, false);
    }
    rig.fake->setLoadError("no memory");
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    REQUIRE(rig.track().versions.size() == 2);
    CHECK(rig.title() == "One");
    CHECK(rig.track().versions[1].part.knobs[2] == rig.part().knobs[2]);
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
    REQUIRE(rig.changes.size() == kKnobCount);
    CHECK(lastValue(rig.changes, 0, Param::knob1) == Catch::Approx(0.2f));
    for (const Param param : {Param::knob5, Param::knob9, Param::knob16}) // this sound has only 4 knobs (F7)
        CHECK(lastValue(rig.changes, 0, param) == 0.5f);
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
    rig.controller->setMatchHarmony(rig.id(), false);
    rig.controller->setKnobPosition(rig.id(), 3, 0.1, true);
    rig.changes.clear();
    const auto id = rig.controller->duplicateTrack(rig.id());
    REQUIRE(id);
    REQUIRE(rig.session().tracks.size() == 3);
    CHECK(rig.id(1) == *id);
    CHECK(rig.track(1).slot == 2);
    CHECK_FALSE(rig.track(1).matchHarmony);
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
    rig.controller->setMatchHarmony(rig.id(1), false);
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

TEST_CASE("A session opens with a version for its backend, also after a failed load (S3)") {
    Rig rig;
    rig.import("One");
    rig.controller->setBackend("other");
    rig.other->setLoadError("no memory");
    rig.import("Two");
    REQUIRE(rig.track().versions.size() == 2);
    REQUIRE(rig.title() == "One");
    rig.other->setLoadError("");
    rig.controller->replaceSession(Session(rig.session()));
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Two");
    CHECK(rig.status().phase == TrackPhase::ready);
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

// --- F3: presets ---

namespace {

/// The stored version differs from FakeBackend::makePart() in each part of its sound and its composition.
TrackVersion makeStored(const std::string& prompt = "stored prompt") {
    TrackVersion version;
    version.backendId = "fake";
    version.provider = "a provider";
    version.model = "a model";
    version.prompt = prompt;
    version.part = FakeBackend::makePart("Stored");
    version.part.code[0].text = "stored voice";
    version.part.notes = {{0.0, 0.5, 40, 0.9}, {2.5, 0.5, 43, 0.7}};
    version.part.steps = 12;
    version.part.mutedSteps = {10};
    version.part.knobs[1] = {"Cutoff", 20.0, 2000.0, 200.0, 300.0, "Hz", true};
    StepSettings settings;
    settings.step = 0;
    settings.shift = 0.25;
    settings.values[1] = 500.0;
    version.part.stepSettings = {settings};
    return version;
}

/// The preset as it comes from its file.
Preset presetOf(PresetContent content, const TrackVersion& version = makeStored()) {
    return *parsePreset(writePreset(makePreset(version, content))).preset;
}

void loadPreset(Rig& rig, const Preset& preset) {
    rig.controller->loadPreset(rig.id(), preset);
    rig.controller->waitUntilIdle();
}

void waitForLoading(Rig& rig) {
    while (rig.status().phase == TrackPhase::checking)
        rig.controller->update();
    REQUIRE(rig.status().phase == TrackPhase::loading);
}

constexpr std::array kAllContents{PresetContent::patchAndComposition, PresetContent::patch,
                                  PresetContent::composition};

} // namespace

TEST_CASE("Each kind of preset makes a new version, and the old one plays until then (F3)") {
    const PresetContent content = GENERATE(from_range(kAllContents));
    Rig rig;
    rig.import("Old");
    const TrackVersion old = *rig.track().current();
    const int checks = rig.fake->checks();
    const auto versionChanges = rig.controller->versionChanges();
    rig.fake->checkGate.close();
    rig.fake->loadGate.close();
    const Preset preset = presetOf(content);
    rig.controller->loadPreset(rig.id(), preset);
    CHECK(rig.status().phase == TrackPhase::checking);
    CHECK(rig.controller->hasPendingChange());
    CHECK(rig.sounds(0));
    rig.fake->checkGate.open();
    waitForLoading(rig);
    CHECK(rig.track().versions == std::vector{old});
    CHECK(rig.controller->versionChanges() == versionChanges);
    CHECK(rig.sounds(0));
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();

    REQUIRE(rig.track().versions.size() == 2);
    CHECK(rig.track().versions[0] == old);
    CHECK(rig.fake->checks() == checks + 1);
    CHECK(rig.controller->versionChanges() == versionChanges + 1);
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().message.empty());
    TrackVersion expected = joinPreset(preset, &old, rig.session().scale).version;
    expected.number = 2;
    expected.part.gain = 0.75; // from the check (G8)
    CHECK(*rig.track().current() == expected);
    CHECK(rig.track().current()->origin == VersionOrigin::preset);
    const std::string title = content == PresetContent::composition ? "Old" : "Stored";
    CHECK(rig.title() == title);
    rig.play(0);
    const auto heard = rig.fake->lastLoad(title)->instrument->heard();
    REQUIRE_FALSE(heard.empty());
    CHECK(heard[0].pitch == (content == PresetContent::patch ? 60 : 40));
}

TEST_CASE("A preset that does not pass the check, or that is cancelled, changes nothing (F3, G7, G10)") {
    const PresetContent content = GENERATE(from_range(kAllContents));
    Rig rig;
    rig.import("Good");
    const Session before = rig.session();
    SECTION("the check fails") {
        rig.fake->setCheckError("the instrument is silent");
        loadPreset(rig, presetOf(content));
        CHECK(rig.status().failed);
        CHECK(rig.status().message == "The new part did not pass the check. Reason: the instrument is "
                                      "silent. Version 1 continues.");
    }
    SECTION("cancel during the check") {
        rig.fake->checkGate.close();
        rig.controller->loadPreset(rig.id(), presetOf(content));
        REQUIRE(rig.fake->checkGate.waitForArrivals(1));
        rig.controller->cancelWork(rig.id());
        rig.fake->checkGate.open();
    }
    SECTION("cancel during the load") {
        rig.fake->loadGate.close();
        rig.controller->loadPreset(rig.id(), presetOf(content));
        waitForLoading(rig);
        rig.controller->cancelWork(rig.id());
        rig.fake->loadGate.open();
    }
    rig.controller->waitUntilIdle();
    CHECK(rig.session() == before);
    CHECK(contains(rig.status().message, "Version 1 continues."));
    CHECK(rig.sounds(0));
}

TEST_CASE("A lock belongs to the sound, so it stays only with a composition (F3, K4)") {
    const PresetContent content = GENERATE(from_range(kAllContents));
    Rig rig;
    rig.import("Old");
    rig.controller->setKnobPosition(rig.id(), 1, 0.9, true);
    const auto locked = rig.part().knobs;
    loadPreset(rig, presetOf(content));
    if (content == PresetContent::composition) {
        CHECK(rig.part().knobs == locked);
    } else {
        CHECK(rig.part().knobs[1].label == "Cutoff");
        CHECK(rig.part().knobs[1].value == 300.0);
        for (const Knob& knob : rig.part().knobs)
            CHECK_FALSE(knob.locked);
    }
}

TEST_CASE("The new version has the changes of the user in the half that the preset does not have (F3)") {
    const PresetContent content = GENERATE(from_range(kAllContents));
    const bool isDuringCheck = GENERATE(true, false);
    ClockRig rig;
    rig.import("Old");
    rig.controller->setKnobPosition(rig.id(), 3, 0.2, true);
    const int checks = rig.fake->checks();
    const int loads = rig.fake->loadCalls();
    rig.fake->checkGate.close();
    rig.fake->loadGate.close();
    const Preset preset = presetOf(content);
    rig.controller->loadPreset(rig.id(), preset);
    REQUIRE(rig.fake->checkGate.waitForArrivals(1));
    if (!isDuringCheck) {
        rig.fake->checkGate.open();
        waitForLoading(rig);
        REQUIRE(rig.fake->loadGate.waitForArrivals(1));
    }
    rig.edit(72);
    rig.controller->toggleStep(rig.id(), 4);
    rig.controller->setKnobPosition(rig.id(), 0, 0.9, false);
    rig.controller->setKnobLocked(rig.id(), 2, true);
    rig.controller->setKnobLocked(rig.id(), 3, false);
    const TrackVersion edited = *rig.track().current();
    REQUIRE(edited.modelNotes);
    rig.fake->checkGate.open();
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();

    REQUIRE(rig.track().current()->number == 2);
    CHECK_FALSE(rig.status().failed);
    TrackVersion expected = joinPreset(preset, &edited, rig.session().scale).version;
    expected.number = 2;
    expected.part.gain = 0.75; // still from the check
    CHECK(*rig.track().current() == expected);
    if (content == PresetContent::patch) {
        CHECK(patternOf(*rig.track().current()) == patternOf(edited));
        rig.play(0, 96000);
        std::vector<int> pitches;
        for (const auto& note : rig.fake->lastLoad("Stored")->instrument->heard())
            pitches.push_back(note.pitch);
        CHECK(pitches == std::vector<int>{60, 72, 67, 70}); // the step of the note 63 has a mute
    }
    if (content == PresetContent::composition) {
        CHECK(rig.part().knobs == edited.part.knobs);
        CHECK(rig.engine.knobPositions(0)[0] == Catch::Approx(0.9)); // the sound also has it
    }
    // An edit has no check. The load is measured again only if the notes or the steps changed (F6).
    CHECK(rig.fake->checks() == checks + 1);
    CHECK(rig.fake->loadCalls() == loads + 1);
    const bool isMeasuredLater = content == PresetContent::patch && !isDuringCheck;
    CHECK(rig.wasMeasured(rig.title()) == (content == PresetContent::patch && isDuringCheck));
    rig.wait(2.1);
    rig.controller->waitUntilIdle();
    CHECK(rig.fake->loadCalls() == loads + (isMeasuredLater ? 2 : 1));
}

TEST_CASE("The test pattern of a patch follows the notes of the track during the load (F3)") {
    const std::string note = "The track had no notes, so GrooveLM added a test pattern.";
    const PatternAction removeAll = [](PatternData& data, const Scale&) {
        data.notes.clear();
        return PatternResult{true, {}};
    };
    Rig rig;
    rig.import("Old");
    rig.controller->editPattern(targetOf(rig), 0, removeAll);
    rig.fake->loadGate.close();
    SECTION("the user adds the first note") {
        rig.controller->loadPreset(rig.id(), presetOf(PresetContent::patch));
        waitForLoading(rig);
        CHECK(rig.fake->lastCheckedPart().notes.size() == 4); // the check needs notes
        rig.controller->editPattern(targetOf(rig), 0, adding(1, 72));
        rig.fake->loadGate.open();
        rig.controller->waitUntilIdle();
        REQUIRE(rig.title() == "Stored");
        CHECK(rig.part().notes.size() == 1);
        CHECK(rig.status().message.empty());
    }
    SECTION("the user removes the last note") {
        rig.controller->editPattern(targetOf(rig), 0, adding(1, 72));
        rig.controller->loadPreset(rig.id(), presetOf(PresetContent::patch));
        waitForLoading(rig);
        CHECK(rig.fake->lastCheckedPart().notes.size() == 1);
        rig.controller->editPattern(targetOf(rig), 0, removeAll);
        rig.fake->loadGate.open();
        rig.controller->waitUntilIdle();
        REQUIRE(rig.title() == "Stored");
        CHECK(rig.part().notes.size() == 4);
        CHECK(rig.status().message == note);
    }
}

TEST_CASE("The user sees what a preset did not have, and what does not fit (F3, K7)") {
    Rig rig;
    TrackVersion drums = makeStored();
    drums.part.pitched = false;
    SECTION("an empty track") {
        rig.controller->setScale({2, ScaleType::minor});
        rig.fake->setSilentKnobs({1});
        loadPreset(rig, presetOf(PresetContent::patch));
        CHECK(rig.status().message == "The track had no notes, so GrooveLM added a test pattern. "
                                      "Texture 2 (Cutoff) does not change the sound.");
        CHECK(rig.part().notes[0].pitch == 50);
        CHECK(rig.part().scale == rig.session().scale);
        CHECK(rig.fake->checks() == 1); // no repair
    }
    SECTION("a patch for drums") {
        rig.import("Old");
        loadPreset(rig, presetOf(PresetContent::patch, drums));
        CHECK(rig.status().message == "The patch is for drums, but the notes are pitched.");
        CHECK(rig.part().pitched);
    }
    SECTION("notes for drums") {
        rig.import("Old");
        loadPreset(rig, presetOf(PresetContent::composition, drums));
        CHECK(rig.status().message == "The patch is for pitched notes, but the notes are drums.");
        CHECK_FALSE(rig.part().pitched);
    }
    CHECK_FALSE(rig.status().failed);
    CHECK(rig.status().phase == TrackPhase::ready);
}

TEST_CASE("The message about a mix is correct after more than one composition (F3)") {
    Rig rig;
    const std::string mix = "The patch is for drums, but the notes are pitched.";
    TrackVersion drums = makeStored();
    drums.part.pitched = false;
    loadPreset(rig, presetOf(PresetContent::patchAndComposition, drums));
    CHECK(rig.status().message.empty());
    for (int i = 0; i < 2; ++i) {
        loadPreset(rig, presetOf(PresetContent::composition));
        CHECK(rig.status().message == mix);
    }
    const auto reopened = loadSession(saveSession(rig.session()));
    REQUIRE(reopened.session);
    rig.controller->replaceSession(*reopened.session);
    rig.controller->waitUntilIdle();
    loadPreset(rig, presetOf(PresetContent::composition));
    CHECK(rig.status().message == mix);
    loadPreset(rig, presetOf(PresetContent::composition, drums));
    CHECK(rig.status().message.empty());
}

TEST_CASE("The controller refuses a preset that the track cannot use (F3)") {
    Rig rig;
    SECTION("a composition for an empty track") {
        rig.controller->loadPreset(rig.id(), presetOf(PresetContent::composition));
        CHECK(rig.status().message ==
              "GrooveLM cannot load the preset. Reason: The track has no sound. Load a "
              "patch first. The track stays empty.");
        CHECK(rig.track().versions.empty());
    }
    SECTION("a composition for a sound of a different backend") {
        rig.import("Old");
        rig.controller->setBackend("other");
        rig.controller->loadPreset(rig.id(), presetOf(PresetContent::composition));
        CHECK(contains(rig.status().message, "Reason: The track has no sound. Load a patch first."));
        CHECK(rig.track().versions.size() == 1);
    }
    SECTION("a patch of a different backend") {
        rig.import("Old");
        TrackVersion stored = makeStored();
        stored.backendId = "other";
        rig.controller->loadPreset(
            rig.id(), presetOf(GENERATE(PresetContent::patch, PresetContent::patchAndComposition), stored));
        CHECK(rig.status().message == "GrooveLM cannot load the preset. Reason: The patch needs the backend "
                                      "\"other\". Version 1 continues.");
        CHECK(rig.track().versions.size() == 1);
    }
    CHECK(rig.status().failed);
    CHECK_FALSE(rig.controller->isBusy());
    CHECK_FALSE(rig.controller->hasPendingChange());
}

TEST_CASE("A preset without halves, a missing track and a missing backend do nothing (F3)") {
    Rig rig;
    const auto revision = rig.controller->revision();
    rig.controller->loadPreset(rig.id(), {});
    rig.controller->loadPreset(999, presetOf(PresetContent::patch));
    CHECK(rig.controller->revision() == revision);
    rig.fake->setUnavailable("no license");
    rig.controller->newSession();
    const Session before = rig.session();
    rig.controller->loadPreset(rig.id(), presetOf(PresetContent::patch));
    CHECK_FALSE(rig.controller->isBusy());
    CHECK(rig.session() == before);
}

TEST_CASE("A patch can take the notes from a version of a different backend (F3, S3)") {
    Rig rig;
    rig.import("Old");
    rig.controller->setBackend("other");
    REQUIRE(rig.status().phase == TrackPhase::needsGeneration);
    TrackVersion stored = makeStored();
    stored.backendId = "other";
    loadPreset(rig, presetOf(PresetContent::patch, stored));
    CHECK(rig.title() == "Stored");
    CHECK(rig.track().current()->backendId == "other");
    CHECK(rig.part().notes == rig.track().versions[0].part.notes);
}

TEST_CASE("The prompt field follows the patch of a preset (F3)") {
    struct Row {
        PresetContent content;
        std::string stored;
        bool isTyped;
        std::string expected;
    };
    using enum PresetContent;
    for (const Row& row :
         {Row{patchAndComposition, "stored", false, "stored"}, Row{patch, "stored", false, "stored"},
          Row{patch, "stored", true, "stored"}, Row{patch, "", false, ""}, Row{patch, "", true, "typed"},
          Row{composition, "stored", false, "old"}, Row{composition, "stored", true, "typed"},
          Row{composition, "", false, "old"}}) {
        INFO(static_cast<int>(row.content) << " \"" << row.stored << "\" " << row.isTyped);
        Rig rig;
        rig.controller->importPart(rig.id(), Rig::json("Old", "old"));
        rig.controller->waitUntilIdle();
        REQUIRE(rig.track().prompt == "old");
        if (row.isTyped)
            rig.controller->setPrompt(rig.id(), "typed");
        loadPreset(rig, presetOf(row.content, makeStored(row.stored)));
        REQUIRE(rig.track().versions.size() == 2);
        CHECK(rig.track().prompt == row.expected);
        CHECK(rig.track().current()->prompt == (row.content == composition ? "old" : row.stored));
    }
}

TEST_CASE("A load of a preset does not change the track itself or the session (F3)") {
    Rig rig;
    rig.import("Old");
    rig.controller->setVolume(rig.id(), 0.3);
    rig.controller->setPan(rig.id(), -0.4);
    rig.controller->setMute(rig.id(), true);
    rig.controller->setSolo(rig.id(), true);
    rig.controller->setMatchHarmony(rig.id(), false);
    rig.controller->setAdapt(rig.id(), false);
    rig.controller->setKeepComposition(rig.id(), true);
    rig.controller->setBars(1);
    Session expected = rig.session();
    TrackVersion stored = makeStored();
    stored.part.bars = 2;
    stored.part.steps = 32;
    stored.part.notes.push_back({6.0, 0.5, 45, 0.7});
    stored.part.scale = {5, ScaleType::dorian};
    loadPreset(rig, presetOf(PresetContent::patchAndComposition, stored));
    expected.tracks[0].versions.push_back(*rig.track().current());
    expected.tracks[0].currentVersion = 1;
    expected.tracks[0].prompt = "stored prompt";
    CHECK(rig.session() == expected);
    CHECK(rig.part().steps == 32); // the last bar is hidden, but it stays
    CHECK(rig.part().notes.size() == 3);
    CHECK(rig.part().scale == Scale{5, ScaleType::dorian});
}

TEST_CASE("A preset is the first sound of a track when it plays (F3, F4)") {
    Rig rig;
    rig.fake->setLoadError("no memory");
    loadPreset(rig, presetOf(PresetContent::patch));
    CHECK(rig.status().failed);
    REQUIRE(rig.track().versions.size() == 1); // it passed its check, so the user can try it again (G7)
    CHECK(rig.track().versions[0].origin == VersionOrigin::preset);
    CHECK_FALSE(rig.track().adapt);
    const auto loaded = loadSession(saveSession(rig.session()));
    REQUIRE(loaded.session);
    CHECK(*loaded.session == rig.session());

    rig.fake->setLoadError("");
    rig.controller->selectVersion(rig.id(), 0);
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Stored");
    CHECK(rig.track().adapt == true);
}

TEST_CASE("A preset that did not load has the last edits of the user (F3, G7)") {
    Rig rig;
    rig.import("Old");
    rig.fake->setLoadError("no memory");
    rig.fake->loadGate.close();
    rig.controller->loadPreset(rig.id(), presetOf(PresetContent::patch));
    waitForLoading(rig);
    REQUIRE(rig.fake->loadGate.waitForArrivals(1));
    rig.controller->toggleStep(rig.id(), 0);
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    CHECK(rig.title() == "Old");
    CHECK(rig.status().message == "Version 2 did not load. Reason: no memory. Version 1 continues.");
    REQUIRE(rig.track().versions.size() == 2);
    CHECK(patternOf(rig.track().versions[1]) == patternOf(rig.track().versions[0]));
    CHECK(rig.track().versions[1].part.mutedSteps == std::vector<int>{0});
}

// --- F7: sounds with 4 and with 16 knobs ---

namespace {

/// The controller of a plugin, because only the host has automation of the knobs.
struct KnobRig : Rig {
    explicit KnobRig(bool isPlugin = true) { controller->setPlugin(isPlugin); }

    /// A part with a mute, a shift, and a step value of knob 2.
    static Part makeSteps(const std::string& title, int numKnobs) {
        Part part = FakeBackend::makePart(title, numKnobs);
        part.mutedSteps = {6};
        part.stepSettings.resize(1);
        part.stepSettings[0].step = 4;
        part.stepSettings[0].shift = 0.25;
        part.stepSettings[0].values[1] = 0.75;
        return part;
    }
    void paste(const Part& part) {
        controller->importPart(id(), writePart(part, ""));
        controller->waitUntilIdle();
        REQUIRE(title() == part.title);
    }
    void lock(std::initializer_list<int> knobs) {
        for (const int knob : knobs)
            controller->setKnobPosition(id(), knob, 0.875, true);
    }
    void load(const Preset& preset) {
        controller->loadPreset(id(), preset);
        controller->waitUntilIdle();
        REQUIRE_FALSE(status().failed);
    }
    void select(int index) {
        controller->selectVersion(id(), index);
        controller->waitUntilIdle();
    }
};

Preset presetOf(const Part& part, PresetContent content) {
    TrackVersion version;
    version.backendId = "fake";
    version.part = part;
    return presetOf(content, version);
}

bool hasLock(const Part& part) {
    return std::any_of(part.knobs.begin(), part.knobs.end(), [](const Knob& knob) { return knob.locked; });
}

constexpr const char* kAutomationNote = " Automation of the knobs 1 to 4 now moves the Texture knobs.";

} // namespace

TEST_CASE("A pasted part with a different number of knobs takes no lock (K4, F7)") {
    const bool isPlugin = GENERATE(true, false);
    const int before = GENERATE(4, 16);
    const int after = 20 - before;
    CAPTURE(isPlugin, before);
    KnobRig rig(isPlugin);
    rig.paste(FakeBackend::makePart("First"));
    rig.paste(KnobRig::makeSteps("Old", before));
    rig.lock({0, 3});
    const TrackVersion source = *rig.track().current();
    const int checks = rig.fake->checks();
    Part part = KnobRig::makeSteps("New", after);
    part.stepSettings[0].values[0] = 0.125;
    rig.paste(part);
    CHECK(rig.fake->checks() == checks + 1);
    part.gain = rig.part().gain; // from the check
    CHECK(rig.part() == part);   // the step values of the text also stay
    CHECK(rig.track().versions[1] == source);
    CHECK(rig.status().message == "This version has " + std::to_string(after) +
                                      " knobs. The locks of version 2 are not in it." +
                                      (isPlugin && after == 16 ? kAutomationNote : ""));
    CHECK_FALSE(rig.status().failed);
}

TEST_CASE("The number of knobs has a message only if something is lost (F7)") {
    KnobRig rig(false);
    const int before = GENERATE(4, 16);
    CAPTURE(before);
    rig.paste(KnobRig::makeSteps("Old", before)); // the first version of the track
    CHECK(rig.status().message.empty());
    rig.paste(FakeBackend::makePart("New", 20 - before));
    CHECK(rig.status().message.empty());
    rig.lock({0});
    rig.paste(FakeBackend::makePart("Same", 20 - before));
    CHECK(rig.status().message.empty()); // the lock is in it
    CHECK(rig.part().knobs[0].locked);
}

TEST_CASE("The host gets a message about its automation only from a sound with 4 to one with 16 knobs (F7)") {
    KnobRig rig;
    rig.paste(FakeBackend::makePart("Old", 4));
    CHECK(rig.status().message.empty());
    rig.paste(FakeBackend::makePart("New", 16));
    CHECK(rig.status().message == std::string("This version has 16 knobs.") + kAutomationNote);
    rig.paste(FakeBackend::makePart("Newer", 16));
    CHECK(rig.status().message.empty());
    rig.load(presetOf(KnobRig::makeSteps("Old again", 4), PresetContent::patchAndComposition));
    CHECK(rig.status().message.empty());
    rig.load(presetOf(KnobRig::makeSteps("Preset", 16), PresetContent::patchAndComposition));
    CHECK(rig.status().message == std::string("This version has 16 knobs.") + kAutomationNote);
    CHECK(rig.part().stepSettings[0].values[1] == 0.75); // the values of the preset
}

TEST_CASE("A locked knob stays at its place on each knob page (K4, F7)") {
    KnobRig rig;
    rig.paste(FakeBackend::makePart("Old", 16));
    rig.lock({1, 4, 11, 15});
    Part part = KnobRig::makeSteps("New", 16);
    for (std::size_t i = 0; i < part.knobs.size(); ++i) {
        part.knobs[i].label = "Other";
        part.stepSettings[0].values[i] = 0.5;
    }
    rig.fake->checkGate.close();
    rig.controller->importPart(rig.id(), writePart(part, ""));
    REQUIRE(rig.fake->checkGate.waitForArrivals(1));
    rig.lock({8}); // during the check, so the part is checked again with it
    rig.controller->setKnobPosition(rig.id(), 15, 0.25, true);
    rig.fake->checkGate.open();
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "New");
    CHECK(rig.fake->checks() == 3);
    CHECK(rig.fake->lastCheckedPart().knobs[8].label == "Knob I");
    for (std::size_t i = 0; i < 16; ++i) {
        CAPTURE(i);
        const bool isLocked = i == 1 || i == 4 || i == 8 || i == 11 || i == 15;
        CHECK(rig.part().knobs[i].locked == isLocked);
        CHECK(rig.part().knobs[i].label ==
              (isLocked ? "Knob " + std::string(1, static_cast<char>('A' + i)) : "Other"));
        CHECK(rig.part().stepSettings.at(0).values[i].has_value() != isLocked);
    }
    CHECK(rig.part().knobs[15].value == 0.25);
    CHECK(rig.status().message.empty());
}

TEST_CASE("A lock during the check or the load is not for a sound with other places (K4, F7)") {
    KnobRig rig(false);
    const bool isDuringCheck = GENERATE(true, false);
    rig.paste(FakeBackend::makePart("Old", 4));
    rig.fake->checkGate.close();
    rig.fake->loadGate.close();
    rig.controller->importPart(rig.id(), writePart(FakeBackend::makePart("New", 16), ""));
    REQUIRE(rig.fake->checkGate.waitForArrivals(1));
    if (isDuringCheck)
        rig.lock({2});
    rig.fake->checkGate.open();
    waitForLoading(rig);
    if (!isDuringCheck)
        rig.lock({2});
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "New");
    CHECK(rig.fake->checks() == 2); // one for each part
    CHECK_FALSE(hasLock(rig.part()));
    CHECK(rig.track().versions[0].part.knobs[2].locked);
    CHECK(rig.status().message == "This version has 16 knobs. The locks of version 1 are not in it.");
}

TEST_CASE("A new version that did not load tells what it does not have (G7, F7)") {
    KnobRig rig;
    rig.paste(KnobRig::makeSteps("Old", 4));
    rig.lock({0});
    rig.fake->setLoadError("busy");
    const std::string failure = "Version 2 did not load. Reason: busy. This version has 16 knobs. ";
    SECTION("A pasted part") {
        rig.controller->importPart(rig.id(), writePart(FakeBackend::makePart("New", 16), ""));
        rig.controller->waitUntilIdle();
        CHECK(rig.status().message ==
              failure + "The locks of version 1 are not in it. Version 1 continues.");
    }
    SECTION("A preset") {
        rig.controller->loadPreset(rig.id(),
                                   presetOf(FakeBackend::makePart("New", 16), PresetContent::patch));
        rig.controller->waitUntilIdle();
        CHECK(rig.status().message ==
              failure + "The knob values of the steps of version 1 are not in it. Version 1 continues.");
    }
    CHECK(rig.status().failed);
    rig.fake->setLoadError("");
    rig.select(1); // the user can try it again. There is no second message
    CHECK(rig.title() == "New");
    CHECK(rig.status().message.empty());
}

TEST_CASE("The patch of a preset removes the step values if its number of knobs is different (F3, F7)") {
    const int before = GENERATE(4, 16);
    CAPTURE(before);
    KnobRig rig;
    rig.paste(KnobRig::makeSteps("Old", before));
    rig.lock({0}); // a preset never takes a lock, so there is no sentence about it
    const Preset patch = presetOf(FakeBackend::makePart("Patch", 20 - before), PresetContent::patch);
    rig.load(patch);
    CHECK(rig.part().knobs.size() == static_cast<std::size_t>(20 - before));
    CHECK_FALSE(hasLock(rig.part()));
    CHECK(rig.part().mutedSteps == std::vector<int>{6});
    REQUIRE(rig.part().stepSettings.size() == 1);
    CHECK(rig.part().stepSettings[0].shift == 0.25);
    CHECK_FALSE(rig.part().stepSettings[0].values[1]);
    CHECK(rig.track().versions[0].part.stepSettings[0].values[1] == 0.75);
    CHECK(rig.status().message == "This version has " + std::to_string(20 - before) +
                                      " knobs. The knob values of the steps of version 1 are not in it." +
                                      (before == 4 ? kAutomationNote : ""));

    rig.load(patch); // the same number of knobs, and no step value
    CHECK(rig.status().message.empty());
    rig.load(presetOf(KnobRig::makeSteps("Notes", before), PresetContent::composition));
    CHECK(rig.part().knobs.size() == static_cast<std::size_t>(20 - before));
    CHECK(rig.status().message.empty());
}

TEST_CASE("The message counts the step values when the patch starts to play (F3, F7)") {
    KnobRig rig(false);
    rig.paste(KnobRig::makeSteps("Old", 4));
    rig.fake->loadGate.close();
    rig.controller->loadPreset(rig.id(),
                               presetOf(FakeBackend::makePart("Patch", 16), PresetContent::patch));
    waitForLoading(rig);
    rig.controller->editPattern({rig.id(), 1}, 0, [](PatternData& data, const Scale&) {
        data.stepSettings.clear();
        return PatternResult{true, {}};
    });
    rig.fake->loadGate.open();
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "Patch");
    CHECK(rig.status().message.empty());
}

TEST_CASE("A patch on a track without notes tells nothing about step values (F3, F7)") {
    KnobRig rig(false);
    rig.paste(KnobRig::makeSteps("Old", 4));
    rig.controller->editPattern({rig.id(), 1}, 0, [](PatternData& data, const Scale&) {
        data.notes.clear();
        return PatternResult{true, {}};
    });
    REQUIRE(rig.part().notes.empty());
    rig.load(presetOf(FakeBackend::makePart("Patch", 16), PresetContent::patch));
    CHECK(rig.status().message == "The track had no notes, so GrooveLM added a test pattern.");
}

TEST_CASE("An example takes no lock and has only the message about automation (F7)") {
    KnobRig rig;
    rig.paste(KnobRig::makeSteps("Old", 16));
    rig.lock({0});
    rig.controller->loadExample(rig.id(), 0);
    rig.controller->waitUntilIdle();
    REQUIRE(rig.title() == "Example 1");
    CHECK_FALSE(hasLock(rig.part()));
    CHECK(rig.status().message.empty());
}

TEST_CASE("A version from the list has its own number of knobs, locks and step values (G9, F7)") {
    KnobRig rig;
    rig.paste(KnobRig::makeSteps("Four", 4));
    rig.lock({0, 1});
    rig.paste(KnobRig::makeSteps("Sixteen", 16));
    rig.lock({0, 14});
    const std::vector<TrackVersion> versions = rig.track().versions;
    REQUIRE(versions.size() == 2);
    for (const int index : {0, 1, 0, 1}) {
        rig.changes.clear();
        rig.select(index);
        CHECK(rig.track().versions == versions);
        CHECK(rig.track().currentVersion == index);
        CHECK(rig.status().message.empty()); // the user selected it
        CHECK(lastValue(rig.changes, 0, Param::knob15) == (index == 0 ? 0.5f : 0.875f));
    }
}

TEST_CASE("Undo and redo work across versions with 4 and with 16 knobs (F6, F7)") {
    KnobRig rig;
    auto& c = *rig.controller;
    const auto setValue = [&](std::size_t knob, double value) {
        const int version = rig.track().current()->number;
        return c.editPattern({rig.id(), version}, 0, [&](PatternData& data, const Scale&) {
            return setStepValue(data, 4, static_cast<int>(knob), value);
        });
    };
    const auto values = [&] { return rig.part().stepSettings.at(0).values; };
    rig.paste(KnobRig::makeSteps("Four", 4));
    REQUIRE(setValue(3, 0.25).changed);
    rig.paste(KnobRig::makeSteps("Sixteen", 16));
    REQUIRE(setValue(15, 0.125).changed);
    const std::vector<TrackVersion> edited = rig.track().versions;
    c.undo();
    CHECK_FALSE(values()[15]);
    CHECK_FALSE(c.canUndo()); // the edit of version 1 waits
    c.redo();
    CHECK(rig.track().versions == edited);
    rig.select(0);
    c.undo();
    CHECK_FALSE(values()[3]);
    CHECK(rig.part().knobs.size() == 4);
    c.redo();
    CHECK(rig.track().versions == edited);
    rig.select(1);
    c.undo();
    CHECK_FALSE(values()[15]);
    CHECK(rig.part().knobs.size() == 16);
}

TEST_CASE("A duplicate and a track that comes back keep the number of knobs of each version (T2, F7)") {
    KnobRig rig;
    rig.paste(KnobRig::makeSteps("Four", 4));
    rig.lock({1});
    rig.paste(KnobRig::makeSteps("Sixteen", 16));
    rig.lock({13});
    const std::vector<TrackVersion> versions = rig.track().versions;
    const auto copy = rig.controller->duplicateTrack(rig.id());
    REQUIRE(copy);
    rig.controller->waitUntilIdle();
    CHECK(rig.track(1).versions == versions);
    CHECK(lastValue(rig.changes, rig.track(1).slot, Param::knob14) == 0.875f);
    rig.controller->removeTrack(*copy);
    rig.controller->undoRemove();
    rig.controller->waitUntilIdle();
    CHECK(rig.track(1).versions == versions);
    CHECK(rig.status(1).message.empty());
}

TEST_CASE("The messages of the check name the knob page (K7, F7)") {
    KnobRig rig;
    const auto message = [&](const std::vector<std::size_t>& silent, const std::vector<std::size_t>& hidden) {
        rig.fake->setSilentKnobs({});
        rig.fake->setHiddenKnobs({});
        rig.fake->setSilentKnobs(silent);
        rig.fake->setHiddenKnobs(hidden);
        rig.paste(FakeBackend::makePart("Pad", 16));
        CHECK_FALSE(rig.status().failed);
        return rig.status().message;
    };
    CHECK(message({}, {}).empty());
    CHECK(message({13}, {}) == "Filter 2 (Knob N) does not change the sound.");
    CHECK(message({6, 13}, {}) ==
          "These knobs do not change the sound: Shape 3 (Knob G), Filter 2 (Knob N).");
    CHECK(message({}, {11}) == "Effects 4 (Knob L) has no effect now, because of a locked knob.");
    CHECK(message({0}, {10, 11}) ==
          "Texture 1 (Knob A) does not change the sound. These knobs have no effect now, because of a locked "
          "knob: Effects 3 (Knob K), Effects 4 (Knob L).");
}
