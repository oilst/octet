// Timing, determinism, voices and errors of a loaded instrument.
#include "CsoundTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <limits>
#include <thread>

using namespace octet;
using namespace octet::test;

namespace {

/// A constant while the note sounds. Thus each sample shows if the note is on.
const Part& gatePart() {
    static const Part part = makeTestPart("aL = 0.25\naR = 0.25");
    return part;
}

constexpr std::array<double, kKnobCount> kHalf = {0.5, 0.5, 0.5, 0.5};

} // namespace

TEST_CASE("A note starts and ends at its exact sample after a constant latency", "[csound][instrument]") {
    for (const int offset : {0, 1, 31, 32, 33, 500, 511, 1000, 4097})
        for (const int length : {48, 100, 1000, 1023}) {
            const auto instrument = load(gatePart());
            REQUIRE(instrument);
            CHECK(instrument->latencySamples() == 32);
            const std::vector<NoteEvent> events = {{offset, 60, 0.8F, length / 48000.0}};
            const Stereo audio = render(*instrument, events, 8192, {512}, kHalf);
            INFO("offset " << offset << ", length " << length);
            CHECK(firstSound(audio.left) == offset + 32);
            CHECK(lastSound(audio.left) == offset + 32 + length - 1);
            CHECK(firstSound(audio.right) == offset + 32);
        }
}

TEST_CASE("The timing stays exact after a long time and at other sample rates", "[csound][instrument]") {
    for (const double sampleRate : {44100.0, 48000.0, 88200.0, 96000.0}) {
        const auto instrument = load(gatePart(), sampleRate);
        REQUIRE(instrument);
        const int minutes = static_cast<int>(sampleRate) * 60 * 3;
        render(*instrument, {}, minutes, {4096}, kHalf);
        for (const int offset : {0, 7, 31, 45, 333}) {
            const Stereo audio =
                render(*instrument, {{offset, 60, 0.8F, 200.0 / sampleRate}}, 1024, {1024}, kHalf);
            INFO("sample rate " << sampleRate << ", offset " << offset);
            CHECK(firstSound(audio.left) == offset + 32);
            CHECK(lastSound(audio.left) == offset + 32 + 199);
            CHECK_FALSE(instrument->failed());
        }
    }
}

TEST_CASE("The output does not depend on the block size", "[csound][instrument]") {
    for (const TrackVersion& version : backend().examples()) {
        INFO(version.part.title);
        const std::vector<NoteEvent> events = eventsOf(version.part);
        const auto knobs = startValues(version.part);
        const auto renderWith = [&](const std::vector<int>& sizes) {
            const auto instrument = load(version.part);
            REQUIRE(instrument);
            return render(*instrument, events, 96000, sizes, knobs);
        };
        const Stereo reference = renderWith({512});
        CHECK(firstSound(reference.left) >= 0);
        CHECK(reference == renderWith({32}));
        CHECK(reference == renderWith({4096}));
        CHECK(reference == renderWith({1, 7, 64, 513, 31, 33, 100}));
    }
}

TEST_CASE("Each load of a part gives the same audio", "[csound][instrument]") {
    // This part uses all kinds of random opcodes.
    Part part = makeTestPart("anz rand 0.1\napk pinkish 0.1\nkj jitter 1, 2, 5\nadu dust 0.3, 200\n"
                             "a1 grain3 iFreq, 0, 100, 0.5, 0.05, 100, 20, -1, -1, 0, 0\n"
                             "ags gauss 0.05\nash shaker 0.2, 400, 20, 0.5, 40\n"
                             "aL = anz + apk * kj + adu + a1 * 0.1 + ags + ash\naR = aL");
    const auto first = load(part);
    REQUIRE(first);
    const Stereo reference = render(*first, eventsOf(part), 96000, {512}, kHalf);
    CHECK(firstSound(reference.left) >= 0);
    for (int i = 0; i < 3; ++i) {
        const auto again = load(part);
        REQUIRE(again);
        CHECK(reference == render(*again, eventsOf(part), 96000, {480}, kHalf));
    }
    Stereo fromThread;
    std::thread([&] { fromThread = render(*load(part), eventsOf(part), 96000, {256}, kHalf); }).join();
    CHECK(reference == fromThread);
}

TEST_CASE("A new instrument is silent until its first note", "[csound][instrument]") {
    for (const TrackVersion& version : backend().examples()) {
        INFO(version.part.title);
        const auto instrument = load(version.part);
        REQUIRE(instrument);
        const Stereo audio = render(*instrument, {}, 24000, {512}, startValues(version.part));
        CHECK(firstSound(audio.left) == -1);
        CHECK(firstSound(audio.right) == -1);
    }
}

TEST_CASE("The voice code gets the note values, the tempo and the knobs", "[csound][instrument]") {
    const auto level = [](const std::string& expression, double tempo) {
        const Part part = makeTestPart("aL = " + expression + "\naR = 0.5");
        const auto instrument = load(part);
        REQUIRE(instrument);
        std::vector<float> left(4096);
        std::vector<float> right(4096);
        const NoteEvent note{0, 69, 0.75F, 0.05};
        RenderBlock block;
        block.notes = {&note, 1};
        block.knobs = {0.1, 0.2, 0.3, 0.4};
        block.tempo = tempo;
        block.left = left.data();
        block.right = right.data();
        block.numSamples = 4096;
        // The first call lets the smoothed knobs reach their values.
        instrument->render(block);
        for (int i = 0; i < 20; ++i)
            instrument->render(block);
        return static_cast<double>(left[2000]);
    };
    const auto near = [](double value, double expected) {
        return std::abs(value - expected) < 1.0e-4 * expected;
    };
    CHECK(near(level("iNote", 120), 69));
    CHECK(near(level("iFreq", 120), 440));
    CHECK(near(level("iVel", 120), 0.75));
    CHECK(near(level("iDur", 120), 0.05));
    CHECK(near(level("iBeat", 120), 0.5));
    CHECK(near(level("kBeat", 90), 60.0 / 90.0));
    CHECK(near(level("iK1 + iK2 * 10 + iK3 * 100 + iK4 * 1000", 120), 432.1));
    CHECK(near(level("kK1 + kK2 * 10 + kK3 * 100 + kK4 * 1000", 120), 432.1));
}

