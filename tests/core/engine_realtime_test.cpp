// H7: the audio thread does not allocate, free or destroy, also while the control thread changes everything.
#include "AllocationWatch.h"
#include "FakeClock.h"
#include "FakeInstrument.h"
#include "octet/core/Engine.h"
#include "octet/core/Sequencer.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <random>
#include <thread>
#include <vector>

using namespace octet;
using octet::test::AllocationWatch;
using octet::test::FakeClock;
using octet::test::FakeInstrument;
using octet::test::FakeSound;

namespace {

struct AudioResult {
    int blocks = 0;
    bool finite = true;
    float peak = 0.0f;
};

/// Runs the engine as fast as possible, with stops, jumps, loops and tempo changes.
AudioResult runAudio(Engine& engine, const std::atomic<bool>& stop) {
    constexpr int kBlock = 256;
    std::vector<float> left(kBlock), right(kBlock), slotLeft(kBlock), slotRight(kBlock);
    OutputBuffers out;
    out.main = {left.data(), right.data()};
    out.slots[2] = {slotLeft.data(), slotRight.data()};
    Transport transport;
    transport.loopStartBeat = 1.0;
    transport.loopEndBeat = 3.1;
    AudioResult result;
    const AllocationWatch watch;
    while (!stop.load(std::memory_order_relaxed)) {
        const int n = result.blocks++;
        const int samples = 1 + (n * 37) % kBlock;
        transport.playing = n % 1000 < 900;
        transport.looping = n % 3000 < 1500;
        transport.tempo = 100.0 + (n / 50) % 40;
        engine.process(transport, out, samples);
        transport.beat += samples * transport.tempo / 60.0 / 48000.0;
        if (n % 777 == 0)
            transport.beat = n % 16;
        for (int i = 0; i < samples; ++i) {
            result.finite = result.finite && std::isfinite(left[static_cast<std::size_t>(i)]);
            result.peak = std::max({result.peak, std::abs(left[static_cast<std::size_t>(i)]),
                                    std::abs(right[static_cast<std::size_t>(i)])});
        }
    }
    return result;
}

struct Destroyed {
    std::atomic<std::thread::id> audioThread{};
    std::atomic<int> count{0};
    std::atomic<int> onAudioThread{0};
    void add() {
        ++count;
        if (std::this_thread::get_id() == audioThread.load())
            ++onAudioThread;
    }
};

std::shared_ptr<Instrument> makeInstrument(FakeSound sound, Destroyed& destroyed) {
    FakeInstrument::Options options;
    options.sound = sound;
    options.record = false;
    // The instruments need more time than the audio lasts, so the overload protection acts also.
    options.onRender = [](int samples) { FakeClock::moveSeconds(2.0 * samples / 48000.0); };
    options.onDestroyed = [&destroyed] { destroyed.add(); };
    return std::make_shared<FakeInstrument>(options);
}

Engine::Program makeProgram(std::shared_ptr<Instrument> instrument, int seed) {
    Engine::Program program;
    program.instrument = std::move(instrument);
    program.gain = 0.2 + 0.1 * (seed % 5);
    program.pattern.loopBeats = 1.0 + seed % 4;
    for (int i = 0; i < 4 * (1 + seed % 4); ++i)
        program.pattern.events.push_back({i * 0.25, 0.2, 40 + i, 0.7f});
    program.knobs = KnobList(seed % 2 == 0 ? kOldKnobCount : kKnobCount); // F7
    for (Knob& knob : program.knobs)
        knob = {"Cutoff", 100.0, 10000.0, 500.0, 500.0, "Hz", false};
    for (int step = 0; program.knobs.hasPages() && step < 4 * (1 + seed % 4); ++step) {
        Pattern::Change change;
        change.beat = step * 0.25;
        change.values.value.fill(200.0 + step);
        change.values.mask = 0xFFFF;
        program.pattern.changes.push_back(change);
    }
    return program;
}

/// Changes programs, knobs and mix almost without a pause between them. `stops` counts the pauses
/// in which the overload protection stopped an instrument.
int runControl(Engine& engine, Destroyed& destroyed, std::chrono::milliseconds duration, int& stops) {
    constexpr std::array kSounds{FakeSound::tone, FakeSound::constant, FakeSound::nan, FakeSound::silent};
    std::mt19937 random(1);
    std::uniform_int_distribution<int> any(0, 1 << 20);
    std::array<std::shared_ptr<Instrument>, kMaxTracks> last;
    int made = 0;
    bool isProtected = true;
    const auto end = std::chrono::steady_clock::now() + duration;
    while (std::chrono::steady_clock::now() < end) {
        const int slot = any(random) % kMaxTracks;
        auto& instrument = last[static_cast<std::size_t>(slot)];
        const int action = any(random) % 10;
        if (action < 4 || instrument == nullptr) {
            const auto previous = instrument;
            instrument =
                makeInstrument(kSounds[static_cast<std::size_t>(any(random)) % kSounds.size()], destroyed);
            ++made;
            engine.setProgram(slot, makeProgram(instrument, any(random)));
            if (previous != nullptr && action == 0) { // back to the previous version, as in an A/B comparison
                instrument = previous;
                engine.setProgram(slot, makeProgram(instrument, any(random)));
            }
        } else if (action < 8) {
            engine.setProgram(slot, makeProgram(instrument, any(random)));
        } else if (action == 8) {
            if (any(random) % 2 == 0)
                engine.clearProgram(slot);
            else
                engine.releaseSlot(slot);
            instrument.reset();
        }
        if (any(random) % 20000 == 0)
            engine.reset();
        if (any(random) % 5000 == 0) {
            isProtected = any(random) % 4 != 0;
            engine.setOverloadProtection(isProtected);
        }
        if (isProtected &&
            any(random) % 10000 == 0) { // the overload protection needs some blocks without changes
            const auto pauseEnd = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
            bool isStopped = false;
            while (!isStopped && std::chrono::steady_clock::now() < std::min(end, pauseEnd)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                for (int i = 0; i < kMaxTracks; ++i)
                    isStopped = isStopped || engine.stoppedByOverload(i);
            }
            stops += isStopped;
        }
        const auto position = static_cast<float>(any(random) % 1000) / 999.0f;
        engine.setKnob(slot, any(random) % kKnobCount, position);
        engine.setVolume(slot, position);
        engine.setPan(slot, 2.0f * position - 1.0f);
        engine.setMute(slot, any(random) % 4 == 0);
        engine.setSolo(slot, any(random) % 40 == 0);
        engine.takePeak(slot);
        engine.takeMainPeak();
        static_cast<void>(engine.playPosition());
        static_cast<void>(engine.latencySamples());
        if (any(random) % 50 == 0)
            engine.collectGarbage();
    }
    return made;
}

} // namespace

