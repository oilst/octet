#include "plugin/InternalTransport.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using octet::InternalTransport;

TEST_CASE("The transport starts stopped at beat 0") {
    InternalTransport transport;
    const auto first = transport.advance(48000.0, 512);
    CHECK_FALSE(first.playing);
    CHECK(first.beat == 0.0);
    CHECK(transport.advance(48000.0, 512).beat == 0.0);
}

TEST_CASE("The transport gives the position of the first sample of each block") {
    InternalTransport transport;
    transport.setTempo(120.0);
    transport.play();
    CHECK(transport.advance(48000.0, 24000).beat == 0.0);
    CHECK(transport.advance(48000.0, 1).beat == 1.0);
    CHECK(transport.advance(48000.0, 1).beat == Approx(1.0 + 1.0 / 24000.0).epsilon(1e-15));
}

TEST_CASE("The transport does not drift, also with irregular blocks") {
    InternalTransport transport;
    transport.setTempo(127.3);
    transport.play();
    const int sizes[] = {1, 511, 64, 333, 1024, 7};
    std::int64_t samples = 0;
    for (int block = 0; block < 600000; ++block) {
        const int size = sizes[block % 6];
        transport.advance(44100.0, size);
        samples += size;
    }
    const double expected = static_cast<double>(samples) * 127.3 / (60.0 * 44100.0);
    CHECK(transport.advance(44100.0, 0).beat == Approx(expected).epsilon(1e-14));
}

TEST_CASE("A tempo change or a new sample rate keeps the position") {
    InternalTransport transport;
    transport.setTempo(120.0);
    transport.play();
    transport.advance(48000.0, 48000); // two beats
    transport.setTempo(60.0);
    const auto changed = transport.advance(48000.0, 48000); // one beat
    CHECK(changed.beat == Approx(2.0));
    CHECK(changed.tempo == 60.0);
    CHECK(transport.advance(96000.0, 96000).beat == Approx(3.0));
    CHECK(transport.advance(96000.0, 0).beat == Approx(4.0));
}

TEST_CASE("Stop holds the position and play starts from the beginning") {
    InternalTransport transport;
    transport.play();
    transport.advance(48000.0, 24000);
    transport.stop();
    CHECK_FALSE(transport.advance(48000.0, 24000).playing);
    CHECK(transport.position() == Approx(1.0));
    transport.play();
    const auto restarted = transport.advance(48000.0, 24000);
    CHECK(restarted.playing);
    CHECK(restarted.beat == 0.0);
}

TEST_CASE("The position can be set, and an impossible tempo is ignored") {
    InternalTransport transport;
    transport.setPosition(8.0);
    CHECK(transport.advance(48000.0, 512).beat == 8.0);
    transport.setTempo(0.0);
    transport.setTempo(-10.0);
    CHECK(transport.tempo() == 120.0);
}
