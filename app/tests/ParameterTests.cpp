// The host parameters (requirements H5, K4, K5).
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
    REQUIRE(parameters.size() == 128);
    const auto id = [&](int index) {
        return dynamic_cast<juce::AudioProcessorParameterWithID&>(*parameters[index]).paramID;
    };
    CHECK(id(0) == "s01.volume");
    CHECK(id(7) == "s01.knob4");
    CHECK(id(127) == "s16.knob4");
    CHECK(host.parameter(1, Param::knob1).getName(100) == "T2 Cutoff");
    CHECK(host.parameter(1, Param::volume).getText(0.5f, 0) == "50 %");
    CHECK(host.parameter(1, Param::pan).getText(0.25f, 0) == "50 left");
    CHECK(host.parameter(1, Param::pan).getValueForText("50 left") == Approx(0.25f));
    CHECK(host.parameter(1, Param::mute).getText(1.0f, 0) == "On");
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
