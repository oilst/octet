#include "FakeClock.h"
#include "FakeInstrument.h"
#include "octet/core/Engine.h"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cfloat>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <tuple>
#include <vector>

using namespace octet;
using Catch::Approx;
using octet::test::FakeClock;
using octet::test::FakeInstrument;
using octet::test::FakeSound;

namespace {

constexpr double kRate = 48000.0;
constexpr int kMaxBlock = 512;
constexpr int kSecond = 48000;
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

struct Audio {
    std::vector<float> left, right;
    explicit Audio(int samples = 0)
        : left(static_cast<std::size_t>(samples), 9.0f), right(static_cast<std::size_t>(samples), 9.0f) {}
    StereoBuffer at(int sample) { return {left.data() + sample, right.data() + sample}; }
    float peak(int from = 0) const {
        float highest = 0.0f;
        for (std::size_t i = static_cast<std::size_t>(from); i < left.size(); ++i)
            highest = std::max({highest, std::abs(left[i]), std::abs(right[i])});
        return highest;
    }
    bool operator==(const Audio&) const = default;
};

/// A host that calculates the position of each block again from its sample count.
struct Host {
    explicit Host(Engine& e) : engine(e) {}

    Transport transport() const {
        Transport t;
        t.playing = playing;
        t.tempo = tempo;
        t.beat = startBeat + static_cast<double>(sample) * tempo / (60.0 * sampleRate);
        t.looping = looping;
        t.loopStartBeat = loopStart;
        t.loopEndBeat = loopEnd;
        while (looping && t.beat >= loopEnd - 1e-9)
            t.beat -= loopEnd - loopStart;
        return t;
    }
    void moveTo(double beat) {
        startBeat = beat;
        sample = 0;
    }
    /// Changes the tempo at the current position.
    void setTempo(double newTempo) {
        moveTo(transport().beat);
        tempo = newTempo;
    }
    double samplesPerBeat() const { return sampleRate * 60.0 / tempo; }

    void run(int samples, const std::function<int()>& nextBlock) {
        const int start = static_cast<int>(main.left.size());
        const auto grow = [&](std::vector<float>& channel) {
            channel.resize(static_cast<std::size_t>(start + samples), 9.0f);
        };
        for (Audio* audio : {&main, &slot0, &slot1}) {
            grow(audio->left);
            grow(audio->right);
        }
        for (int done = 0; done < samples;) {
            const int block = std::min(nextBlock(), samples - done);
            OutputBuffers out;
            out.main = main.at(start + done);
            out.slots[0] = slot0.at(start + done);
            out.slots[1] = slot1.at(start + done);
            engine.process(transport(), out, block);
            if (playing)
                sample += block;
            done += block;
        }
    }
    void run(int samples, int block = kMaxBlock) {
        run(samples, [block] { return block; });
    }
    void runBeats(double beats, int block = kMaxBlock) {
        run(static_cast<int>(std::lround(beats * samplesPerBeat())), block);
    }

    Engine& engine;
    double sampleRate = kRate;
    bool playing = true;
    double tempo = 120.0;
    double startBeat = 0.0;
    std::int64_t sample = 0;
    bool looping = false;
    double loopStart = 0.0;
    double loopEnd = 0.0;
    Audio main, slot0, slot1;
};

Pattern makePattern(double loopBeats, const std::vector<std::pair<double, int>>& notes,
                    double duration = 0.25) {
    Pattern pattern;
    pattern.loopBeats = loopBeats;
    for (const auto& [beat, pitch] : notes)
        pattern.events.push_back({beat, duration, pitch, 0.8f});
    return pattern;
}

/// One note on each beat of the loop. The pitch is the number of the beat.
Pattern beatPattern(int beats) {
    std::vector<std::pair<double, int>> notes;
    for (int beat = 0; beat < beats; ++beat)
        notes.push_back({beat, beat});
    return makePattern(beats, notes);
}

Engine::Program makeProgram(std::shared_ptr<Instrument> instrument, Pattern pattern = {}, double gain = 1.0) {
    Engine::Program program;
    program.instrument = std::move(instrument);
    program.pattern = std::move(pattern);
    program.gain = gain;
    return program;
}

std::shared_ptr<FakeInstrument> makeFake(FakeSound sound, float level = 0.5f, double decaySeconds = 0.2) {
    FakeInstrument::Options options;
    options.sound = sound;
    options.level = level;
    options.decaySeconds = decaySeconds;
    return std::make_shared<FakeInstrument>(options);
}

std::vector<std::int64_t> samplesOf(const FakeInstrument& instrument) {
    std::vector<std::int64_t> samples;
    for (const auto& note : instrument.heard())
        samples.push_back(note.sample);
    return samples;
}

std::vector<int> pitchesOf(const FakeInstrument& instrument) {
    std::vector<int> pitches;
    for (const auto& note : instrument.heard())
        pitches.push_back(note.pitch);
    return pitches;
}

/// Largest difference between adjacent samples.
float largestStep(const std::vector<float>& signal, int from = 1) {
    float largest = 0.0f;
    for (std::size_t i = static_cast<std::size_t>(from); i < signal.size(); ++i)
        largest = std::max(largest, std::abs(signal[i] - signal[i - 1]));
    return largest;
}

/// Counts the destroyed instruments.
struct DestroyCounter {
    int count = 0;
    std::shared_ptr<FakeInstrument> make(FakeSound sound, float level = 0.5f, double decaySeconds = 0.2) {
        FakeInstrument::Options options;
        options.sound = sound;
        options.level = level;
        options.decaySeconds = decaySeconds;
        options.onDestroyed = [this] { ++count; };
        return std::make_shared<FakeInstrument>(options);
    }
};

} // namespace

// --- time ---

TEST_CASE("The output is the same for each block size") { // H3, C9
    const double tempo = GENERATE(60.0, 97.3, 120.0, 180.0);
    const double sampleRate = GENERATE(44100.0, 48000.0);
    CAPTURE(tempo, sampleRate);

    const auto render = [&](const std::function<int()>& nextBlock) {
        Engine engine;
        engine.prepare(sampleRate, kMaxBlock);
        const auto pattern = makePattern(
            16.0, {{0.0, 40}, {1.0 / 3.0, 45}, {0.75, 47}, {2.6180339, 52}, {7.99999, 55}, {15.75, 59}}, 0.3);
        engine.setProgram(0, makeProgram(makeFake(FakeSound::tone), pattern, 1.2));
        engine.setProgram(1, makeProgram(makeFake(FakeSound::tone, 0.9f, 1.0), beatPattern(4), 0.7));
        engine.setPan(1, 0.4f);
        Host host(engine);
        host.sampleRate = sampleRate;
        host.tempo = tempo;
        host.startBeat = 4.0;
        // 30 bars. The controls change between two bars.
        host.run(static_cast<int>(host.samplesPerBeat() * 40), nextBlock);
        engine.setVolume(0, 0.3f);
        engine.setKnob(0, 0, 0.9f);
        engine.setProgram(1, makeProgram(makeFake(FakeSound::tone, 0.5f), beatPattern(3)));
        host.run(static_cast<int>(host.samplesPerBeat() * 80), nextBlock);
        return std::array{host.main, host.slot0, host.slot1};
    };

    const auto expected = render([] { return 512; });
    CHECK(expected[0].peak() > 0.1f);
    CHECK((render([] { return 64; }) == expected));
    CHECK((render([] { return 17; }) == expected));
    CHECK((render([] { return 3000; }) == expected)); // the engine divides a block above maxBlockSize
    std::mt19937 random(3);
    std::uniform_int_distribution<int> anySize(0, 512);
    CHECK((render([&] { return anySize(random); }) == expected));
    if (tempo == 97.3)
        CHECK((render([] { return 1; }) == expected));
}

TEST_CASE("The output is the same for each block size through loop, tempo change, stop and start") {
    const auto render = [](const std::function<int()>& nextBlock) {
        Engine engine;
        engine.prepare(44100.0, kMaxBlock);
        engine.setProgram(0, makeProgram(makeFake(FakeSound::tone), beatPattern(16)));
        Host host(engine);
        host.sampleRate = 44100.0;
        host.looping = true;
        host.loopStart = 1.0;
        host.loopEnd = 3.25; // not a full number of samples at 111 BPM
        host.tempo = 111.0;
        host.run(4 * 44100, nextBlock);
        host.setTempo(147.0);
        host.run(3 * 44100, nextBlock);
        host.playing = false;
        host.run(5 * 44100, nextBlock); // the instrument sleeps after 3 seconds
        host.playing = true;
        host.run(3 * 44100, nextBlock);
        return host.main;
    };
    const auto expected = render([] { return 512; });
    CHECK((render([] { return 1; }) == expected));
    CHECK((render([] { return 17; }) == expected));
    CHECK((render([] { return 64; }) == expected));
    std::mt19937 random(5);
    std::uniform_int_distribution<int> anySize(1, 512);
    CHECK((render([&] { return anySize(random); }) == expected));
}