TEST_CASE("A voice can change its own length", "[csound][instrument]") {
    const auto instrument = load(makeTestPart("p3 = 0.1\naL = 1\naR = 1"));
    REQUIRE(instrument);
    const Stereo audio = render(*instrument, {{0, 60, 0.8F, 0.01}}, 9600, {512}, kHalf);
    CHECK(std::abs(lastSound(audio.left) - (32 + 4800)) <= 32);

    // Endless and invalid lengths become finite.
    for (const char* length : {"-1", "0", "1e300", "log(-1)", "-1e300"}) {
        const auto limited = load(makeTestPart(std::string("p3 = ") + length + "\naL = 1\naR = 1"));
        INFO(length);
        REQUIRE(limited);
        render(*limited, {{0, 60, 0.8F, 0.01}}, 48000 * 61, {4096}, kHalf);
        CHECK(lastSound(render(*limited, {}, 4800, {512}, kHalf).left) == -1);
        CHECK_FALSE(limited->failed());
    }
}

TEST_CASE("A voice that sets its length ends at the exact sample", "[csound][instrument]") {
    // The length of the note event has no effect on the sound.
    const auto instrument = load(makeTestPart("p3 = 0.0123\naL oscili 0.5, 1000, -1, 0.25\naR = aL"));
    REQUIRE(instrument);
    const Stereo reference = render(*instrument, {{5, 60, 0.8F, 0.0123}}, 2048, {512}, kHalf);
    CHECK(lastSound(reference.left) == 32 + 5 + 590 - 1);
    for (int samples = 40; samples < 80; ++samples) {
        instrument->reset();
        INFO(samples);
        CHECK(render(*instrument, {{5, 60, 0.8F, samples / 48000.0}}, 2048, {512}, kHalf) == reference);
    }
}

TEST_CASE("Very short notes are harmless at low sample rates", "[csound][instrument]") {
    // Below 32 kHz, a millisecond is shorter than a frame. A note that starts and ends in one frame stopped
    // the process.
    for (const double sampleRate : {22050.0, 24000.0, 31999.0, 32000.0, 48000.0})
        for (const char* length : {"", "p3 = 0\n", "p3 = 0.001\n", "p3 = 0.0014\n"}) {
            const auto instrument = load(
                makeTestPart(std::string(length) + "asig vco2 0.3, 220\naL = asig\naR = aL\n"), sampleRate);
            INFO(sampleRate << " Hz, " << length);
            REQUIRE(instrument);
            for (const double seconds : {0.0, 0.0005, 0.001, 0.0011, 0.0013, 0.0014, 0.002, 0.01, 0.05})
                for (int offset = 0; offset < 32; ++offset) {
                    instrument->reset();
                    const Stereo audio =
                        render(*instrument, {{offset, 60, 0.8F, seconds}}, 2048, {512}, kHalf);
                    const int sound = lastSound(audio.left) - firstSound(audio.left) + 1;
                    REQUIRE(firstSound(audio.left) >= 32 + offset);
                    REQUIRE(sound >= 30); // at least one millisecond, and longer than one frame
                }
            CHECK_FALSE(instrument->failed());
        }
}

TEST_CASE("Knob values are smooth and act at the next frame", "[csound][instrument]") {
    const auto instrument = load(makeTestPart("aL = 0", "aL = a(kK1)\naR = aL"));
    REQUIRE(instrument);
    render(*instrument, {}, 4800, {512}, {0.0, 0.5, 0.5, 0.5});
    const Stereo audio = render(*instrument, {}, 24000, {512}, {1.0, 0.5, 0.5, 0.5});
    float largestStep = 0.0F;
    for (std::size_t i = 1; i < audio.left.size(); ++i)
        largestStep = std::max(largestStep, std::abs(audio.left[i] - audio.left[i - 1]));
    CHECK(largestStep < 0.03F);
    CHECK(audio.left[40] > 0.0F);
    CHECK(std::abs(audio.left[32 + 960] - 0.5F) < 0.05F); // the half time is 20 ms
    CHECK(audio.left.back() == 1.0F);

    // Values outside the range of the knob and invalid values stay in the range.
    CHECK(render(*instrument, {}, 48000, {512}, {50.0, 0.5, 0.5, 0.5}).left.back() == 1.0F);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(std::abs(render(*instrument, {}, 48000, {512}, {nan, nan, nan, nan}).left.back() - 0.5F) < 1.0e-6F);
}

TEST_CASE("Release moves sounding notes to their release and keeps the effect", "[csound][instrument]") {
    const Part part = makeTestPart("kenv linsegr 1, 0.01, 1, 0.1, 0\naL = kenv\naR = kenv", "aR = 0.5");
    const auto instrument = load(part);
    REQUIRE(instrument);
    const Stereo before = render(*instrument, {{0, 60, 0.8F, 30.0}, {0, 64, 0.8F, 30.0}}, 4800, {512}, kHalf);
    CHECK(before.left.back() == 2.0F);
    instrument->releaseNotes();
    const Stereo after = render(*instrument, {}, 9600, {512}, kHalf);
    CHECK(after.left[2400] < 1.6F);
    CHECK(after.left[2400] > 0.4F);
    CHECK(std::abs(lastSound(after.left) - 4800) < 128);
    CHECK(after.right.back() == 0.5F);

    // A note that starts after the call is not released.
    instrument->releaseNotes();
    instrument->releaseNotes();
    const Stereo next = render(*instrument, {{0, 60, 0.8F, 0.05}}, 4800, {512}, kHalf);
    CHECK(firstSound(next.left) == 32);
    CHECK(next.left[2000] == 1.0F);
}

