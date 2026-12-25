// The position that the host gives (requirements H1, H2).
#include "ShellTestSupport.h"
#include "plugin/HostPosition.h"
#include <catch2/catch_approx.hpp>

using Catch::Approx;
using namespace octet;
using octet::test::PlayHead;

TEST_CASE("Without a play head or without a position there is no host transport") {
    CHECK_FALSE(readHostPosition(nullptr, 48000.0, 120.0));
    struct Empty final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override { return juce::nullopt; }
    } noPosition;
    CHECK_FALSE(readHostPosition(&noPosition, 48000.0, 120.0));
    PlayHead head;
    head.position = {}; // neither a beat nor a tempo
    head.position.setIsPlaying(true);
    CHECK_FALSE(readHostPosition(&head, 48000.0, 120.0));
}

TEST_CASE("The transport has the beat, the tempo and the state of the host") {
    PlayHead head;
    head.position.setPpqPosition(8.25);
    head.position.setBpm(97.5);
    const auto read = readHostPosition(&head, 48000.0, 120.0);
    REQUIRE(read);
    CHECK(read->hasTempo);
    CHECK(read->transport.playing);
    CHECK(read->transport.beat == 8.25);
    CHECK(read->transport.tempo == 97.5);
    CHECK_FALSE(read->transport.looping);
    head.position.setIsPlaying(false);
    CHECK_FALSE(readHostPosition(&head, 48000.0, 120.0)->transport.playing);
    head.position.setIsRecording(true);
    CHECK(readHostPosition(&head, 48000.0, 120.0)->transport.playing);
}

TEST_CASE("A beat without a tempo uses the replacement tempo") {
    PlayHead head;
    head.position.setBpm({});
    head.position.setPpqPosition(3.0);
    const auto read = readHostPosition(&head, 48000.0, 90.0);
    REQUIRE(read);
    CHECK_FALSE(read->hasTempo);
    CHECK(read->transport.tempo == 90.0);
    CHECK(read->transport.beat == 3.0);
}

TEST_CASE("Without a beat, the time gives the beat") {
    PlayHead head;
    head.position.setPpqPosition({});
    head.position.setBpm(120.0);
    head.position.setTimeInSeconds(1.5);
    CHECK(readHostPosition(&head, 48000.0, 90.0)->transport.beat == Approx(3.0));
    head.position.setTimeInSamples(48000); // more exact than the seconds
    CHECK(readHostPosition(&head, 48000.0, 90.0)->transport.beat == Approx(2.0));
}

TEST_CASE("The loop of the host is used only if it is on and correct") {
    PlayHead head;
    head.position.setLoopPoints(juce::AudioPlayHead::LoopPoints{4.0, 12.0});
    CHECK_FALSE(readHostPosition(&head, 48000.0, 120.0)->transport.looping);
    head.position.setIsLooping(true);
    const auto loop = readHostPosition(&head, 48000.0, 120.0)->transport;
    CHECK(loop.looping);
    CHECK(loop.loopStartBeat == 4.0);
    CHECK(loop.loopEndBeat == 12.0);
    head.position.setLoopPoints(juce::AudioPlayHead::LoopPoints{12.0, 4.0});
    CHECK_FALSE(readHostPosition(&head, 48000.0, 120.0)->transport.looping);
}
