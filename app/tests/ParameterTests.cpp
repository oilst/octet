// The host parameters (requirements H5, K4, K5).
#include "OldParameters.h"
#include "ShellTestSupport.h"
#include <atomic>
#include <catch2/catch_approx.hpp>
#include <thread>

using Catch::Approx;
using namespace octet;
using octet::test::Host;
using octet::test::runMessages;
using Param = PluginProcessor::Param;

TEST_CASE("The parameters have fixed ids, and readable names and values") { // H5
    const Host host;
    const auto& parameters = host.processor->getParameters();
    REQUIRE(parameters.size() == 320);
    const auto id = [&](int index) {
        return dynamic_cast<juce::AudioProcessorParameterWithID&>(*parameters[index]).paramID;
    };
    CHECK(id(128) == "s01.knob5");
    CHECK(id(139) == "s01.knob16");
    CHECK(id(140) == "s02.knob5");
    CHECK(id(319) == "s16.knob16");
    CHECK(host.parameter(1, Param::knob1).getName(100) == "T2 Wave");
    CHECK(host.parameter(1, Param::knob13).getName(100) == "T2 Cutoff");
    CHECK(host.parameter(1, Param::volume).getText(0.5f, 0) == "50 %");
    CHECK(host.parameter(1, Param::pan).getText(0.25f, 0) == "50 left");
    CHECK(host.parameter(1, Param::pan).getValueForText("50 left") == Approx(0.25f));
    CHECK(host.parameter(1, Param::mute).getText(1.0f, 0) == "On");
}

TEST_CASE("The old parameters keep their ids, their places and their names") { // K5
    const Host host;
    REQUIRE(host.processor->loadSessionText(saveSession(makeNewSession("csound")))); // no knob has a label
    const auto& parameters = host.processor->getParameters();
    for (std::size_t i = 0; i < octet::test::kOldParameters.size(); ++i) {
        const auto& old = octet::test::kOldParameters[i];
        INFO(old.id);
        auto& parameter =
            dynamic_cast<juce::AudioProcessorParameterWithID&>(*parameters[static_cast<int>(i)]);
        CHECK(parameter.paramID == old.id);
        CHECK(parameter.getName(100) == old.name);
        CHECK(parameter.getVersionHint() == 1);
        const auto groups = host.processor->getParameterTree().getGroupsForParameter(&parameter);
        REQUIRE(groups.size() == 1);
        CHECK(groups[0]->getID() == "slot" + juce::String(static_cast<int>(i / 8) + 1));
    }
}

TEST_CASE("The new parameters have their own groups and a new version hint") { // K5
    const Host host;
    REQUIRE(host.processor->loadSessionText(saveSession(makeNewSession("csound")))); // no knob has a label
    const auto& parameters = host.processor->getParameters();
    for (int i = static_cast<int>(octet::test::kOldParameters.size()); i < parameters.size(); ++i) {
        const int track = (i - 128) / 12 + 1;
        const int knob = (i - 128) % 12 + 5;
        INFO("track " << track << ", knob " << knob);
        CHECK(parameters[i]->getName(100) == "T" + juce::String(track) + " Knob " + juce::String(knob));
        CHECK(parameters[i]->getVersionHint() == 2);
        CHECK(parameters[i]->getDefaultValue() == 0.5f);
        const auto groups = host.processor->getParameterTree().getGroupsForParameter(parameters[i]);
        REQUIRE(groups.size() == 1);
        CHECK(groups[0]->getID() == "knobs" + juce::String(track));
        CHECK(groups[0]->getName() == "Track " + juce::String(track) + ", knobs 5 to 16");
    }
}

TEST_CASE("Automation of a knob that the sound does not have changes nothing") { // K5
    Host host;
    host.prepare();
    host.waitUntilIdle();
    // The default session of the user can come from a GrooveLM before F7. Its sounds have 4 knobs.
    const auto old = juce::File(OCTET_SOURCE_DIR).getChildFile("tests/integration/session-v2.octet");
    REQUIRE(host.processor->loadSessionText(old.loadFileAsString().toStdString()));
    host.waitUntilIdle();
    runMessages(0.1);
    const Session before = host.session();
    REQUIRE(before.tracks[0].current()->part.knobs.size() == kOldKnobCount);
    CHECK(host.parameter(1, Param::knob1).getName(100) == "T2 Cutoff");
    host.log.clear();
    host.parameter(0, Param::knob5).setValue(0.9f);
    host.parameter(1, Param::knob16).setValue(0.1f);
    runMessages(0.1);
    CHECK(host.session() == before);
    CHECK(host.parameter(0, Param::knob5).getName(100) == "T1 Knob 5");
    CHECK(host.log.values.empty());
    CHECK(host.log.projectChanges == 0);
}