TEST_CASE("Release fades notes without a release in 5 ms", "[csound][instrument]") {
    const auto instrument = load(makeTestPart("aL = a(0.25)\naR = a(-0.5)"));
    REQUIRE(instrument);
    const std::vector<NoteEvent> chord = {{0, 60, 0.8F, 30.0}, {0, 64, 0.8F, 30.0}};
    render(*instrument, chord, 4800, {512}, kHalf);
    instrument->releaseNotes();
    const bool isRepeated = GENERATE(false, true);
    if (isRepeated)
        instrument->releaseNotes(); // before the first release acts
    // The first 32 samples are the latency.
    const Stereo audio = render(*instrument, {}, 4800, {512}, kHalf);
    CHECK(audio.left[31] == 0.5F);
    CHECK(audio.right[31] == -1.0F);
    CHECK(std::ranges::max(audio.left) == 0.5F);
    for (std::size_t i = 32; i < 4800; ++i) {
        REQUIRE(std::abs(audio.left[i] - audio.left[i - 1]) < 0.0021F);
        REQUIRE(std::abs(audio.right[i] - audio.right[i - 1]) < 0.0041F);
    }
    CHECK(lastSound(audio.left) < 32 + 256);

    // A note that ended by itself does not come back.
    render(*instrument, {{0, 60, 0.8F, 0.05}}, 4800, {512}, kHalf);
    instrument->releaseNotes();
    CHECK(lastSound(render(*instrument, {}, 4800, {512}, kHalf).left) == -1);
}

TEST_CASE("Release makes no click in the percussive examples (B5, B8)", "[csound][instrument]") {
    constexpr int kLatency = 32;
    constexpr int kFrames = 5 * 48; // 5 ms
    const Part& part = example(GENERATE("House kit", "Wood harp"));
    const std::vector<NoteEvent> events = eventsOf(part);
    const auto instrument = load(part);
    REQUIRE(instrument);
    int clicks = 0;
    for (int stop = 0; stop < 40; ++stop) {
        instrument->reset();
        const int position = 24000 + stop * 1607;
        const Stereo before = render(*instrument, events, position, {512}, startValues(part));
        instrument->releaseNotes();
        const Stereo after = render(*instrument, {}, 4800, {512}, startValues(part));
        // The release acts at the end of the current frame.
        const auto end = after.left.begin() + kLatency + 32;
        std::vector<float> samples(before.left.end() - kFrames, before.left.end());
        samples.insert(samples.end(), after.left.begin(), end);
        double normal = 0.0;
        double highest = 0.0;
        for (std::size_t i = 1; i < samples.size(); ++i) {
            double& target = i < kFrames ? normal : highest;
            target = std::max(target, static_cast<double>(std::abs(samples[i] - samples[i - 1])));
        }
        clicks += highest > std::max(3.0 * normal, 0.01 * extremesOf(before).peak) ? 1 : 0;
    }
    CHECK(clicks == 0);
}

TEST_CASE("Release also stops notes that wait in an incomplete frame", "[csound][instrument]") {
    const auto instrument = load(gatePart());
    REQUIRE(instrument);
    render(*instrument, {{2, 60, 0.8F, 1.0}}, 10, {10}, kHalf);
    instrument->releaseNotes();
    CHECK(lastSound(render(*instrument, {}, 4800, {64}, kHalf).left) == -1);
}

TEST_CASE("Too many notes do not stop the instrument", "[csound][instrument]") {
    const auto instrument = load(makeTestPart("kenv linsegr 1, 0.1, 1, 0.1, 0\naL = 0.01 * kenv\naR = aL"));
    REQUIRE(instrument);
    std::vector<NoteEvent> burst;
    for (int i = 0; i < 5000; ++i)
        burst.push_back({i / 10, 30 + i % 60, 0.5F, 5.0});
    const Stereo audio = render(*instrument, burst, 48000, {512}, kHalf);
    CHECK_FALSE(instrument->failed());
    // At most 64 voices sound.
    CHECK(std::abs(audio.left[24000] - 0.64F) < 1.0e-4F);
    render(*instrument, {}, 48000 * 6, {512}, kHalf);
    CHECK(lastSound(render(*instrument, {}, 4800, {512}, kHalf).left) == -1);
    CHECK(firstSound(render(*instrument, {{5, 60, 0.8F, 0.1}}, 4800, {512}, kHalf).left) == 37);
}

TEST_CASE("Invalid notes, tempos and empty blocks are harmless", "[csound][instrument]") {
    const auto instrument = load(example("Dub chords"));
    REQUIRE(instrument);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const std::vector<NoteEvent> notes = {{-5, 60, 0.8F, 0.1},  {90000, 60, 0.8F, 0.1}, {3, -4000, 0.8F, 0.1},
                                          {4, 4000, 0.8F, 0.1}, {5, 60, -3.0F, 0.1},    {6, 60, 0.8F, nan},
                                          {7, 60, 0.8F, -10.0}, {8, 60, 0.8F, 1.0e300}, {9, 60, 0.8F, 0.0}};
    std::vector<float> left(512);
    std::vector<float> right(512);
    RenderBlock block;
    block.left = left.data();
    block.right = right.data();
    block.numSamples = 0;
    instrument->render(block);
    for (const double tempo : {120.0, 0.0, -1.0, nan, 1.0e300, 1.0e-300}) {
        block.tempo = tempo;
        block.notes = notes;
        block.numSamples = 512;
        for (int i = 0; i < 100; ++i)
            instrument->render(block);
        for (const float sample : left)
            REQUIRE(std::isfinite(sample));
    }
}

TEST_CASE("Sudden changes of the grain density are harmless", "[csound][instrument]") {
    // Without a limit in the host these opcodes read outside their tables. An address sanitizer shows it.
    for (const char* opcode :
         {"fof 0.1, adensity, 600, 0, 40, 0.0005, 0.1, 0.01, 100, isine, iwindow, 60",
          "fog 0.1, adensity, 1, a(0.5), 0, 0, 0.0005, 0.1, 0.01, 100, isine, iwindow, 60"}) {
        const auto instrument = load(makeTestPart("isine ftgenonce 0, 0, 1024, 10, 1\n"
                                                  "iwindow ftgenonce 0, 0, 1024, 20, 2, 1\n"
                                                  "anoise rand 1\n"
                                                  "adensity = 1000 + 9000 * anoise\n"
                                                  "aL " +
                                                  std::string(opcode) + "\naR = aL"));
        INFO(opcode);
        REQUIRE(instrument);
        const Stereo audio = render(*instrument, {{0, 60, 1.0F, 1.0}}, 48000, {512}, kHalf);
        CHECK_FALSE(instrument->failed());
        CHECK(rms(audio.left, 0, 48000) > 0.0);
    }
}