TEST_CASE("Start at bar 3 plays bar 3 of the pattern") { // H2
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(16)));
    Host host(engine);
    host.moveTo(8.0);
    host.runBeats(2.0);
    CHECK(pitchesOf(*fake) == std::vector<int>{8, 9});
    CHECK(samplesOf(*fake) == std::vector<std::int64_t>{0, 24000});
    CHECK(host.slot0.left[32] == Approx(0.8f)); // after the latency of the instrument
}

TEST_CASE("A part repeats its own length, and a short session cuts it") { // T6
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    Part part;
    part.pitched = false;
    part.bars = 2;
    part.steps = 32;
    part.notes = {{0.0, 0.25, 1, 0.8}, {4.0, 0.25, 2, 0.8}};
    const auto repeats = makeFake(FakeSound::impulse);
    const auto cut = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(repeats, buildPattern(part, {}, 4)));
    engine.setProgram(1, makeProgram(cut, buildPattern(part, {}, 1)));
    Host host(engine);
    host.runBeats(16.0);
    CHECK(pitchesOf(*repeats) == std::vector<int>{1, 2, 1, 2});
    CHECK(pitchesOf(*cut) == std::vector<int>{1, 1, 1, 1});
}

TEST_CASE("The host loop wraps inside a block at the exact sample") { // H1
    const int block = GENERATE(64, 500, 512);
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(16)));
    Host host(engine);
    host.looping = true;
    host.loopStart = 4.0;
    host.loopEnd = 6.0;
    host.moveTo(4.0);
    host.runBeats(6.0, block);
    CHECK(samplesOf(*fake) == std::vector<std::int64_t>{0, 24000, 48000, 72000, 96000, 120000});
    CHECK(pitchesOf(*fake) == std::vector<int>{4, 5, 4, 5, 4, 5});
    CHECK(fake->releases() == std::vector<std::int64_t>{48000, 96000});
}

TEST_CASE("The end of the host loop does not stop a note that a shift moved before its step (F6)") { // H1
    // 48 steps in the host loop. The track has 16 steps, and step 0 starts half a step early.
    const int block = GENERATE(64, 500, 512);
    CAPTURE(block);
    Part part;
    part.pitched = false;
    part.bars = 1;
    part.steps = 16;
    part.notes = {{0.0, 0.25, 1, 0.8}, {2.0, 0.25, 2, 0.8}};
    StepSettings early;
    early.shift = -0.5;
    part.stepSettings = {early};
    double loopStart = 4.0;
    double loopEnd = 16.0;
    bool plays = true;
    SECTION("full cycles of the track") {}
    SECTION("the host rounds the loop to samples") {
        loopEnd += 0.7 / 24000.0;
    }
    SECTION("full cycles that start in the middle of the track") {
        loopStart = 2.0;
        loopEnd = 6.0;
        part.stepSettings[0].step = 8;
    }
    SECTION("the loop ends in the middle of the track") {
        loopEnd = 6.0;
        plays = false;
    }
    SECTION("no note is early") {
        part.stepSettings[0].shift = 0.5;
        plays = false;
    }
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, buildPattern(part, {}, 4)));
    Host host(engine);
    host.looping = true;
    host.loopStart = loopStart;
    host.loopEnd = loopEnd;
    host.moveTo(loopStart);
    const double length = loopEnd - loopStart;
    host.runBeats(2.0 * length + 1.0, block);
    CHECK(fake->releases().size() == (plays ? 0U : 2U));
    if (plays) { // the early note is there in each pass, just before the wrap
        const auto wrap = std::llround(length * 24000.0);
        const auto samples = samplesOf(*fake);
        for (const std::int64_t pass : {1, 2})
            CHECK(std::ranges::any_of(samples, [&](std::int64_t sample) {
                return std::abs(sample - (pass * wrap - 3000)) <= 1;
            }));
    }
    // A stop and a jump release the notes as before.
    const auto releases = fake->releases().size();
    host.moveTo(loopStart + 1.5);
    host.run(512);
    CHECK(fake->releases().size() == releases + 1);
    host.playing = false;
    host.run(512);
    CHECK(fake->releases().size() == releases + 2);
}

TEST_CASE("A host that divides its block at the loop end gives the same output") { // H1
    const auto render = [](bool divide) {
        Engine engine;
        engine.prepare(kRate, kMaxBlock);
        engine.setProgram(0, makeProgram(makeFake(FakeSound::tone), beatPattern(4)));
        Host host(engine);
        host.looping = true;
        host.loopEnd = 1.0; // 24000 samples
        int position = 0;
        host.run(100000, [&] {
            const int block = divide ? std::min(512, 24000 - position % 24000) : 512;
            position += block;
            return block;
        });
        return host.main;
    };
    CHECK((render(true) == render(false)));
}

TEST_CASE("A block can contain several repeats of a very short host loop") {
    Engine engine;
    engine.prepare(kRate, 4096);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(4)));
    Host host(engine);
    host.looping = true;
    host.loopStart = 1.0;
    host.loopEnd = 1.0 + 1000.0 / 24000.0;
    host.moveTo(1.0);
    host.run(8192, 4096);
    REQUIRE(fake->heard().size() == 9);
    for (std::size_t i = 0; i < 9; ++i)
        CHECK(fake->heard()[i].sample == static_cast<std::int64_t>(i) * 1000);
}

TEST_CASE("A position jump releases the notes and continues on the grid") { // H1
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(16)));
    Host host(engine);
    host.run(512 * 10);
    host.moveTo(9.5);
    host.run(512 * 60);
    CHECK(pitchesOf(*fake) == std::vector<int>{0, 10});
    CHECK(samplesOf(*fake) == std::vector<std::int64_t>{0, 5120 + 12000});
    CHECK(fake->releases() == std::vector<std::int64_t>{5120});
}

TEST_CASE("Rounding of the host position is not a jump") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(16)));
    Transport transport;
    transport.playing = true;
    std::mt19937 random(9);
    std::uniform_real_distribution<double> error(-0.3, 0.3); // samples
    for (int block = 0; block < 2000; ++block) {
        transport.beat = (block * 480 + error(random)) / 24000.0;
        engine.process(transport, {}, 480);
    }
    CHECK(fake->releases().empty());
    REQUIRE(fake->heard().size() == 40);
    for (std::size_t i = 0; i < 40; ++i)
        CHECK(std::abs(fake->heard()[i].sample - static_cast<std::int64_t>(i) * 24000) <= 1);
}

TEST_CASE("A host clock that is slightly fast causes no jump and loses no note") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(16)));
    const double speed = GENERATE(1.0002, 0.9998); // 0.1 sample in each block
    Transport transport;
    transport.playing = true;
    for (int block = 0; block < 5000; ++block) {
        transport.beat = block * 480 * speed / 24000.0;
        engine.process(transport, {}, 480);
    }
    CHECK(fake->releases().empty());
    REQUIRE(fake->heard().size() == (speed > 1.0 ? 101 : 100)); // 100.02 or 99.98 beats
    for (std::size_t i = 0; i < fake->heard().size(); ++i) {
        CHECK(fake->heard()[i].pitch == static_cast<int>(i % 16));
        CHECK(std::abs(static_cast<double>(fake->heard()[i].sample) -
                       static_cast<double>(i) * 24000.0 / speed) <= 2.0);
    }
}

TEST_CASE("A tempo change inside a step moves the next note") { // T3
    Engine engine;
    engine.prepare(kRate, 100);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, makePattern(4.0, {{0.0, 1}, {0.25, 2}, {0.5, 3}})));
    Host host(engine);
    host.run(3000, 100); // half of the first step: 6000 samples at 120 BPM
    host.setTempo(60.0);
    host.run(20000, 100);
    CHECK(samplesOf(*fake) == std::vector<std::int64_t>{0, 3000 + 6000, 3000 + 6000 + 12000});
    CHECK(fake->releases().empty());
    CHECK(fake->heard()[0].durationSeconds == Approx(0.125));
    CHECK(fake->heard()[1].durationSeconds == Approx(0.25));
    CHECK(fake->lastTempo() == 60.0);
}

TEST_CASE("A tempo ramp of the host causes no jump and loses no note") { // H1
    // The host changes the tempo at each sample, but gives only the value at the start of the block.
    const bool faster = GENERATE(true, false);
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(
        0, makeProgram(fake, makePattern(4.0, {{0.0, 0}, {0.25, 1}, {0.5, 2}, {0.75, 3}, {1.0, 4}})));
    Transport transport;
    transport.playing = true;
    transport.tempo = faster ? 70.0 : 170.0;
    double beat = 0.0;
    for (int block = 0; block < 300; ++block) {
        transport.beat = beat;
        engine.process(transport, {}, 512);
        for (int i = 0; i < 512; ++i) {
            beat += transport.tempo / 60.0 / kRate;
            transport.tempo += faster ? 0.0006 : -0.0006;
        }
    }
    CHECK(fake->releases().empty());
    const auto pitches = pitchesOf(*fake);
    REQUIRE(pitches.size() >= 5);
    for (std::size_t i = 0; i < pitches.size(); ++i)
        CHECK(pitches[i] == static_cast<int>(i % 5));
    CHECK(static_cast<int>(pitches.size()) == static_cast<int>(beat / 4.0) * 5 + 5);
}