TEST_CASE("Two equal labels in a sound with 16 knobs also show their knob pages in the host") { // K5, F7
    juce::AudioProcessorGraph processor; // any processor can own the parameters
    ParameterBank bank(processor);
    Session session = makeNewSession("csound");
    TrackVersion version;
    version.part.knobs = KnobList(kKnobCount);
    KnobList& knobs = version.part.knobs;
    const char* labels[] = {"Wave",  "Detune", "Sub",  "Growl", "Attack", "Decay", "Sustain", "Release",
                            "Drive", "Chorus", "Echo", "Room",  "Cutoff", "Reso",  "Env",     "Low cut"};
    for (std::size_t i = 0; i < knobs.size(); ++i)
        knobs[i].label = labels[i];
    session.tracks[0].versions = {version};
    session.tracks[0].currentVersion = 0;
    const auto nameOf = [&](Param param) { return bank.at(0, param).getName(100); };
    const auto follow = [&](std::size_t knob, const char* label) {
        session.tracks[0].versions[0].part.knobs[knob].label = label;
        bank.followSession(session);
        return bank.takeDescriptionChange();
    };
    CHECK(follow(15, "Low cut"));
    CHECK(nameOf(Param::knob6) == "T1 Decay");
    CHECK(nameOf(Param::knob16) == "T1 Low cut");
    CHECK_FALSE(follow(15, "Low cut"));

    // A new label of Filter 3 changes the name of Shape 2.
    CHECK(follow(14, "Decay"));
    CHECK(nameOf(Param::knob6) == "T1 Decay (Shape)");
    CHECK(nameOf(Param::knob15) == "T1 Decay (Filter)");
    CHECK(nameOf(Param::knob5) == "T1 Attack");
    CHECK(follow(14, "Env"));
    CHECK(nameOf(Param::knob6) == "T1 Decay");

    // An empty label is not a name.
    follow(1, "");
    follow(2, "");
    CHECK(nameOf(Param::knob2) == "T1 Knob 2");

    // An old sound has no knob pages, so its names stay. Its other parameters are neutral again.
    KnobList old;
    for (Knob& knob : old)
        knob.label = "Decay";
    session.tracks[0].versions[0].part.knobs = old;
    CHECK(follow(0, "Decay"));
    CHECK(nameOf(Param::knob1) == "T1 Decay");
    CHECK(nameOf(Param::knob4) == "T1 Decay");
    CHECK(nameOf(Param::knob5) == "T1 Knob 5");
    CHECK(nameOf(Param::knob16) == "T1 Knob 16");
}

TEST_CASE("A host value goes to the session one time, and wins against the session") {
    TrackParameter parameter(0, Param::volume);
    parameter.setValue(0.9f);
    parameter.followSession(0.2f); // the session does not know the host value yet
    CHECK(parameter.getValue() == 0.9f);
    CHECK(parameter.takeHostChange() == 0.9f);
    CHECK_FALSE(parameter.takeHostChange());
    parameter.followSession(0.2f);
    CHECK(parameter.getValue() == 0.2f);
}

TEST_CASE("A host that sends the same value back changes nothing") {
    TrackParameter parameter(0, Param::volume);
    parameter.followSession(0.4f);
    parameter.setValue(0.4f);
    CHECK_FALSE(parameter.takeHostChange());
    parameter.setValue(0.6f);
    parameter.setValue(0.6f); // the first change must stay
    CHECK(parameter.takeHostChange() == 0.6f);
}

TEST_CASE("A host value that comes during an update of the session does not get lost") {
    TrackParameter parameter(0, Param::volume);
    constexpr int kValues = 200000;
    std::atomic<int> sent{-1};
    std::atomic<int> received{-1};
    std::thread host([&] {
        for (int i = 0; i < kValues; ++i) {
            while (sent.load(std::memory_order_acquire) < i) {
            }
            parameter.setValue(0.9f);
            received.store(i, std::memory_order_release);
        }
    });
    int lost = 0;
    for (int i = 0; i < kValues; ++i) {
        parameter.followSession(0.1f);
        sent.store(i, std::memory_order_release);
        while (received.load(std::memory_order_acquire) < i) {
            parameter.followSession(0.2f);
            parameter.followSession(0.3f);
        }
        if (parameter.takeHostChange() != 0.9f)
            ++lost;
    }
    host.join();
    CHECK(lost == 0);
}

TEST_CASE("Host automation moves a knob without a lock and does not come back to the host") { // K4, K5
    Host host;
    host.prepare();
    host.waitUntilIdle();
    host.log.clear();
    auto& parameter = host.parameter(1, Param::knob1);
    parameter.setValue(0.9f);
    runMessages(0.1);
    const Knob knob = host.session().tracks[1].current()->part.knobs[0];
    CHECK(knob.toNormalised(knob.value) == Approx(0.9).margin(1e-5));
    CHECK_FALSE(knob.locked);
    CHECK(host.log.values.empty());
}

TEST_CASE("While the user holds a knob, the host gets one gesture and cannot move it") { // K4, K5
    Host host;
    host.waitUntilIdle();
    host.log.clear();
    const auto id = host.session().tracks[0].id;
    auto& parameter = host.parameter(0, Param::knob1);
    host.processor->beginParameterGesture(0, Param::knob1);
    parameter.setValue(0.1f); // late, from an earlier movement
    host.processor->editParameter([&](SessionController& c) { c.setKnobPosition(id, 0, 0.6, true); });
    host.processor->endParameterGesture(0, Param::knob1);
    runMessages(0.1);
    CHECK(host.log.gestures == std::vector<std::string>{"begin 4", "end 4"});
    CHECK(host.log.values == std::vector<int>{4});
    CHECK(parameter.getValue() == Approx(0.6f).margin(1e-5));
    CHECK(host.session().tracks[0].current()->part.knobs[0].locked);
}

TEST_CASE("The parameters follow the volume, pan, mute and solo of the session") {
    const Host host;
    auto session = host.session();
    session.tracks[0].volume = 0.3;
    session.tracks[0].pan = -0.5;
    session.tracks[0].mute = true;
    session.tracks[0].solo = true;
    REQUIRE(host.processor->loadSessionText(saveSession(session)));
    CHECK(host.parameter(0, Param::volume).getValue() == Approx(0.3f));
    CHECK(host.parameter(0, Param::pan).getValue() == Approx(0.25f));
    CHECK(host.parameter(0, Param::mute).getValue() == 1.0f);
    CHECK(host.parameter(0, Param::solo).getValue() == 1.0f);
}