TEST_CASE("A runtime error gives silence and sets failed", "[csound][instrument]") {
    // The level explodes only when the knob is high, so the load is good.
    const Part part = makeTestPart("aL = 0.1\naR = 0.1", "kgain = (kK1 > 0.9 ? 1e20 : 1)\naL = aL * kgain");
    const auto instrument = load(part);
    REQUIRE(instrument);
    CHECK(rms(render(*instrument, {{0, 60, 1.0F, 5.0}}, 4800, {512}, kHalf).left, 1000, 1000) > 0.05);
    CHECK_FALSE(instrument->failed());
    const Stereo audio = render(*instrument, {}, 48000, {512}, {1.0, 0.5, 0.5, 0.5});
    CHECK(instrument->failed());
    for (const float sample : audio.left)
        REQUIRE(std::abs(sample) <= 1.0e6F);
    CHECK(lastSound(render(*instrument, {{0, 60, 1.0F, 1.0}}, 4800, {512}, kHalf).left) == -1);
    instrument->releaseNotes();
}

TEST_CASE("An error of an opcode during playback gives silence and sets failed", "[csound][instrument]") {
    // Csound ends the instance that has the error. Without its effect, the last frame must not sound again.
    const std::string tone = "aL oscili 0.2, iFreq\naR = aL";
    const auto part = GENERATE_COPY(makeTestPart(tone, kGrainError), makeTestPart(tone + "\n" + kGrainError));
    const auto instrument = load(part);
    REQUIRE(instrument);
    const std::vector<NoteEvent> notes = {{0, 60, 0.8F, 5.0}};
    const Stereo reference = render(*instrument, notes, 24000, {512}, kHalf);
    CHECK_FALSE(instrument->failed());
    CHECK(rms(reference.left, 12000, 12000) > 0.001);
    render(*instrument, {}, 24000, {512}, {1.0, 0.5, 0.5, 0.5});
    CHECK(instrument->failed());
    CHECK(lastSound(render(*instrument, notes, 24000, {512}, kHalf).left) == -1);
    instrument->reset();
    CHECK(render(*instrument, notes, 24000, {512}, kHalf) == reference);
}

TEST_CASE("NaN sets failed and never reaches the output", "[csound][instrument]") {
    const Part part = makeTestPart("aL = 0.1\naR = 0.1", "aL = (kK1 > 0.9 ? log(-1) : 0.1)");
    const auto instrument = load(part);
    REQUIRE(instrument);
    const Stereo audio = render(*instrument, {}, 48000, {512}, {1.0, 0.5, 0.5, 0.5});
    CHECK(instrument->failed());
    for (const float sample : audio.left)
        REQUIRE(std::isfinite(sample));
}

TEST_CASE("Code that needs too much memory does not load, and other parts continue", "[csound][instrument]") {
    std::string hungry;
    for (int i = 0; i < 60; ++i)
        hungry += "a1 delay aL, 1.9 + iVel * 0.1\n"; // the guard does not know the length
    const LoadResult result = backend().load(makeTestPart(hungry), 120.0, {});
    CHECK(result.instrument == nullptr);
    CHECK_FALSE(result.error.empty());
    CHECK(load(gatePart()) != nullptr);
}

TEST_CASE("A block that a note skips is harmless", "[csound][instrument]") {
    // After 'ithen' Csound skipped only the init pass of the block. These opcodes then stopped the process.
    for (const char* statement : {"a1 lfo 0.2, 6",
                                  "a1 streson aL, 440, 0.5",
                                  "a1 flanger aL, a(0.01), 0.5",
                                  "a1 dam aL, 0.5, 1, 1, 0.01, 0.1",
                                  "a1 syncgrain 0.1, 50, 1, 0.05, 1, i1, i1, 4",
                                  "a1 repluck 0.5, 0.1, 440, 0.5, 0.5, aL",
                                  "a1 wgpluck2 0.5, 0.1, 440, 0.5, 0.5",
                                  "a1 wgbowedbar 0.1, 440, 0.5, 1, 0.9",
                                  "a1 wgbrass 0.1, 440, 0.4, 0.1, 5, 0.1, i1",
                                  "a1 wgclar 0.1, 440, -0.3, 0.1, 0.1, 0.2, 5, 0.1, i1",
                                  "a1 wgflute 0.1, 440, 0.3, 0.1, 0.1, 0.2, 5, 0.1, i1",
                                  "a1 marimba 0.1, 440, 0.5, 0.5, i1, 5, 0.1, i1, 0.1",
                                  "a1 vibes 0.1, 440, 0.5, 0.5, i1, 5, 0.1, i1, 0.1",
                                  "a1 gogobel 0.1, 440, 0.5, 0.5, i1, 5, 0.1, i1",
                                  "a1 table a(0.5), i1, 1",
                                  "a1 tablei a(0.5), i1, 1",
                                  "a1 table3 a(0.5), i1, 1",
                                  "k1 = logbtwo(kK1 + 1)",
                                  "a1 sum aL, aL",
                                  "a1 delay aL, 0.1",
                                  "a1 pluck 0.1, 440, 440, 0, 1"})
        for (const char* then : {"then", "ithen", "kthen"}) {
            const auto instrument =
                load(makeTestPart("i1 ftgenonce 0, 0, 1024, 10, 1\naL = 0.1\naR = 0.1\nif iNote > 200 " +
                                  std::string(then) + "\n" + statement + "\naL = 0.5\nendif"));
            INFO(statement << " after " << then);
            REQUIRE(instrument);
            const Stereo audio = render(*instrument, {{0, 60, 1.0F, 0.1}}, 2400, {512}, kHalf);
            CHECK(audio.left[1000] == 0.1F);
            CHECK_FALSE(instrument->failed());
        }
    // A note that does not skip the block plays it.
    const auto instrument = load(
        makeTestPart("aL = 0.1\naR = 0.1\nif iNote > 65 ithen\nklfo lfo 0.2, 6\naL = 0.5 + 0 * klfo\nendif"));
    REQUIRE(instrument);
    CHECK(render(*instrument, {{0, 70, 1.0F, 0.1}}, 2400, {512}, kHalf).left[1000] == 0.5F);
}