TEST_CASE("Invalid host data does not stop the engine") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(4)));
    Host host(engine);
    host.run(480 * 10, 480);

    std::vector<Transport> invalid(6, host.transport());
    invalid[0].tempo = 0.0;
    invalid[1].tempo = kNan;
    invalid[2].tempo = -120.0;
    invalid[3].beat = kNan;
    invalid[4].looping = true;
    invalid[4].loopStartBeat = 3.0;
    invalid[4].loopEndBeat = 0.21;
    invalid[5].looping = true;
    invalid[5].loopEndBeat = kNan;
    for (std::size_t i = 0; i < invalid.size(); ++i) {
        if (i != 3)
            invalid[i].beat = host.transport().beat;
        Audio audio(480);
        OutputBuffers out;
        out.main = audio.at(0);
        engine.process(invalid[i], out, 480);
        CHECK(audio.peak() <= 1.0f);
        host.sample += 480;
    }
    host.run(480 * 100, 480);
    CHECK(fake->releases().empty());
    CHECK(samplesOf(*fake) == std::vector<std::int64_t>{0, 24000, 48000});
}

TEST_CASE("Stop releases the notes and starts no new ones; effects continue") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::constant, 0.3f);
    engine.setProgram(0, makeProgram(fake, beatPattern(4)));
    Host host(engine);
    CHECK(engine.playPosition() < 0.0);
    host.run(5120);
    CHECK(engine.playPosition() == Approx(4608.0 / 24000.0));
    host.playing = false;
    host.run(kSecond);
    CHECK(fake->heard().size() == 1);
    CHECK(fake->releases() == std::vector<std::int64_t>{5120});
    CHECK(engine.playPosition() < 0.0);
    CHECK(host.slot0.left.back() == Approx(0.3f));
}

TEST_CASE("A silent instrument sleeps while stopped and starts again without delay") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(4)));
    Host host(engine);
    host.playing = false;
    host.run(10 * kSecond);
    const auto rendered = fake->renderedSamples();
    CHECK(rendered == 3 * kSecond);
    host.run(kSecond);
    CHECK(fake->renderedSamples() == rendered);

    host.playing = true;
    const auto start = host.slot0.left.size();
    host.run(512);
    CHECK(fake->heard().front().sample == rendered);
    CHECK(host.slot0.left[start + 32] == Approx(0.8f));
}

TEST_CASE("A note that starts just before the stop does not wait for the next start") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::impulse), makePattern(16.0, {{8.0, 60}})));
    Host host(engine);
    host.run(8 * 24000 + 1, 64); // silent for 4 seconds, then the note event in the last sample
    host.playing = false;
    const auto stop = host.slot0.left.size();
    host.run(64);
    CHECK(host.slot0.left[stop + 31] == Approx(0.8f));
}

// --- programs ---

TEST_CASE("Without a program the outputs are silent") {
    Engine engine;
    CHECK(engine.latencySamples() == 32);
    Host host(engine);
    host.run(100); // before prepare
    engine.prepare(kRate, kMaxBlock);
    host.run(1000);
    CHECK(host.main.peak() == 0.0f);
    CHECK(host.slot0.peak() == 0.0f);
}

TEST_CASE("The latency is the highest one of the programs") {
    Engine engine;
    FakeInstrument::Options options;
    options.latency = 64;
    engine.setProgram(3, makeProgram(std::make_shared<FakeInstrument>(options)));
    CHECK(engine.latencySamples() == 64);
    engine.clearProgram(3);
    CHECK(engine.latencySamples() == 32);
    options.latency = 0;
    engine.setProgram(3, makeProgram(std::make_shared<FakeInstrument>(options)));
    CHECK(engine.latencySamples() == 0);
}

TEST_CASE("Slots outside the range have no effect") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    for (int slot : {-1, kMaxTracks}) {
        engine.setProgram(slot, makeProgram(makeFake(FakeSound::constant)));
        engine.clearProgram(slot);
        engine.releaseSlot(slot);
        CHECK_FALSE(engine.stoppedByOverload(slot));
        engine.setVolume(slot, 1.0f);
        engine.setPan(slot, 1.0f);
        engine.setMute(slot, true);
        engine.setSolo(slot, true);
        engine.setKnob(slot, 0, 1.0f);
        CHECK(engine.takePeak(slot) == 0.0f);
    }
    engine.setKnob(0, -1, 1.0f);
    engine.setKnob(0, kKnobCount, 1.0f);
    Host host(engine);
    host.run(512);
    CHECK(host.main.peak() == 0.0f);
}

TEST_CASE("A new pattern for the same instrument plays without a break") {
    DestroyCounter counter; // the engine uses it in its destructor
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    auto fake = counter.make(FakeSound::constant, 0.4f);
    engine.setProgram(0, makeProgram(fake, beatPattern(4)));
    Host host(engine);
    host.run(5120);
    for (int i = 0; i < 20; ++i) {
        engine.setProgram(0, makeProgram(fake, makePattern(4.0, {{0.0, 1}, {0.5, 60 + i}})));
        host.run(512);
        engine.collectGarbage();
    }
    CHECK(fake->renderedSamples() == 5120 + 20 * 512); // one time for each block
    CHECK(fake->releases().empty());
    CHECK(largestStep(host.slot0.left) < 1e-6f);
    CHECK(pitchesOf(*fake) == std::vector<int>{0, 73}); // 0.5 beats is in the 24th block
    CHECK(counter.count == 0);
}

TEST_CASE("A new gain for the same instrument moves smoothly") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::constant, 0.4f);
    engine.setProgram(0, makeProgram(fake, {}, 1.0));
    Host host(engine);
    host.run(512);
    engine.setProgram(0, makeProgram(fake, {}, 0.5));
    host.run(2048);
    CHECK(host.slot0.left[511] == Approx(0.4f));
    CHECK(host.slot0.left.back() == Approx(0.2f));
    CHECK(largestStep(host.slot0.left) < 0.001f);
}

TEST_CASE("A replaced instrument rings out and is then destroyed on the control thread") { // B5, B8
    DestroyCounter counter; // the engine uses it in its destructor
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    auto old = counter.make(FakeSound::tone, 0.5f, 1.0);
    const FakeInstrument* oldView = old.get();
    engine.setProgram(0, makeProgram(std::move(old), makePattern(16.0, {{0.0, 60}}, 8.0)));
    Host host(engine);
    host.run(5120);
    const auto next = makeFake(FakeSound::silent);
    engine.setProgram(0, makeProgram(next, beatPattern(4)));
    host.run(512);
    CHECK(oldView->releases() == std::vector<std::int64_t>{5120});
    CHECK(oldView->heard().size() == 1);
    CHECK(host.slot0.peak(5120) > 0.01f); // the release still sounds
    CHECK(next->renderedSamples() == 512);

    host.run(2 * kSecond);
    CHECK(host.slot0.left.back() == 0.0f);
    CHECK(counter.count == 0);
    engine.collectGarbage();
    CHECK(counter.count == 1);
}

TEST_CASE("A cleared instrument rings out for 8 seconds at most, without a click") {
    DestroyCounter counter; // the engine uses it in its destructor
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(counter.make(FakeSound::constant, 0.4f)));
    Host host(engine);
    host.run(512);
    engine.clearProgram(0);
    host.run(8 * kSecond - 512);
    engine.collectGarbage();
    CHECK(host.slot0.left.back() == Approx(0.4f));
    CHECK(counter.count == 0);
    host.run(kSecond / 10);
    engine.collectGarbage();
    CHECK(host.slot0.left.back() == 0.0f);
    CHECK(counter.count == 1);
    CHECK(largestStep(host.slot0.left) < 0.002f);
}

TEST_CASE("The tail keeps its knob values and its gain") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto old = makeFake(FakeSound::constant, 0.4f);
    engine.setKnob(0, 0, 0.25f);
    engine.setProgram(0, makeProgram(old, {}, 0.5));
    Host host(engine);
    host.run(1024); // the second block uses the position of setKnob
    engine.setProgram(0, makeProgram(makeFake(FakeSound::silent), {}, 2.0));
    engine.setKnob(0, 0, 0.75f);
    host.run(4096);
    CHECK(old->lastKnobs()[0] == Approx(0.25));
    CHECK(host.slot0.left.back() == Approx(0.2f));
}