TEST_CASE("The allocation watch sees a deliberate allocation") {
    if (!AllocationWatch::kWorks)
        SKIP("This build has no hook in the system allocator.");
    std::thread([] {
        const AllocationWatch watch;
        void* volatile memory = std::malloc(100);
        memory = std::realloc(memory, 100000);
        std::free(memory);
        memory = std::calloc(10, 10);
        std::free(memory);
        auto* volatile object = new int(1);
        delete object;
    }).join();
    CHECK(AllocationWatch::allocations() >= 4);
    CHECK(AllocationWatch::frees() >= 3);
}

TEST_CASE(
    "The audio thread does not allocate, free or destroy while the control thread changes everything") { // H7
    Destroyed destroyed;
    int made = 0;
    int stops = 0;
    AudioResult result;
    {
        Engine engine(FakeClock::now);
        engine.prepare(48000.0, 256);
        engine.setOverloadProtection(true);
        std::atomic<bool> stop{false};
        std::atomic<bool> started{false};
        std::thread audio([&] {
            destroyed.audioThread = std::this_thread::get_id();
            started = true;
            result = runAudio(engine, stop);
        });
        while (!started)
            std::this_thread::yield();
        made = runControl(engine, destroyed, std::chrono::milliseconds(1500), stops);
        stop = true;
        audio.join();
    }
    INFO("blocks: " << result.blocks << ", instruments: " << made);
    CHECK(result.blocks > 100);
    CHECK(made > 100);
    CHECK(stops > 0);
    CHECK(AllocationWatch::allocations() == 0);
    CHECK(AllocationWatch::frees() == 0);
    CHECK(destroyed.onAudioThread == 0);
    CHECK(destroyed.count == made);
    CHECK(result.finite);
    CHECK(result.peak > 0.0f);
    CHECK(result.peak <= 0.98f);
}

TEST_CASE("The largest patterns and an edit in each block need no memory on the audio thread") { // H7, F6
    // 400 notes with as many repeats as possible, conditions and step values, and a track of one step.
    Part dense;
    dense.pitched = false;
    dense.knobs = KnobList(kKnobCount);
    for (int i = 0; i < 400; ++i)
        dense.notes.push_back({(i % 64) * 0.25, 0.25, i % 128, 0.8});
    for (int step = 0; step < kMaxSteps; ++step) {
        StepSettings settings;
        settings.step = step;
        settings.shift = step % 2 == 0 ? 0.5 : -0.5;
        settings.retrig = Retrig{RetrigRate::r64t, kMaxSteps, 1.0};
        settings.condition = StepCondition{};
        settings.values.fill(step * 0.01);
        dense.stepSettings.push_back(settings);
    }
    Part shortest = dense;
    shortest.steps = 1;
    REQUIRE(buildPattern(dense, {}, 4).events.size() == static_cast<std::size_t>(kMaxPatternEvents));
    REQUIRE(buildPattern(dense, {}, 4).changes.size() == static_cast<std::size_t>(kMaxSteps));
    REQUIRE(buildPattern(shortest, {}, 4).loopBeats == 0.25);
    REQUIRE(buildPattern(shortest, {}, 4).changes.size() == 1);

    FakeInstrument::Options options;
    options.record = false;
    const std::array instruments{std::make_shared<FakeInstrument>(options),
                                 std::make_shared<FakeInstrument>(options)};
    Engine engine(FakeClock::now);
    engine.prepare(48000.0, 512);
    std::vector<float> left(512), right(512);
    OutputBuffers out;
    out.main = {left.data(), right.data()};
    Transport transport;
    transport.playing = true;
    float peak = 0.0f;
    int calls = 0; // of the system allocator
    for (int block = 0; block < 200; ++block) {
        for (int slot = 0; slot < 2; ++slot) {
            Engine::Program program;
            program.instrument = instruments[static_cast<std::size_t>(slot)];
            program.pattern = buildPattern(slot == 0 ? dense : shortest, {}, 4);
            engine.setProgram(slot, std::move(program));
        }
        std::thread([&] {
            const AllocationWatch watch;
            engine.process(transport, out, 512);
        }).join();
        calls += AllocationWatch::calls();
        transport.beat += 512 * 2.0 / 48000.0;
        peak = std::max(peak, *std::max_element(left.begin(), left.end()));
        engine.collectGarbage();
    }
    CHECK(calls == 0);
    CHECK(peak > 0.0f);
}