TEST_CASE("A reset is equal to a new load for all examples", "[csound][instrument]") {
    for (const TrackVersion& version : backend().examples())
        for (const int samples : {0, 7, 48000, 100001}) {
            INFO(version.part.title << " after " << samples << " samples");
            CHECK(resetEqualsLoad(version.part, samples));
        }
}

TEST_CASE("A reset sets all random numbers", "[csound][instrument]") {
    for (const char* statement : {"a1 rand 0.1",
                                  "a1 randh 0.1, 400",
                                  "a1 randi 0.1, 400",
                                  "a1 random -0.1, 0.1",
                                  "a1 randomh -0.1, 0.1, 400",
                                  "a1 randomi -0.1, 0.1, 400",
                                  "a1 = a(rnd(kK1))",
                                  "a1 = a(birnd(kK1))",
                                  "a1 noise 0.1, 0.5",
                                  "a1 pinkish 0.1",
                                  "a1 dust 0.3, 200",
                                  "a1 dust2 0.3, 200",
                                  "a1 gauss 0.1",
                                  "a1 unirand 0.1",
                                  "a1 trirand 0.1",
                                  "a1 linrand 0.1",
                                  "a1 exprand 0.01",
                                  "k1 jitter 0.1, 2, 50\na1 = a(k1)",
                                  "a1 jspline 0.1, 2, 50",
                                  "a1 rspline -0.1, 0.1, 2, 50",
                                  "a1 pluck 0.1, iFreq, iFreq, 0, 1",
                                  "a1 pluck 0.1, iFreq, iFreq, 0, 3, 0.5",
                                  "a1 wgpluck2 0.5, 0.1, iFreq, 0.5, 0.5",
                                  "a1 grain 0.1, iFreq, 40, 0.1, 10, 0.05, -1, i1, 0.1",
                                  "a1 grain3 iFreq, 0, 100, 0.5, 0.05, 100, 20, -1, i1, 0, 0",
                                  "a1 shaker 0.2, 400, 20, 0.5, 40",
                                  "a1 cabasa 0.1, 0.01",
                                  "a1 crunch 0.1, 0.01",
                                  "a1 sekere 0.1, 0.01",
                                  "a1 sandpaper 0.1, 0.01",
                                  "a1 stix 0.1, 0.01",
                                  "a1 guiro 0.1, 0.01",
                                  "a1 tambourine 0.1, 0.01",
                                  "a1 bamboo 0.1, 0.01",
                                  "a1 dripwater 0.1, 0.01",
                                  "a1 sleighbells 0.1, 0.01",
                                  "a1 marimba 0.1, iFreq, 0.5, 0.5, i1, 5, 0.1, i1, 0.1",
                                  "a1 wgflute 0.1, iFreq, 0.3, 0.1, 0.1, 0.2, 5, 0.1, i1"}) {
        INFO(statement);
        CHECK(resetEqualsLoad(makeTestPart("i1 ftgenonce 0, 0, 1024, 20, 2, 1\n" + std::string(statement) +
                                           "\naL = a1\naR = a1"),
                              30011));
    }
}

TEST_CASE("Audio opcodes do not read behind a control value", "[csound][instrument]") {
    // These opcodes read 32 samples from the memory of one number, so the result was not repeatable.
    for (const char* statement : {"a1 diff 0.5", "a1 integ kK1", "a1 samphold 0.5, 1"}) {
        INFO(statement);
        const LoadResult result =
            backend().load(makeTestPart(std::string(statement) + "\naL = a1\naR = a1"), 120.0, {});
        CHECK_FALSE(result.instrument);
        CHECK_THAT(result.error, Catch::Matchers::ContainsSubstring("matching argument types"));
    }
    for (const char* statement :
         {"a1 diff aL", "a1 integ aL", "a1 samphold aL, kK1", "k1 diff kK1", "k1 integ 0.1"}) {
        INFO(statement);
        CHECK(load(makeTestPart("aL oscili 0.1, 440\naR = aL\n" + std::string(statement))));
    }
}

TEST_CASE("A note does not depend on the notes before it", "[csound][instrument]") {
    // Csound uses the memory of an old note again. The variable gets no value in this note, so it must be 0.
    const auto instrument =
        load(makeTestPart("if iNote > 65 then\nkx = 0.5\nendif\nkx = kx * 1\naL = a(kx)\naR = 1"));
    REQUIRE(instrument);
    for (int i = 0; i < 40; ++i)
        render(*instrument, {{0, 70, 1.0F, 0.01}}, 1024, {512}, kHalf);
    for (int i = 0; i < 40; ++i) {
        const Stereo audio = render(*instrument, {{0, 60, 1.0F, 0.01}}, 1024, {512}, kHalf);
        REQUIRE(audio.right[200] == 1.0F);
        REQUIRE(audio.left[200] == 0.0F);
    }
}

TEST_CASE("A reset stops all sound and all waiting notes", "[csound][instrument]") {
    const auto instrument = load(example("Dub chords"));
    REQUIRE(instrument);
    const auto knobs = startValues(example("Dub chords"));
    CHECK(firstSound(render(*instrument, {{0, 60, 0.8F, 30.0}}, 24010, {512}, knobs).left) >= 0);
    render(*instrument, {{3, 60, 0.8F, 30.0}}, 10, {10}, knobs); // this note waits for the end of the frame
    instrument->reset();
    CHECK(firstSound(render(*instrument, {}, 96000, {512}, knobs).left) == -1);
}

TEST_CASE("A reset ends the failed state", "[csound][instrument]") {
    // The effect keeps the invalid value in its filter and in its delay line.
    const Part part =
        makeTestPart("aL = 0.1\naR = 0.1",
                     "kgain = (kK1 > 0.9 ? 1e20 : 1)\naL = aL * kgain\naL tone aL, 100\naR delay aL, 0.01");
    const auto instrument = load(part);
    REQUIRE(instrument);
    const std::vector<NoteEvent> notes = {{0, 60, 1.0F, 5.0}};
    const Stereo reference = render(*instrument, notes, 9600, {512}, kHalf);
    render(*instrument, notes, 9600, {512}, {1.0, 0.5, 0.5, 0.5});
    REQUIRE(instrument->failed());
    instrument->reset();
    CHECK_FALSE(instrument->failed());
    CHECK(render(*instrument, notes, 9600, {512}, kHalf) == reference);
}