TEST_CASE("At most three tails sound; the oldest fades out") {
    DestroyCounter counter; // the engine uses it in its destructor
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    Host host(engine);
    for (float level : {0.01f, 0.02f, 0.04f, 0.08f, 0.16f}) {
        engine.setProgram(0, makeProgram(counter.make(FakeSound::constant, level)));
        host.run(1024);
        engine.collectGarbage();
    }
    CHECK(counter.count == 1);
    CHECK(host.slot0.left.back() == Approx(0.02f + 0.04f + 0.08f + 0.16f));
    // Only the start of a new instrument is a step.
    CHECK(largestStep(host.slot0.left, 4097) < 0.001f);
}

TEST_CASE("Very fast program changes lose no program") {
    DestroyCounter counter;
    {
        Engine engine;
        engine.prepare(kRate, kMaxBlock);
        Host host(engine);
        for (int i = 0; i < 500; ++i) { // the queue has less space than this
            engine.setProgram(0, makeProgram(counter.make(FakeSound::constant, 0.01f)));
            host.run(100, 100);
        }
        for (int i = 0; i < 20; ++i) { // the engine returns the programs that did not fit in the queue
            host.run(kMaxBlock);
            engine.collectGarbage();
        }
        CHECK(counter.count == 496); // the current one and three tails remain
    }
    CHECK(counter.count == 500);
}

TEST_CASE("Many programs without collectGarbage do not get lost") {
    DestroyCounter counter;
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    Host host(engine);
    for (int i = 0; i < 300; ++i) {
        engine.setProgram(0, makeProgram(counter.make(FakeSound::silent)));
        host.run(kMaxBlock);
    }
    CHECK(counter.count == 0);
    for (int i = 0; i < 10; ++i) {
        engine.collectGarbage();
        host.run(kMaxBlock);
    }
    CHECK(counter.count >= 290);
}

TEST_CASE("A program that the audio thread did not take is destroyed by the next one") {
    DestroyCounter counter;
    Engine engine;
    engine.setProgram(0, makeProgram(counter.make(FakeSound::constant)));
    CHECK(counter.count == 0);
    engine.setProgram(0, makeProgram(counter.make(FakeSound::constant)));
    CHECK(counter.count == 1);
    engine.clearProgram(0);
    CHECK(counter.count == 2);
}

TEST_CASE("An instrument that rings out can become the current one again") { // G9
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto a = makeFake(FakeSound::constant, 0.2f);
    const auto b = makeFake(FakeSound::silent);
    engine.setProgram(0, makeProgram(a, beatPattern(4)));
    Host host(engine);
    host.run(512);
    engine.setProgram(0, makeProgram(b, beatPattern(4)));
    host.run(512);
    engine.setProgram(0, makeProgram(a, beatPattern(4)));
    host.run(30 * kSecond);
    CHECK(a->renderedSamples() == 1024 + 30 * kSecond); // one time for each sample
    CHECK(host.slot0.left.back() == Approx(0.2f));      // not removed after 8 seconds
    CHECK(largestStep(host.slot0.left) < 1e-6f);
}

TEST_CASE("prepare keeps the programs and accepts new settings") {
    Engine engine;
    engine.prepare(kRate, 64);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(4)));
    Host host(engine);
    host.run(4800, 64);
    engine.prepare(96000.0, 1024);
    CHECK(engine.playPosition() < 0.0);
    CHECK(engine.takePeak(0) == 0.0f);
    host.sampleRate = 96000.0;
    host.moveTo(0.0);
    host.run(96000, 1024);
    CHECK(samplesOf(*fake) == std::vector<std::int64_t>{0, 4800, 4800 + 48000});
}

TEST_CASE("A new scale moves the notes while the instrument plays") { // T4
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    Part part;
    part.bars = 1;
    part.steps = 16;
    part.notes = {{0.0, 0.25, 63, 0.8}};
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, buildPattern(part, {0, ScaleType::minor}, 1)));
    Host host(engine);
    host.runBeats(3.0);
    engine.setProgram(0, makeProgram(fake, buildPattern(part, {0, ScaleType::major}, 1)));
    host.runBeats(3.0);
    CHECK(pitchesOf(*fake) == std::vector<int>{63, 64});
    CHECK(fake->releases().empty());
}

// --- mix ---

TEST_CASE("Mute and solo follow the truth table") { // T9
    const bool mute0 = GENERATE(false, true);
    const bool solo0 = GENERATE(false, true);
    const bool mute1 = GENERATE(false, true);
    const bool solo1 = GENERATE(false, true);
    CAPTURE(mute0, solo0, mute1, solo1);
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    for (int slot : {0, 1})
        engine.setProgram(slot, makeProgram(makeFake(FakeSound::constant, 0.1f)));
    engine.setMute(0, mute0);
    engine.setSolo(0, solo0);
    engine.setMute(1, mute1);
    engine.setSolo(1, solo1);
    Host host(engine);
    host.run(512);
    const bool anySolo = solo0 || solo1;
    const float expected0 = !mute0 && (!anySolo || solo0) ? 0.1f : 0.0f;
    const float expected1 = !mute1 && (!anySolo || solo1) ? 0.1f : 0.0f;
    CHECK(host.slot0.peak() == Approx(expected0));
    CHECK(host.slot1.peak() == Approx(expected1));
    CHECK(host.main.peak() == Approx(0.8f * (expected0 + expected1)));
}

TEST_CASE("A muted track continues to play without sound") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::constant, 0.1f);
    engine.setProgram(0, makeProgram(fake, beatPattern(4)));
    engine.setMute(0, true);
    Host host(engine);
    host.runBeats(3.0);
    CHECK(host.main.peak() == 0.0f);
    CHECK(fake->heard().size() == 3);
}

TEST_CASE("The level is volume times 1.25 times gain, with an equal-power pan") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.2f), {}, 1.5));
    engine.setVolume(0, 0.4f);
    Host host(engine);
    const auto lastFrame = [&] {
        host.run(4096);
        return std::pair{host.slot0.left.back(), host.slot0.right.back()};
    };
    const float centre = 0.2f * 0.4f * 1.25f * 1.5f;
    auto [left, right] = lastFrame();
    CHECK(left == Approx(centre));
    CHECK(right == Approx(centre));

    engine.setPan(0, -1.0f);
    std::tie(left, right) = lastFrame();
    CHECK(left == Approx(centre * std::sqrt(2.0f)));
    CHECK(right == 0.0f);

    engine.setPan(0, 0.5f);
    std::tie(left, right) = lastFrame();
    CHECK(left < right);
    CHECK(left * left + right * right == Approx(2.0f * centre * centre));

    engine.setPan(0, 7.0f); // limited to 1
    std::tie(left, right) = lastFrame();
    CHECK(left == 0.0f);
    engine.setPan(0, 0.0f);
    engine.setVolume(0, std::numeric_limits<float>::quiet_NaN()); // ignored
    std::tie(left, right) = lastFrame();
    CHECK(left == Approx(centre));
}

TEST_CASE("Level changes take about 20 ms and have no steps") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 1.0f)));
    Host host(engine);
    host.run(512);
    CHECK(host.slot0.left.front() == Approx(1.0f)); // no fade-in at the start
    engine.setMute(0, true);
    host.run(2048);
    CHECK(largestStep(host.slot0.left) <= 1.1f / 960.0f);
    CHECK(host.slot0.left[512 + 480] == Approx(0.5f).margin(0.01));
    CHECK(host.slot0.left[512 + 960] == 0.0f);
}

TEST_CASE("The slot output does not go above full scale") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, -30.0f), {}, 2.0));
    Host host(engine);
    host.run(512);
    CHECK(host.slot0.peak() == 1.0f);
    CHECK(host.slot0.left.back() == -1.0f);
}

TEST_CASE("The slot limiter turns a hot sound down and keeps its waveform") { // G8
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const Pattern longNote = makePattern(16.0, {{0.0, 69}}, 8.0);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::tone, 0.5f, 100.0), longNote, 40.0));
    Host host(engine);
    host.run(kSecond / 2);
    const auto& audio = host.slot0.left;
    const auto high = std::count_if(audio.end() - kSecond / 4, audio.end(), [](float x) { return x > 0.9f; });
    CHECK(host.slot0.peak() <= 1.0f);
    CHECK(host.slot0.peak() > 0.99f);
    // A triangle wave is above 90 percent for 5 percent of the time. With hard clipping it is almost half.
    CHECK(high > 0);
    CHECK(high < kSecond / 4 / 10);
}

TEST_CASE("NaN and infinite samples become silence and do not change other tracks") {
    const FakeSound sound = GENERATE(FakeSound::nan, FakeSound::infinity);
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(sound)));
    engine.setProgram(1, makeProgram(makeFake(FakeSound::constant, 0.25f)));
    Host host(engine);
    host.run(2048);
    CHECK(host.slot0.peak() == 0.0f);
    CHECK(host.main.peak() == Approx(0.2f));
    CHECK(host.main.left.back() == Approx(0.2f));
    engine.clearProgram(0);
    host.run(2 * kSecond);
    CHECK(host.main.left.back() == Approx(0.2f));
}

