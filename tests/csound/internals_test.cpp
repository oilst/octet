// Tests of conditions that the public interface cannot produce reliably. Only this file uses private headers.
#include "../../backends/csound/src/Arena.h"
#include "../../backends/csound/src/CsoundInstrument.h"
#include "../../backends/csound/src/LargeStack.h"
#include "CsoundTestSupport.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <thread>

using namespace octet;
using namespace octet::test;
using octet::csound::Arena;
using octet::csound::CsoundInstrument;

TEST_CASE("The arena opens its reserve only on request", "[csound][internals]") {
    Arena arena(4096, 4096);
    REQUIRE(arena.valid());
    CHECK(arena.allocate(5000) == nullptr);
    while (arena.allocate(64) != nullptr) {
    }
    CHECK(arena.used() == 4096);
    arena.openReserve();
    void* memory = arena.allocate(64);
    REQUIRE(memory != nullptr);
    CHECK(arena.owns(memory));
    while (arena.allocate(64) != nullptr) {
    }
    CHECK(arena.used() == 8192);
}

TEST_CASE("An instrument with a full arena unloads", "[csound][internals]") {
    // Csound takes new memory when it frees an instance. Without the reserve this stopped the process.
    const Part part = makeTestPart("aL = 0.1\naR = 0.1", "a1 delay aL, 0.1");
    const auto large = CsoundInstrument::create(part, 120.0, 48000.0);
    REQUIRE(large.instrument);
    const std::size_t used = large.instrument->memoryUsed();
    for (const std::size_t free : {0, 64, 128, 256, 1024, 1344, 2048, 65536}) {
        INFO(free << " free bytes");
        auto full = CsoundInstrument::create(part, 120.0, 48000.0, used + free);
        INFO(full.error);
        REQUIRE(full.instrument);
        CHECK(full.instrument->memoryUsed() == used);
        full.instrument.reset();
    }
    CHECK(CsoundInstrument::create(part, 120.0, 48000.0, used - 4096).instrument == nullptr);
}

TEST_CASE("The memory limit grows with the sample rate", "[csound][internals]") {
    CHECK(CsoundInstrument::memoryLimit(44100.0) == std::size_t{64} << 20);
    CHECK(CsoundInstrument::memoryLimit(48000.0) == std::size_t{64} << 20);
    CHECK(CsoundInstrument::memoryLimit(192000.0) == std::size_t{256} << 20);
    // The example with the largest need plays all its voices at each rate.
    const Part& part = example("Grain cloud");
    for (const double sampleRate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const auto instrument = load(part, sampleRate);
        INFO(sampleRate);
        REQUIRE(instrument);
        render(*instrument, std::vector<NoteEvent>(64, NoteEvent{0, 60, 0.7F, 10.0}), 2048, {512},
               startValues(part));
        CHECK_FALSE(instrument->failed());
    }
}

namespace {

/// Uses more than 1 KB of the stack for each level. The sum of the addresses keeps each level on the stack.
int useStack(int levels) { // NOLINT(misc-no-recursion)
    std::array<volatile char, 1024> space{};
    space[static_cast<std::size_t>(levels) % space.size()] = 1;
    int (*volatile next)(int) = &useStack;
    const int below = levels == 0 ? 0 : next(levels - 1);
    return below + space[static_cast<std::size_t>(levels) % space.size()];
}

} // namespace

TEST_CASE("The large stack is larger than the stack of a thread", "[csound][internals]") {
    int levels = 0;
    std::thread([&] { csound::runOnLargeStack([&] { levels = useStack(4000); }); }).join();
    CHECK(levels == 4001);
    CHECK_THROWS_AS(csound::runOnLargeStack([] { throw std::runtime_error("test"); }), std::runtime_error);
}