TEST_CASE("Load measures the processor load only on request", "[csound][instrument]") {
    const Part& part = example("Disco bass");
    const LoadResult normal = backend().load(part, 120.0, {});
    REQUIRE(normal.instrument);
    CHECK(normal.cpuLoad == 0.0);
    const LoadResult measured = backend().load(part, 120.0, {.measureLoad = true});
    REQUIRE(measured.instrument);
    CHECK(measured.cpuLoad > 0.0);
    // The measurement does not change the instrument.
    const auto events = eventsOf(part);
    CHECK(render(*measured.instrument, events, 96000, {512}, startValues(part)) ==
          render(*normal.instrument, events, 96000, {512}, startValues(part)));
}

TEST_CASE("Load accepts a slow part and reports its load", "[csound][instrument]") {
    const LoadResult result = backend().load(slowPart(), 120.0, {.measureLoad = true});
    INFO(result.error);
    REQUIRE(result.instrument);
    CHECK(result.cpuLoad > 0.25);
    CHECK_FALSE(result.instrument->failed());
    // Only the bars 5 and 6 of this part have many notes.
    Part late = slowPart();
    for (Note& note : late.notes)
        note.start += 16.0;
    late.notes.insert(late.notes.begin(), {0.0, 0.1, 60, 0.8});
    late.bars = 8;
    late.steps = 128;
    CHECK(backend().load(late, 120.0, {.measureLoad = true}).cpuLoad > 0.25);
}

TEST_CASE("Load reports short moments with much work", "[csound][instrument]") {
    const LoadResult peaks = backend().load(peakPart(), 120.0, {.measureLoad = true});
    INFO(peaks.error);
    REQUIRE(peaks.instrument);
    CHECK(peaks.cpuLoad < 0.5);
    CHECK(peaks.peakLoad > 2.0);
    CHECK_FALSE(peaks.instrument->failed());
    const LoadResult normal = backend().load(example("Dub chords"), 120.0, {.measureLoad = true});
    CHECK(normal.peakLoad > 0.0);
    CHECK(normal.peakLoad < 0.5);
    CHECK(backend().load(example("Dub chords"), 120.0, {}).peakLoad == 0.0);
}

TEST_CASE("Load reports errors as text", "[csound][instrument]") {
    using Catch::Matchers::ContainsSubstring;
    const auto errorOf = [](const Part& part, PlaybackSettings settings = {}) {
        const LoadResult result = backend().load(part, 120.0, settings);
        CHECK(result.instrument == nullptr);
        return result.error;
    };
    CHECK_THAT(errorOf(makeTestPart("aL = 0\naR = amissing")), ContainsSubstring("amissing"));
    CHECK_THAT(errorOf(makeTestPart("aL = 0\n\nkx butterlp aL, 100")), ContainsSubstring("voice line 3"));
    CHECK_THAT(errorOf(makeTestPart("aL = 0", "aR = 0\naL oscili")), ContainsSubstring("fx line 2"));
    CHECK_THAT(errorOf(makeTestPart("aL = 0"), {.sampleRate = 0.0}), ContainsSubstring("sample rate"));
    CHECK(errorOf(makeTestPart("aL = 0\naR = amissing")).size() <= 800);
}

TEST_CASE("The backend describes itself", "[csound]") {
    const BackendInfo info = backend().info();
    CHECK(info.id == "csound");
    CHECK(info.name == "Csound");
    CHECK(info.version.starts_with("7."));
    CHECK(info.capabilities.pitched);
    CHECK(info.capabilities.drums);
    CHECK(info.capabilities.granular);
    CHECK(info.capabilities.effectTails);
    CHECK_FALSE(info.capabilities.samples);
    CHECK(backend().unavailableReason().empty());
}

TEST_CASE("The sound has no gap at the start of the release", "[csound]") {
    for (const char* envelope : {"aenv linsegr 1, 0.005, 1, 0.2, 0", "aenv = a(madsr:k(0.001, 0.1, 1, 0.2))"})
        for (const int length : {9600, 9601, 9608, 9616, 9631})
            for (const int start : {0, 7}) {
                INFO(envelope << ", " << length << " samples from " << start);
                const Part part = makeTestPart(std::string(envelope) + "\naL = 0.3 * aenv\naR = aL");
                const auto instrument = load(part);
                REQUIRE(instrument);
                const Stereo audio = render(*instrument, {{start, 60, 0.8F, length / 48000.0}}, 14400, {512},
                                            startValues(part));
                // The release goes from 0.3 to 0 in 9600 samples, so neighbours are almost equal.
                float largestStep = 0.0F;
                for (std::size_t i = 2400; i < 14400; ++i)
                    largestStep = std::max(largestStep, std::abs(audio.left[i] - audio.left[i - 1]));
                CHECK(largestStep < 0.002F);
                CHECK(audio.left[14399] > 0.1F);
            }
}

namespace {

StepValues knobOne(double value) {
    return {{value, 0.0, 0.0, 0.0}, 1};
}

} // namespace

TEST_CASE("A note reads the exact step value of its sample", "[csound][instrument]") {
    // The left channel has the value of the note, the right channel has the live value.
    const auto instrument = load(makeTestPart("aL = iK1\naR = kK1"));
    REQUIRE(instrument);
    constexpr int kStart = 100 * 32 + 17; // in the middle of a frame
    const std::vector<NoteEvent> notes = {{32, 60, 0.8F, 0.03}, {kStart, 60, 0.8F, 0.05}};
    const Stereo audio =
        render(*instrument, notes, 12000, {512}, {0.1, 0.5, 0.5, 0.5}, {{kStart, knobOne(0.9)}});
    CHECK(audio.left[64] == 0.1F);
    CHECK(firstSound(audio.right) == 64);
    CHECK(audio.left[kStart + 31] == 0.0F);
    CHECK(audio.left[kStart + 32] == 0.9F);
    for (int sample = kStart + 32; sample < kStart + 32 + 2400; ++sample)
        REQUIRE(audio.right[static_cast<std::size_t>(sample)] == 0.9F); // also while the effect still moves
}