TEST_CASE("An invalid gain gives silence") {
    const double gain = GENERATE(kNan, -1.0, std::numeric_limits<double>::infinity());
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant), {}, gain));
    Host host(engine);
    host.run(512);
    CHECK(host.main.peak() == 0.0f);
}

TEST_CASE("The main output stays below full scale and the limiter recovers") { // Q7
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    for (int slot = 0; slot < kMaxTracks; ++slot)
        engine.setProgram(slot, makeProgram(makeFake(FakeSound::constant, slot == 0 ? 0.5f : 1.0f)));
    for (int slot = 1; slot < kMaxTracks; ++slot)
        engine.setPan(slot, -1.0f);
    Host host(engine);
    host.run(4800);
    CHECK(host.main.peak() <= 0.98f);
    CHECK(host.main.left.back() == Approx(0.98f));
    // The same gain for both channels: slot 0 is 0.5, and 15 slots at full scale are only on the left.
    CHECK(host.main.right.back() == Approx(0.98f * 0.5f / 15.5f));

    for (int slot = 1; slot < kMaxTracks; ++slot)
        engine.setMute(slot, true);
    host.run(kSecond / 10);
    CHECK(host.main.left.back() < 0.38f); // the release is not instant
    host.run(kSecond);
    CHECK(host.main.left.back() == Approx(0.4f));
}

TEST_CASE("Below the ceiling the main output is the sum times 0.8") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::tone, 0.3f), beatPattern(4)));
    engine.setProgram(1, makeProgram(makeFake(FakeSound::tone, 0.3f), beatPattern(3)));
    Host host(engine);
    host.run(kSecond);
    float largestError = 0.0f;
    for (std::size_t i = 0; i < host.main.left.size(); ++i)
        largestError = std::max(
            largestError, std::abs(host.main.left[i] - 0.8f * (host.slot0.left[i] + host.slot1.left[i])));
    CHECK(largestError < 1e-6f);
}

TEST_CASE("Meters give the peak after the fader and then start again") { // T10
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::tone, 0.8f), beatPattern(4)));
    engine.setVolume(0, 0.5f);
    Host host(engine);
    host.run(4800);
    CHECK(engine.takePeak(0) == host.slot0.peak());
    CHECK(engine.takeMainPeak() == host.main.peak());
    CHECK(engine.takePeak(0) == 0.0f);
    CHECK(engine.takeMainPeak() == 0.0f);
    CHECK(engine.takePeak(1) == 0.0f);
}

TEST_CASE("The host can leave out outputs") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.5f)));
    Audio audio(kMaxBlock);
    OutputBuffers out;
    out.slots[0].right = audio.right.data();
    out.main.left = audio.left.data();
    engine.process({}, out, kMaxBlock);
    CHECK(audio.left.back() == Approx(0.4f));
    CHECK(audio.right.back() == Approx(0.5f));
}

TEST_CASE("Knob positions go through the range of the program") { // K2, K3
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::silent);
    auto program = makeProgram(fake);
    program.knobs[0] = {"Cutoff", 100.0, 10000.0, 100.0, 100.0, "Hz", false};
    program.knobs[1] = {"Mix", -1.0, 3.0, 0.0, 0.0, "", false};
    program.knobs[2] = {"Fixed", 5.0, 5.0, 5.0, 5.0, "", false};
    const auto knobs = program.knobs;
    engine.setProgram(0, program);
    Host host(engine);
    for (float position : {0.0f, 0.37f, 0.5f, 1.0f}) {
        for (int knob = 0; knob < kKnobCount; ++knob)
            engine.setKnob(0, knob, position);
        host.run(64);
        CHECK(fake->lastKnobs()[0] == Approx(knobs[0].fromNormalised(position)));
        CHECK(fake->lastKnobs()[1] == Approx(knobs[1].fromNormalised(position)));
        CHECK(fake->lastKnobs()[2] == 5.0);
    }
    engine.setProgram(0, makeProgram(fake)); // does not change the positions
    host.run(64);
    CHECK(fake->lastKnobs()[1] == 1.0);
}

TEST_CASE("Each knob starts in the middle, and each of 16 knobs has its own range (F7)") { // K2, K3
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    for (int slot = 0; slot < kMaxTracks; ++slot)
        for (const float position : engine.knobPositions(slot))
            CHECK(position == 0.5f);

    const auto fake = makeFake(FakeSound::silent);
    Engine::Program program = makeProgram(fake);
    program.knobs = KnobList(kKnobCount);
    for (std::size_t i = 0; i < program.knobs.size(); ++i)
        program.knobs[i] = {"Knob", 0.0, 10.0 + static_cast<double>(i), 0.0, 0.0, "", false};
    engine.setProgram(0, program);
    Host host(engine);
    host.run(64);
    for (std::size_t i = 0; i < program.knobs.size(); ++i)
        CHECK(fake->lastKnobs()[i] == 0.5 * (10.0 + static_cast<double>(i)));
    engine.setKnob(0, 15, 1.0f);
    host.run(64);
    CHECK(fake->lastKnobs()[15] == 25.0);
    CHECK(fake->lastKnobs()[14] == 12.0);
}

TEST_CASE("The first block of a new version does not use the knob positions of the old version") {
    // The audio thread can write the old position of a host parameter just before it takes the program.
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::silent);
    auto program = makeProgram(fake);
    program.knobs[0] = {"Cutoff", 0.0, 100.0, 50.0, 50.0, "", false};
    program.knobChange = {{0.9f, 0.9f, 0.9f, 0.9f}, {0.2f, 0.2f, 0.2f, 0.2f}};
    engine.setProgram(0, program);
    engine.setKnob(0, 0, 0.9f);
    engine.setKnob(0, 1, 0.9f + 1e-7f); // the host rounds
    engine.setKnob(0, 2, 0.2f);
    engine.setKnob(0, 3, 0.7f); // automation
    CHECK(engine.knobPositions(0)[3] == 0.7f);
    CHECK(engine.knobPositions(16) == std::array<float, kKnobCount>{});
    Host host(engine);
    host.run(64);
    CHECK(fake->lastKnobs()[0] == Approx(20.0));
    CHECK(fake->lastKnobs()[1] == Approx(0.2));
    CHECK(fake->lastKnobs()[2] == Approx(0.2));
    CHECK(fake->lastKnobs()[3] == Approx(0.7));
    host.run(64);
    CHECK(fake->lastKnobs()[0] == Approx(90.0));

    engine.setProgram(0, program); // the same instrument is not new
    host.run(64);
    CHECK(fake->lastKnobs()[0] == Approx(90.0));
}

// --- a slot that loses its track ---

TEST_CASE("After releaseSlot the old sound keeps its mix, and the next track has its own") { // T9
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.4f)));
    float expected = 0.0f;
    switch (GENERATE(0, 1, 2)) {
    case 0:
        engine.setMute(0, true);
        break;
    case 1:
        engine.setVolume(0, 0.08f);
        expected = 0.04f;
        break;
    default: // the solo of another track silences it
        engine.setSolo(1, true);
    }
    Host host(engine);
    host.run(4096);
    CHECK(host.slot0.left.back() == Approx(expected));

    engine.releaseSlot(0);
    engine.setSolo(1, false);
    engine.setMute(0, false);
    engine.setVolume(0, 0.8f);
    SECTION("the next track has no sound yet") {}
    SECTION("the next track comes some blocks later") {
        host.run(4096);
        engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.1f)));
        expected += 0.1f;
    }
    SECTION("the next track comes before the audio thread sees the release") {
        engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.1f)));
        expected += 0.1f;
    }
    const int start = static_cast<int>(host.slot0.left.size());
    host.run(kSecond);
    CHECK(host.slot0.left.back() == Approx(expected));
    CHECK(host.slot0.peak(start) == Approx(expected));
}

TEST_CASE("All tails of a released slot keep their mix, also one from a version change") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setMute(0, true);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.4f)));
    Host host(engine);
    host.run(512);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.4f)));
    host.run(512);
    engine.releaseSlot(0);
    engine.setMute(0, false);
    host.run(kSecond);
    CHECK(host.slot0.peak() == 0.0f);
    engine.setPan(0, -1.0f);
    host.run(kSecond);
    CHECK(host.slot0.peak() == 0.0f);
}

TEST_CASE("After a version change the old sound still follows the mix of its track") { // T9
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.4f)));
    Host host(engine);
    host.run(512);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::silent)));
    host.run(512);
    CHECK(host.slot0.left.back() == Approx(0.4f));
    engine.setMute(0, true);
    host.run(2048);
    CHECK(host.slot0.left.back() == 0.0f);
    CHECK(largestStep(host.slot0.left) < 0.001f);
}

TEST_CASE("A level change that runs during releaseSlot goes to its end without a click") {
    Engine engine;
    engine.prepare(kRate, 64);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.4f)));
    Host host(engine);
    host.run(512, 64);
    engine.setMute(0, true);
    host.run(64, 64); // of the 960 samples of the ramp
    engine.releaseSlot(0);
    engine.setMute(0, false);
    host.run(2048, 64);
    CHECK(host.slot0.left.back() == 0.0f);
    CHECK(largestStep(host.slot0.left) < 0.001f);
}

// --- reset ---

TEST_CASE("After reset the output is the same as from a new engine") { // H3
    const auto load = [](Engine& engine) {
        engine.setProgram(0, makeProgram(makeFake(FakeSound::tone, 0.5f, 2.0), beatPattern(4), 3.0));
        engine.setProgram(1, makeProgram(makeFake(FakeSound::tone, 0.9f, 1.0), beatPattern(3)));
        engine.setPan(1, 0.4f);
    };
    const auto pass = [](Host& host) {
        for (Audio* audio : {&host.main, &host.slot0, &host.slot1})
            *audio = Audio();
        host.playing = false;
        host.run(kSecond / 2); // the noise of the instrument runs also without notes
        host.playing = true;
        host.moveTo(1.0);
        host.run(kSecond);
        return std::array{host.main, host.slot0, host.slot1};
    };
    Engine fresh;
    fresh.prepare(kRate, kMaxBlock);
    load(fresh);
    Host freshHost(fresh);
    const auto expected = pass(freshHost);
    REQUIRE(expected[0].peak() > 0.1f);

    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.9f)));
    Host host(engine);
    host.run(512);
    load(engine); // the constant sound is now a tail
    host.run(30000, 77);
    SECTION("while it plays") {}
    SECTION("while it is stopped and sleeps") {
        host.playing = false;
        host.run(5 * kSecond);
    }
    SECTION("while a program waits") {
        load(engine);
    }
    SECTION("while a level moves") {
        engine.setPan(1, -1.0f);
        host.run(100);
        engine.setPan(1, 0.4f);
    }
    engine.reset();
    const auto afterReset = pass(host);
    CHECK((afterReset == expected));
    engine.reset();
    CHECK((pass(host) == expected));
    CHECK((pass(host) != expected)); // without a reset the old sound continues
}

TEST_CASE("Reset stops all sound, also while the transport is stopped") {
    DestroyCounter counter; // the engine uses it in its destructor
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(counter.make(FakeSound::constant, 0.9f)));
    Host host(engine);
    host.run(512);
    const auto next = makeFake(FakeSound::tone, 0.5f, 5.0);
    engine.setProgram(0, makeProgram(next, beatPattern(4)));
    host.moveTo(0.0);
    host.run(512);
    host.playing = false;
    host.run(512);
    CHECK(std::abs(host.slot0.left.back()) > 0.1f);

    engine.reset();
    const int start = static_cast<int>(host.slot0.left.size());
    host.run(kSecond);
    CHECK(host.slot0.peak(start) == 0.0f);
    CHECK(host.main.peak(start) == 0.0f);
    CHECK(engine.takePeak(0) == 0.0f);
    CHECK(engine.takeMainPeak() == 0.0f);
    CHECK(next->resets() == 1);
    CHECK(counter.count == 0); // only the control thread destroys
    engine.collectGarbage();
    CHECK(counter.count == 1);
}

TEST_CASE("The position after a reset is a start and not a jump") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, beatPattern(4)));
    Host host(engine);
    host.run(5120);
    engine.reset();
    host.moveTo(1.0);
    host.run(5120);
    CHECK(pitchesOf(*fake) == std::vector<int>{0, 1});
    CHECK(fake->releases().empty());
}

TEST_CASE("Reset stops the work of the limiters") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    for (int slot : {0, 1})
        engine.setProgram(slot, makeProgram(makeFake(FakeSound::constant, 5.0f)));
    Host host(engine);
    host.run(kSecond / 10);
    engine.setProgram(0, makeProgram(makeFake(FakeSound::constant, 0.5f)));
    engine.setMute(1, true);
    engine.reset();
    const auto start = host.main.left.size();
    host.run(512);
    CHECK(host.slot0.left[start] == Approx(0.5f));
    CHECK(host.main.left[start] == Approx(0.4f));
}

// --- overload protection ---

namespace {

/// An instrument that needs `load` seconds of processor time for each second of audio.
std::shared_ptr<FakeInstrument> makeSlow(double load, float level = 0.1f) {
    FakeInstrument::Options options;
    options.sound = FakeSound::constant;
    options.level = level;
    options.onRender = [load](int samples) { FakeClock::moveSeconds(load * samples / kRate); };
    return std::make_shared<FakeInstrument>(options);
}

struct ProtectedEngine {
    ProtectedEngine() {
        engine.prepare(kRate, 4096);
        engine.setOverloadProtection(true);
    }
    Engine engine{FakeClock::now};
    Host host{engine};
};

} // namespace

TEST_CASE("The overload protection stops the most expensive instrument, and the others continue") { // Q9
    ProtectedEngine test;
    Engine& engine = test.engine;
    const auto slow = makeSlow(0.8, 0.2f);
    const auto normal = makeSlow(0.4);
    engine.setProgram(0, makeProgram(slow));
    engine.setProgram(1, makeProgram(normal));
    test.host.run(36000); // 0.75 s of audio that needs 0.9 s: one window with an overload, and a part of one
    CHECK_FALSE(engine.stoppedByOverload(0));
    test.host.run(6000);
    CHECK(engine.stoppedByOverload(0));
    CHECK_FALSE(engine.stoppedByOverload(1));

    test.host.run(5 * kSecond);
    CHECK(slow->renderedSamples() < kSecond);
    CHECK(normal->renderedSamples() == 42000 + 5 * kSecond);
    CHECK(test.host.slot0.left.back() == 0.0f);
    CHECK(test.host.slot1.left.back() == Approx(0.1f));
    CHECK_FALSE(engine.stoppedByOverload(1));

    SECTION("a new pattern does not start it again") {
        engine.setProgram(0, makeProgram(slow, beatPattern(4)));
        test.host.run(kSecond);
        CHECK(engine.stoppedByOverload(0));
        CHECK(slow->renderedSamples() < kSecond);
    }
    SECTION("a new instrument plays, and the old one does not ring out") {
        engine.setProgram(0, makeProgram(makeSlow(0.1, 0.05f)));
        CHECK_FALSE(engine.stoppedByOverload(0)); // also before the next block
        test.host.run(kSecond);
        CHECK_FALSE(engine.stoppedByOverload(0));
        CHECK(test.host.slot0.left.back() == Approx(0.05f));
        CHECK(slow->renderedSamples() < kSecond);
    }
    SECTION("a cleared slot is not a stopped one") {
        engine.clearProgram(0);
        test.host.run(kSecond);
        CHECK_FALSE(engine.stoppedByOverload(0));
    }
}

TEST_CASE("If one stop is not sufficient, the overload protection stops the next instrument") {
    ProtectedEngine test;
    for (int slot = 0; slot < 4; ++slot)
        test.engine.setProgram(slot, makeProgram(makeSlow(0.5 + 0.1 * slot)));
    test.host.run(5 * kSecond);
    CHECK_FALSE(test.engine.stoppedByOverload(0)); // it needs 0.5, and with slot 1 it is too much
    CHECK(test.engine.stoppedByOverload(1));
    CHECK(test.engine.stoppedByOverload(2));
    CHECK(test.engine.stoppedByOverload(3));
}

TEST_CASE("The overload protection does not act below full load") {
    ProtectedEngine test;
    test.engine.setProgram(0, makeProgram(makeSlow(0.9)));
    const int block = GENERATE(16, 512, 4096);
    test.host.run(5 * kSecond, block);
    CHECK_FALSE(test.engine.stoppedByOverload(0));
}

TEST_CASE("The overload protection acts within about two seconds of real time") {
    // The load can start in the middle of a window, so the first part has a small load.
    const double load = GENERATE(1.5, 3.0, 5.0, 10.0);
    const int block = GENERATE(16, 512, 2048);
    const int before = GENERATE(0, 6000, 12000, 20000);
    ProtectedEngine test;
    double now = 0.01;
    FakeInstrument::Options options;
    options.onRender = [&now](int samples) { FakeClock::moveSeconds(now * samples / kRate); };
    test.engine.setProgram(0, makeProgram(std::make_shared<FakeInstrument>(options)));
    test.engine.setProgram(1, makeProgram(makeSlow(0.1)));
    test.host.run(before, block);
    now = load;
    const auto start = FakeClock::now();
    for (int i = 0; i < 100000 && !test.engine.stoppedByOverload(0); ++i)
        test.host.run(block, block);
    const double seconds = static_cast<double>(FakeClock::now() - start) * 1e-9;
    INFO("load " << load << ", block " << block << ", before " << before);
    CHECK(test.engine.stoppedByOverload(0));
    CHECK_FALSE(test.engine.stoppedByOverload(1));
    CHECK(seconds > 0.9);
    CHECK(seconds < (block < 2048 ? 2.2 : 3.2)); // a window needs two blocks, also if they are very long
}