TEST_CASE("A note that sounds follows a step value smoothly", "[csound][instrument]") {
    const auto instrument = load(makeTestPart("aL = iK1\naR = a(kK1)"));
    REQUIRE(instrument);
    // The first change is at the start of the note, and the second one comes while the knob still moves.
    for (const int distance : {4800, 64}) {
        instrument->reset();
        constexpr int kStart = 100 * 32;
        const int change = kStart + distance;
        const Stereo audio = render(*instrument, {{kStart, 60, 0.8F, 0.5}}, 19200, {512}, kHalf,
                                    {{kStart, knobOne(0.1)}, {change, knobOne(0.9)}});
        const auto live = [&](int samples) {
            return audio.right[static_cast<std::size_t>(change + samples)];
        };
        INFO(distance);
        CHECK(audio.left[static_cast<std::size_t>(change + 64)] == 0.1F);
        CHECK(live(31) == 0.1F);
        CHECK(live(32 + 48) > 0.1F);
        CHECK(live(32 + 48) < 0.5F); // the half time is 2 ms
        CHECK(live(32 + 96 + 32) > 0.5F);
        CHECK(live(32 + 960) > 0.1F + 0.99F * 0.8F);
        CHECK(live(32 + 960) < 0.9F);
    }
}

TEST_CASE("The effect follows the start, the change and the end of a step value", "[csound][instrument]") {
    const auto instrument = load(makeTestPart("aL = 0", "aL = a(kK1)\naR = a(kK2)"));
    REQUIRE(instrument);
    StepValues other;
    other.value[1] = 1.0;
    other.mask = 0b10;
    const std::vector<StepValueEvent> events = {
        {9600, knobOne(1.0)}, {19200, knobOne(0.0)}, {28800, {}}, {38400, other}};
    const Stereo audio = render(*instrument, {}, 48000, {512}, {0.5, 0.25, 0.5, 0.5}, events);
    const auto left = [&](int sample) { return audio.left[static_cast<std::size_t>(sample)]; };
    const auto right = [&](int sample) { return audio.right[static_cast<std::size_t>(sample)]; };
    const auto near = [](float value, double expected) { return std::abs(value - expected) < 0.01; };
    CHECK(left(9600) == 0.5F);
    CHECK(near(left(9600 + 32 + 960), 1.0));
    CHECK(near(left(19200 + 32 + 960), 0.0));
    CHECK(near(left(28800 + 32 + 960), 0.5));
    CHECK(right(38400) == 0.25F); // the values of knob 1 do not change knob 2
    CHECK(near(right(38400 + 32 + 960), 1.0));

    // A new normal value keeps the slow speed, and a step value covers it.
    const auto slow = render(*instrument, {}, 960 + 32, {512}, {1.0, 0.25, 0.5, 0.5}).left.back();
    CHECK(slow > 0.7F);
    CHECK(slow < 0.8F);
    instrument->reset();
    const std::vector<StepValueEvent> covered = {{0, knobOne(0.75)}};
    render(*instrument, {}, 4800, {512}, {0.5, 0.5, 0.5, 0.5}, covered);
    CHECK(render(*instrument, {}, 4800, {512}, {0.1, 0.5, 0.5, 0.5}, covered).left.back() == 0.75F);
}

TEST_CASE("The normal speed applies again after the change of a step value", "[csound][instrument]") {
    const auto instrument = load(makeTestPart("aL = 0", "aL = a(kK1)\naR = a(kK2)"));
    REQUIRE(instrument);
    render(*instrument, {}, 4800, {512}, {0.0, 0.0, 0.5, 0.5}, {{0, knobOne(0.0)}});
    // 20 ms after the end of the step value, a movement of the user is as slow as without it.
    const Stereo audio = render(*instrument, {}, 960, {960}, {0.0, 0.0, 0.5, 0.5});
    REQUIRE(audio.left.back() == 0.0F);
    const Stereo moved = render(*instrument, {}, 4800, {960}, {1.0, 1.0, 0.5, 0.5});
    CHECK(moved.left == moved.right);

    // A reset also ends the fast speed. The knobs move less than 20 ms after it.
    render(*instrument, {}, 512, {512}, kHalf, {{0, knobOne(0.75)}});
    instrument->reset();
    render(*instrument, {}, 64, {64}, {0.0, 0.0, 0.5, 0.5});
    const Stereo afterReset = render(*instrument, {}, 4800, {960}, {1.0, 1.0, 0.5, 0.5});
    CHECK(afterReset.left == afterReset.right);
}