TEST_CASE("An overload in one window does not stop an instrument") {
    ProtectedEngine test;
    double now = 0.5;
    FakeInstrument::Options options;
    options.onRender = [&now](int samples) { FakeClock::moveSeconds(now * samples / kRate); };
    test.engine.setProgram(0, makeProgram(std::make_shared<FakeInstrument>(options)));
    const int window = 47 * 512; // the first number of blocks that lasts half a second
    for (int i = 0; i < 6; ++i) {
        now = i % 2 == 0 ? 0.5 : 1.05;
        test.host.run(window);
        CHECK_FALSE(test.engine.stoppedByOverload(0));
    }
    now = 1.05;
    test.host.run(2 * window);
    CHECK(test.engine.stoppedByOverload(0));
}

TEST_CASE("Interruptions by the system do not stop an instrument") {
    struct Case {
        double load;
        int block;
        double pause;               // seconds
        std::vector<double> starts; // seconds of audio
        int tracks = 1;
    };
    const auto test = GENERATE(
        // One interruption, short or long, with small and large blocks.
        Case{0.3, 512, 3.0, {1.0}}, Case{0.8, 4096, 0.15, {1.0}}, Case{0.8, 4096, 0.2, {1.0}},
        Case{0.9, 2048, 0.1, {1.0}}, Case{0.9, 16, 0.5, {1.0}}, Case{0.01, 512, 100.0, {1.0}, 16},
        // Some interruptions in one window or one after the other.
        Case{0.01, 512, 2.0, {1.0, 1.1}, 16}, Case{0.01, 512, 0.3, {1.0, 1.1, 1.2, 1.3, 1.4}, 16},
        Case{0.05, 64, 0.3, {1.0, 1.05, 1.1, 1.6, 1.7}}, Case{0.01, 4096, 2.0, {1.0, 1.2, 1.4, 1.6}, 16},
        Case{0.3, 512, 2.0, {1.0, 1.1, 1.2, 1.7, 1.8}},
        // At the start, before the usual load is known.
        Case{0.5, 512, 2.0, {0.0, 0.02}});
    INFO("load " << test.load << ", block " << test.block << ", pause " << test.pause);
    ProtectedEngine engine;
    double audio = 0.0;
    std::size_t pauses = 0;
    for (int slot = 0; slot < test.tracks; ++slot) {
        FakeInstrument::Options options;
        options.record = false;
        options.onRender = [&, slot](int samples) {
            FakeClock::moveSeconds(test.load * samples / kRate);
            if (slot > 0)
                return;
            if (pauses < test.starts.size() && audio >= test.starts[pauses]) {
                FakeClock::moveSeconds(test.pause);
                ++pauses;
            }
            audio += samples / kRate;
        };
        engine.engine.setProgram(slot, makeProgram(std::make_shared<FakeInstrument>(options)));
    }
    engine.host.run(4 * kSecond, test.block);
    CHECK(pauses == test.starts.size());
    for (int slot = 0; slot < test.tracks; ++slot)
        CHECK_FALSE(engine.engine.stoppedByOverload(slot));
}

TEST_CASE("The overload protection also stops an instrument that works in bursts") {
    // The work of each period is in its first block. The limit for each step hides a part of it.
    const double load = GENERATE(1.3, 2.0, 5.0);
    const double period = GENERATE(0.1, 0.25, 0.5);
    const int block = GENERATE(128, 512, 2048);
    ProtectedEngine test;
    double audio = 0.0;
    double nextBurst = 0.0;
    FakeInstrument::Options options;
    options.record = false;
    options.onRender = [&](int samples) {
        if (audio >= nextBurst) {
            FakeClock::moveSeconds(load * period);
            nextBurst += period;
        }
        audio += samples / kRate;
    };
    test.engine.setProgram(0, makeProgram(std::make_shared<FakeInstrument>(options)));
    test.engine.setProgram(1, makeProgram(makeSlow(0.05)));
    test.host.run(8 * kSecond, block);
    INFO("load " << load << ", period " << period << ", block " << block);
    CHECK(test.engine.stoppedByOverload(0));
    CHECK_FALSE(test.engine.stoppedByOverload(1));
}

TEST_CASE("Bursts below full load do not stop an instrument") {
    const double load = GENERATE(0.5, 0.9);
    const double period = GENERATE(0.1, 0.25, 0.5, 1.0);
    ProtectedEngine test;
    double audio = 0.0;
    double nextBurst = 0.0;
    FakeInstrument::Options options;
    options.record = false;
    options.onRender = [&](int samples) {
        if (audio >= nextBurst) {
            FakeClock::moveSeconds(load * period);
            nextBurst += period;
        }
        audio += samples / kRate;
    };
    test.engine.setProgram(0, makeProgram(std::make_shared<FakeInstrument>(options)));
    test.host.run(20 * kSecond, 512);
    INFO("load " << load << ", period " << period);
    CHECK_FALSE(test.engine.stoppedByOverload(0));
}

TEST_CASE("Without the overload protection a slow instrument plays completely") { // H3
    ProtectedEngine test;
    test.engine.setOverloadProtection(false);
    const auto slow = makeSlow(50.0);
    test.engine.setProgram(0, makeProgram(slow));
    test.host.run(5 * kSecond);
    CHECK_FALSE(test.engine.stoppedByOverload(0));
    CHECK(slow->renderedSamples() == 5 * kSecond);
    test.engine.setOverloadProtection(true);
    test.host.run(3 * 512); // the time before does not count
    CHECK_FALSE(test.engine.stoppedByOverload(0));
    test.host.run(512);
    CHECK(test.engine.stoppedByOverload(0));
}

TEST_CASE("If an old version is too expensive, only its tail stops") {
    ProtectedEngine test;
    const auto old = makeSlow(1.5, 0.2f);
    const auto next = makeSlow(0.1);
    test.engine.setProgram(0, makeProgram(old));
    test.host.run(10240);
    test.engine.setProgram(0, makeProgram(next));
    test.host.run(kSecond);
    CHECK_FALSE(test.engine.stoppedByOverload(0));
    CHECK(old->renderedSamples() < kSecond);
    CHECK(next->renderedSamples() == kSecond);
    CHECK(test.host.slot0.left.back() == Approx(0.1f));
}

TEST_CASE("Two engines do not share state") { // H8
    Engine a;
    Engine b;
    a.prepare(kRate, kMaxBlock);
    b.prepare(44100.0, 64);
    const auto fakeA = makeFake(FakeSound::constant, 0.1f);
    const auto fakeB = makeFake(FakeSound::constant, 0.3f);
    a.setProgram(0, makeProgram(fakeA, beatPattern(4)));
    b.setProgram(0, makeProgram(fakeB, beatPattern(3)));
    a.setSolo(1, true);
    Host hostA(a);
    Host hostB(b);
    hostB.sampleRate = 44100.0;
    hostB.tempo = 90.0;
    hostB.moveTo(5.0);
    for (int i = 0; i < 100; ++i) {
        hostA.run(512);
        hostB.run(441, 64);
    }
    CHECK(hostA.main.peak() == 0.0f); // the solo is only in engine a
    CHECK(hostB.slot0.left.back() == Approx(0.3f));
    CHECK(pitchesOf(*fakeA) == std::vector<int>{0, 1, 2});
    CHECK(pitchesOf(*fakeB) == std::vector<int>{2, 0});
    CHECK(a.takePeak(0) == 0.0f);
    CHECK(b.takePeak(0) == Approx(0.3f));
}

TEST_CASE("Denormal numbers are off only during process") {
    struct Watch : FakeInstrument {
        void render(const RenderBlock& block) noexcept override {
            FakeInstrument::render(block);
            const volatile float smallest = FLT_MIN;
            flushed = smallest * 0.5f == 0.0f;
        }
        bool flushed = false;
    };
    const auto watch = std::make_shared<Watch>();
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    engine.setProgram(0, makeProgram(watch));
    engine.process({}, {}, 64);
    CHECK(watch->flushed);
    const volatile float smallest = FLT_MIN;
    CHECK(smallest * 0.5f != 0.0f);
}

// --- step values ---

namespace {

StepSettings stepWith(int step, double value) {
    StepSettings settings;
    settings.step = step;
    settings.values[0] = value;
    return settings;
}

StepValues knobOne(double value) {
    return {{value, 0.0, 0.0, 0.0}, 1};
}

/// 12 steps of 6000 samples. The steps 0 and 6 have values, and step 8 has only a note.
Part valuePart() {
    Part part;
    part.pitched = false;
    part.bars = 1;
    part.steps = 12;
    part.notes = {{0.0, 0.25, 1, 0.8}, {2.0, 0.25, 2, 0.8}};
    part.stepSettings = {stepWith(0, 0.25), stepWith(6, 0.75)};
    return part;
}

using HeardValues = FakeInstrument::HeardValues;

} // namespace

TEST_CASE("The instrument gets each step value at its exact sample") { // H2, H3
    const int block = GENERATE(1, 17, 480, 512);
    CAPTURE(block);
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, buildPattern(valuePart(), {}, 4)));
    Host host(engine);
    host.run(2 * 72000, block);
    CHECK(fake->heardValues() == std::vector<HeardValues>{{0, knobOne(0.25)},
                                                          {36000, knobOne(0.75)},
                                                          {48000, {}},
                                                          {72000, knobOne(0.25)},
                                                          {108000, knobOne(0.75)},
                                                          {120000, {}}});
}

TEST_CASE("The step values of the knobs 9 to 16 get to the instrument (F7)") { // H2, H3
    Part part = valuePart();
    part.knobs = KnobList(kKnobCount);
    part.stepSettings[0].values = {};
    part.stepSettings[0].values[8] = 0.5;
    part.stepSettings[0].values[15] = 0.75;
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    Engine::Program program = makeProgram(fake, buildPattern(part, {}, 4));
    program.knobs = part.knobs;
    engine.setProgram(0, program);
    Host host(engine);
    host.run(48000);
    StepValues high;
    high.value[8] = 0.5;
    high.value[15] = 0.75;
    high.mask = 0x8100;
    CHECK(fake->heardValues() == std::vector<HeardValues>{{0, high}, {36000, knobOne(0.75)}});
}

TEST_CASE("Step values are correct after a start, a jump and a host loop") { // H1, H2
    const int block = GENERATE(17, 480, 512);
    CAPTURE(block);
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, buildPattern(valuePart(), {}, 4)));
    Host host(engine);
    host.moveTo(4.6); // the second pass, after its step 6
    host.run(1200, block);
    host.moveTo(3.5); // after its step 0
    host.run(1200, block);
    CHECK(fake->heardValues() == std::vector<HeardValues>{{0, knobOne(0.75)}, {1200, knobOne(0.25)}});

    // The loop starts in step 7 and ends in step 9.
    host.looping = true;
    host.loopStart = 1.75;
    host.loopEnd = 2.25;
    host.moveTo(1.75);
    host.run(24000, block);
    CHECK(fake->heardValues().size() == 6);
    CHECK(std::vector<HeardValues>(fake->heardValues().begin() + 2, fake->heardValues().end()) ==
          std::vector<HeardValues>{
              {2400, knobOne(0.75)}, {8400, {}}, {14400, knobOne(0.75)}, {20400, {}}});
}

TEST_CASE("A step that is shifted before the start of the song acts from beat 0") {
    Part part = valuePart();
    part.stepSettings[0].shift = -0.5;
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    engine.setProgram(0, makeProgram(fake, buildPattern(part, {}, 4)));
    Host host(engine);
    host.moveTo(-1.0); // some hosts have a count-in
    host.run(24000 + 72000);
    CHECK(fake->heardValues() == std::vector<HeardValues>{{24000, knobOne(0.25)},
                                                          {60000, knobOne(0.75)},
                                                          {72000, {}},
                                                          {93000, knobOne(0.25)}});
}

TEST_CASE("Random step values do not depend on the blocks and agree with their position") { // H2, H3
    std::mt19937 random(13);
    Part part = valuePart();
    part.bars = 2;
    part.steps = 29;
    part.stepSettings.clear();
    for (int step = 0; step < 29; ++step) {
        StepSettings settings = stepWith(step, step + 1.0);
        settings.shift = (static_cast<int>(random() % 9) - 4) / 8.0;
        settings.condition =
            StepCondition{StepCondition::Kind::probability, 1 + static_cast<int>(random() % 99), 1, 2, false};
        part.stepSettings.push_back(settings);
    }
    const auto pattern = buildPattern(part, {}, 4, 5);
    const auto render = [&](const std::function<int()>& nextBlock) {
        Engine engine;
        engine.prepare(kRate, kMaxBlock);
        const auto fake = makeFake(FakeSound::tone);
        engine.setProgram(0, makeProgram(fake, pattern));
        Host host(engine);
        host.run(10 * 29 * 6000, nextBlock);
        return std::pair{fake->heardValues(), host.slot0};
    };
    const auto expected = render([] { return 512; });
    REQUIRE(expected.first.size() > 50);
    for (const HeardValues& heard : expected.first)
        CHECK(stepValuesAt(pattern, heard.sample / 24000.0) == heard.values);
    CHECK((render([] { return 1; }) == expected));
    std::uniform_int_distribution<int> anySize(1, 700);
    CHECK((render([&] { return anySize(random); }) == expected));
}

TEST_CASE("The last step values stay after a stop and go away with a reset") { // H3
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::constant);
    engine.setProgram(0, makeProgram(fake, buildPattern(valuePart(), {}, 4)));
    Host host(engine);
    host.run(40000); // in step 6
    host.playing = false;
    host.run(48000);
    CHECK(fake->heardValues() == std::vector<HeardValues>{{0, knobOne(0.25)}, {36000, knobOne(0.75)}});
    engine.reset();
    host.run(1000);
    CHECK(fake->heardValues().size() == 2); // the reset of the instrument removed them
    host.playing = true;
    host.moveTo(2.0); // step 8 has no values
    host.run(1000);
    CHECK(fake->heardValues().size() == 2);
}

TEST_CASE("The transport stops in the block of a step value") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::constant);
    engine.setProgram(0, makeProgram(fake, buildPattern(valuePart(), {}, 4)));
    Host host(engine);
    host.run(36100, 512); // the last block starts before step 6
    host.playing = false;
    host.run(5000, 512);
    CHECK(fake->heardValues() == std::vector<HeardValues>{{0, knobOne(0.25)}, {36000, knobOne(0.75)}});
}

TEST_CASE("A tail keeps its last step values") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::constant);
    const auto next = makeFake(FakeSound::constant);
    engine.setProgram(0, makeProgram(fake, buildPattern(valuePart(), {}, 4)));
    Host host(engine);
    host.run(12000); // in step 2
    engine.setProgram(0, makeProgram(next, beatPattern(4)));
    host.run(72000);
    CHECK(fake->renderedSamples() == 84000);
    CHECK(fake->heardValues() == std::vector<HeardValues>{{0, knobOne(0.25)}});
    CHECK(next->heardValues().empty());

    // If it becomes the current one again while the transport stands, it still has them.
    host.playing = false;
    engine.setProgram(0, makeProgram(fake, buildPattern(valuePart(), {}, 4)));
    host.run(1000);
    CHECK(fake->heardValues().size() == 1);
}

TEST_CASE("A new pattern changes the step values at the next block") {
    Engine engine;
    engine.prepare(kRate, kMaxBlock);
    const auto fake = makeFake(FakeSound::impulse);
    Part part = valuePart();
    engine.setProgram(0, makeProgram(fake, buildPattern(part, {}, 4)));
    Host host(engine);
    host.run(10240);
    part.stepSettings[0] = stepWith(0, 0.5);
    engine.setProgram(0, makeProgram(fake, buildPattern(part, {}, 4)));
    host.run(10240);
    part.mutedSteps = {0, 6};
    engine.setProgram(0, makeProgram(fake, buildPattern(part, {}, 4)));
    host.run(10240);
    CHECK(fake->heardValues() ==
          std::vector<HeardValues>{{0, knobOne(0.25)}, {10240, knobOne(0.5)}, {20480, {}}});
}

TEST_CASE("A step value covers the automation of the host only while it acts") { // K5
    const auto render = [](bool withStepValue, bool withAutomation) {
        Part part = valuePart();
        part.notes = {{0.0, 0.5, 60, 0.8}, {2.0, 0.5, 60, 0.8}};
        part.stepSettings.clear();
        if (withStepValue)
            part.stepSettings = {stepWith(0, 0.5)}; // the value of the knob without automation
        Engine engine;
        engine.prepare(kRate, kMaxBlock);
        engine.setProgram(0, makeProgram(makeFake(FakeSound::tone), buildPattern(part, {}, 4)));
        Host host(engine);
        for (int i = 0; i < 6; ++i) {
            engine.setKnob(0, 0, withAutomation ? 0.1f * static_cast<float>(i) : 0.5f);
            host.run(12000);
        }
        return host.slot0.left;
    };
    const auto fixed = render(false, false);
    const auto covered = render(true, true);
    CHECK((render(true, false) == fixed));
    CHECK(std::equal(fixed.begin(), fixed.begin() + 48000, covered.begin()));
    CHECK_FALSE(std::equal(fixed.begin() + 48000, fixed.end(), covered.begin() + 48000));
    const auto automated = render(false, true);
    CHECK_FALSE(std::equal(fixed.begin(), fixed.begin() + 48000, automated.begin()));
    CHECK(std::equal(automated.begin() + 48000, automated.end(), covered.begin() + 48000));
}