TEST_CASE("The filters that the reference text recommends for a moving cutoff give no loud click",
          "[csound][instrument][reference]") { // F6
    const auto factorOf = [](const std::string& filter, int pitch, double lowest, double highest) {
        Part part = makeTestPart("aenv linsegr 0, 0.012, 1, 0.25, 0.72, 0.09, 0\nasig vco2 0.3, iFreq, 12\n"
                                 "kcut = kK1\nasig " +
                                 filter + "\naL = asig * aenv\naR = aL");
        part.knobs[0] = testKnob(lowest, highest, 1000);
        part.notes.clear();
        for (int i = 0; i < 4; ++i)
            part.notes.push_back({static_cast<double>(i), 1.0, pitch, 0.9});
        return clickFactor(part, 0);
    };
    const std::string text = backend().referenceText();
    const auto entryHas = [&text](const std::string& opcode, const std::string& rule) {
        const std::size_t start = text.find("\n- " + opcode + " (");
        REQUIRE(start != std::string::npos);
        return text.substr(start, text.find('\n', start + 1) - start).find(rule) != std::string::npos;
    };
    CHECK(factorOf("butterlp asig, kcut", 33, 80, 2500) > 1000.0); // so this test can see a click
    for (const auto& [opcode, filter] : {std::pair{"butterlp", "zdf_2pole asig, kcut, 0.7071"},
                                         {"butterhp", "zdf_2pole asig, kcut, 0.7071, 1"},
                                         {"butterbp", "zdf_2pole asig, kcut, 5, 3"},
                                         {"butterbr", "zdf_2pole asig, kcut, 5, 4"}}) {
        INFO(opcode << ": " << filter);
        CHECK(entryHas(opcode, "write " + std::string(filter)));
        // A dark or a narrow sound has very small jumps, and a brighter sound has larger ones. So the factor
        // is not 1 here.
        CHECK(factorOf(filter, 33, 80, 2500) < 7.0);
        CHECK(factorOf(filter, 60, 300, 9000) < 7.0);
    }
    CHECK(entryHas("tbvcf", "If xcf moves, write a(kcut)"));
    CHECK(factorOf("tbvcf asig, a(kcut), 0.3, 0.3, 0.3", 33, 200, 2500) < 7.0);
    CHECK(entryHas("eqfil", "if it moves, use pareq"));
    CHECK(factorOf("pareq asig, kcut, 3, 1", 33, 80, 2500) < 7.0);
    CHECK(entryHas("skf", "Only for a fixed xcf"));
    // moogvcf starts to oscillate with a high resonance. A larger range of the knob gives larger jumps.
    CHECK(entryHas("moogvcf", "xres only 0 to 0.8: with more, it can whistle"));
    const double wide = factorOf("zdf_2pole asig, kcut, 0.7071", 33, 80, 10000);
    CHECK(factorOf("moogvcf asig, kcut, 0.8", 33, 80, 10000) < 1.5 * wide);
    CHECK(factorOf("moogladder asig, kcut, 0.95", 33, 80, 10000) < 1.5 * wide);
    CHECK(factorOf("moogvcf asig, kcut, 0.9", 33, 80, 10000) > 2.0 * wide);
}

TEST_CASE("Step values stay in the range of their knob", "[csound][instrument]") {
    const auto instrument = load(makeTestPart("aL = iK1\naR = iK2"));
    REQUIRE(instrument);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto level = [&](double first, double second) {
        instrument->reset();
        const Stereo audio = render(*instrument, {{0, 60, 0.8F, 0.05}}, 1024, {512}, kHalf,
                                    {{0, {{first, second, 0.0, 0.0}, 0b11}}});
        return std::pair{audio.left[500], audio.right[500]};
    };
    CHECK(level(50.0, -50.0) == std::pair{1.0F, 0.0F});
    CHECK(level(nan, 0.25) == std::pair{0.5F, 0.25F});
    // Two active steps in one frame: both notes get the values of the later step.
    instrument->reset();
    const std::vector<NoteEvent> notes = {{0, 60, 0.8F, 0.02}, {1000, 60, 0.8F, 0.02}};
    const Stereo audio = render(*instrument, notes, 2048, {512}, kHalf,
                                {{993, knobOne(0.25)}, {1010, knobOne(0.75)}});
    CHECK(audio.left[500] == 0.5F);
    CHECK(audio.left[1500] == 0.75F);
}

TEST_CASE("Step values do not depend on the block size, and a reset gives the same samples",
          "[csound][instrument]") { // H3, C9
    for (const TrackVersion& version : backend().examples()) {
        INFO(version.part.title);
        const Part& part = version.part;
        std::vector<StepValueEvent> values;
        for (int step = 0; step < 16; ++step) {
            StepValues next;
            next.mask = static_cast<std::uint16_t>(step % 5 == 4 ? 0 : 1 + step * 7 % 15);
            for (std::size_t i = 0; i < part.knobs.size(); ++i)
                if (next.has(i))
                    next.value[i] = step % 2 == 0 ? part.knobs[i].min : part.knobs[i].max;
            values.push_back({step * 6000 + step * 7 % 32, next});
        }
        const auto knobs = startValues(part);
        const auto instrument = load(part);
        REQUIRE(instrument);
        const Stereo reference = render(*instrument, eventsOf(part), 96000, {512}, knobs, values);
        CHECK_FALSE(reference == render(*load(part), eventsOf(part), 96000, {512}, knobs));
        const std::vector<int> sizes = {1, 7, 64, 513, 31, 33};
        CHECK(reference == render(*load(part), eventsOf(part), 96000, sizes, knobs, values));
        render(*instrument, eventsOf(part), 10007, {512}, knobs, values); // the values of a step act now
        instrument->reset();
        CHECK(reference == render(*instrument, eventsOf(part), 96000, {4096}, knobs, values));
        CHECK_FALSE(instrument->failed());
    }
}

TEST_CASE("New notes in an instrument that plays sound as after a new load", "[csound][instrument]") { // H3
    for (const TrackVersion& version : backend().examples()) {
        INFO(version.part.title);
        Part empty = version.part; // as after the user removed all notes
        empty.notes.clear();
        const auto edited = load(empty);
        const auto loaded = load(version.part);
        REQUIRE(edited);
        REQUIRE(loaded);
        const auto knobs = startValues(empty);
        const auto events = eventsOf(version.part);
        CHECK(render(*edited, events, 96000, {512}, knobs) == render(*loaded, events, 96000, {512}, knobs));
    }
}

TEST_CASE("The measurement of the load plays the step values", "[csound][instrument]") {
    // Each voice does 100 times more work while knob 1 is high.
    std::string voice = "aL oscili 0.2, iFreq\nif kK1 > 0.5 then\n";
    for (int i = 0; i < 100; ++i)
        voice += "a1 tonex aL, 500, 8\n";
    Part part = makeTestPart(voice + "aL = aL + a1 * 0.00001\nendif\naR = aL");
    part.knobs[0] = testKnob(0.0, 1.0, 0.0);
    part.notes = {{0.0, 8.0, 60, 0.8}, {0.0, 8.0, 64, 0.8}};
    const auto loadOf = [&] { return backend().load(part, 120.0, {.measureLoad = true}).cpuLoad; };
    const double normal = loadOf();
    for (const int step : {0, 4}) {
        CAPTURE(step);
        StepSettings settings;
        settings.step = step;
        settings.values[0] = 1.0;
        settings.condition = StepCondition{StepCondition::Kind::first, 50, 1, 2, true}; // it does not count
        part.stepSettings = {settings};
        part.mutedSteps = {step}; // the user can switch it on
        CHECK(loadOf() > 5.0 * normal);
    }
}
