// The bar lines and the ring buffer of the recorder (requirement A4). Each output sample has its own value,
// so a test sees each sample that is missing, double or at a wrong place.
#include "plugin/InternalTransport.h"
#include "standalone/BarCapture.h"
#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <thread>
#include <vector>

using namespace octet;
using Phase = BarCapture::Phase;

namespace {

/// A transport with an output, and a writer that reads all ready frames.
class Player {
public:
    Player(double sampleRate, double tempo, int latency = 0) : sampleRate_(sampleRate), latency_(latency) {
        transport.setTempo(tempo);
        capture.prepare(sampleRate);
    }

    void arm() { capture.arm(latency_); }
    void start() {
        transport.play();
        origin_ = numPlayed_;
    }
    void playBlock(int numSamples) {
        left_.resize(static_cast<std::size_t>(numSamples));
        right_.resize(left_.size());
        for (std::size_t i = 0; i < left_.size(); ++i) {
            left_[i] = static_cast<float>(++numPlayed_);
            right_[i] = -left_[i];
        }
        capture.takeOutput(transport.advance(sampleRate_, numSamples), {left_.data(), right_.data()},
                           numSamples);
        if (isWriterActive)
            readAll();
    }
    /// Until the output has this number of samples.
    void playTo(std::int64_t position, int blockSize = 512) {
        while (numPlayed_ < position)
            playBlock(static_cast<int>(std::min<std::int64_t>(position - numPlayed_, blockSize)));
    }

    void readAll() {
        for (int count = 0;; capture.consume(count)) {
            const auto ready = capture.peek(count);
            if (count == 0)
                return;
            frames.insert(frames.end(), ready.left, ready.left + count);
            areChannelsEqual &= std::equal(ready.left, ready.left + count, ready.right,
                                           [](float left, float right) { return left == -right; });
        }
    }

    /// The position of a bar line in the output.
    std::int64_t line(int bar) const {
        return origin_ + std::llround(bar * 240.0 * sampleRate_ / transport.tempo());
    }
    /// The recording has exactly the bars from one line to a different one.
    void checkBars(int fromLine, int toLine) const {
        const auto start = line(fromLine);
        const auto numFrames = line(toLine) - start;
        CHECK(capture.phase() == Phase::done);
        CHECK(capture.bars() == toLine - fromLine);
        CHECK(areChannelsEqual);
        REQUIRE(static_cast<std::int64_t>(frames.size()) == numFrames);
        std::int64_t wrong = 0;
        for (std::int64_t i = 0; i < numFrames; ++i)
            wrong += frames[static_cast<std::size_t>(i)] != static_cast<float>(start + latency_ + i + 1);
        CHECK(wrong == 0);
    }

    InternalTransport transport;
    BarCapture capture;
    std::vector<float> frames; // that the writer read, without the right channel
    bool areChannelsEqual = true;
    bool isWriterActive = true;

private:
    double sampleRate_;
    int latency_;
    std::int64_t numPlayed_ = 0;
    std::int64_t origin_ = 0; // the position of beat 0 in the output
    std::vector<float> left_, right_;
};

} // namespace

// --- exact frames ---

TEST_CASE("A recording has each sample of its bars exactly one time") { // A4
    const double tempo = GENERATE(60.0, 97.3, 120.0, 180.0);
    const double sampleRate = GENERATE(44100.0, 48000.0, 96000.0);
    const int blockSize = GENERATE(1, 17, 512, 4096);
    const int latency = GENERATE(0, 32);
    CAPTURE(tempo, sampleRate, blockSize, latency);
    Player player(sampleRate, tempo, latency);
    const int fromLine = GENERATE(0, 1);
    if (fromLine == 0) { // from a stopped transport
        player.arm();
        player.playBlock(blockSize);
        REQUIRE(player.capture.phase() == Phase::waiting);
        player.start();
    } else { // from the next bar line
        player.start();
        player.playTo(player.line(1) / 3, blockSize);
        player.arm();
    }
    player.playTo(player.line(fromLine + 1) + 10000, blockSize);
    CHECK(player.capture.phase() == Phase::recording);
    CHECK(player.capture.bars() == 1);
    player.capture.requestEnd();
    player.playTo(player.line(fromLine + 2) + 2 * 4096, blockSize);
    CHECK(player.capture.end() == CaptureEnd::pressed);
    player.checkBars(fromLine, fromLine + 2);
}

TEST_CASE("The rounding of 200 bars does not add up") { // A4
    Player player(44100.0, 97.3);
    player.arm();
    player.start();
    player.playTo(player.line(199) + 1000, 4096);
    player.capture.requestEnd();
    player.playTo(player.line(200) + 4096, 4096);
    CHECK(player.capture.phase() == Phase::done);
    CHECK(player.capture.bars() == 200);
    CHECK(static_cast<std::int64_t>(player.frames.size()) ==
          std::llround(200 * (4 * 60.0 * 44100.0 / 97.3)));
}

// --- start ---

TEST_CASE("A recording that waits exactly on a bar line starts there") { // A4
    Player player(48000.0, 120.0, 32);
    player.start();
    player.playTo(player.line(2), 500);
    player.arm();
    player.playTo(player.line(2) + 100);
    player.capture.requestEnd();
    player.playTo(player.line(3) + 100);
    player.checkBars(2, 3);
}

TEST_CASE("A bar line that rounds to the first sample of the next block starts there") { // A4
    Player player(44100.0, 97.3); // the line is at 108776.98 samples
    const auto line = player.line(1);
    REQUIRE(line == 108777);
    player.start();
    player.playTo(1000);
    player.arm();
    SECTION("the line is the first sample of a block") {
        player.playTo(line);
        CHECK(player.capture.phase() == Phase::waiting);
    }
    SECTION("the line is the last sample of a block") {
        player.playTo(line + 1);
        CHECK(player.capture.phase() == Phase::recording);
    }
    SECTION("the recording starts to wait at the first sample") {
        player.capture.interrupt(CaptureEnd::closed);
        player.capture.release();
        player.playTo(line);
        player.arm();
    }
    player.playTo(line + 10);
    player.capture.requestEnd();
    player.playTo(player.line(2) + 10);
    player.checkBars(1, 2);
}

// --- end request ---

TEST_CASE("An end request before the first bar line cancels the recording") { // A4
    Player player(48000.0, 120.0, 32);
    const bool isPlaying = GENERATE(false, true);
    if (isPlaying) {
        player.start();
        player.playTo(1000);
    }
    player.arm();
    player.playTo(2000);
    CHECK(player.capture.phase() == Phase::waiting);
    player.capture.requestEnd();
    player.playTo(3000);
    CHECK(player.capture.phase() == Phase::done);
    CHECK(player.capture.end() == CaptureEnd::cancelled);
    CHECK(player.capture.bars() == 0);
    CHECK(player.frames.empty());
}

TEST_CASE("An end request exactly on a bar line ends there") { // A4
    const int latency = GENERATE(0, 32);
    const int samplesAfterLine = GENERATE(0, 1);
    Player player(48000.0, 120.0, latency);
    player.arm();
    player.start();
    player.playTo(player.line(2) + samplesAfterLine);
    player.capture.requestEnd();
    player.playBlock(1);
    CHECK(player.capture.phase() == (latency == 0 && samplesAfterLine == 0 ? Phase::done : Phase::ending));
    player.playTo(player.line(3) + 100);
    CHECK(player.capture.end() == CaptureEnd::pressed);
    player.checkBars(0, samplesAfterLine == 0 ? 2 : 3);
}

TEST_CASE("The writer never gets a part of a bar") { // A4
    Player player(48000.0, 120.0);
    player.arm();
    player.start();
    player.playTo(player.line(1) - 1);
    CHECK(player.capture.readyFrames() == 0);
    player.playTo(player.line(1));
    CHECK(player.capture.readyFrames() == player.line(1));
    player.playTo(player.line(2) - 1);
    CHECK(player.capture.readyFrames() == player.line(1));
}

// --- stop and jump ---

TEST_CASE("After a stop, the recording ends at the last full bar") { // A4
    const int latency = 32;
    const int samplesAfterLine = GENERATE(0, 1, 31, 32, 5000);
    const bool isEnding = GENERATE(false, true);
    CAPTURE(samplesAfterLine, isEnding);
    Player player(48000.0, 97.3, latency);
    player.arm();
    player.start();
    player.playTo(player.line(1) + 5000);
    if (isEnding && samplesAfterLine < 5000) // the press is for line 2
        player.capture.requestEnd();
    player.playTo(player.line(2) + samplesAfterLine);
    player.transport.stop();
    player.playBlock(8);
    // The last samples of the bar come after the stop, because the sound is later than the position.
    const bool isComplete = samplesAfterLine + 8 >= latency;
    CHECK(player.capture.phase() == (isComplete ? Phase::done : Phase::ending));
    player.playBlock(8);
    player.transport.play(); // a new start does not change the end
    player.playBlock(100);
    player.checkBars(0, 2);
    CHECK(player.capture.end() ==
          (isEnding && samplesAfterLine < 5000 ? CaptureEnd::pressed : CaptureEnd::stopped));
}

TEST_CASE("A stop before the requested end keeps only the full bars") { // A4
    Player player(48000.0, 120.0, 32);
    player.arm();
    player.start();
    player.playTo(player.line(1) + 5000);
    player.capture.requestEnd();
    player.playTo(player.line(1) + 6000);
    CHECK(player.capture.phase() == Phase::ending);
    player.transport.stop();
    player.playBlock(100);
    CHECK(player.capture.end() == CaptureEnd::stopped);
    player.checkBars(0, 1);
}

TEST_CASE("A stop without a full bar gives no frames") { // A4
    Player player(48000.0, 120.0, 32);
    SECTION("in bar 1") {
        player.arm();
        player.start();
        player.playTo(player.line(1) - 1);
    }
    SECTION("before the first bar line") {
        player.start();
        player.playTo(1000);
        player.arm();
        player.playTo(2000);
    }
    player.transport.stop();
    player.playBlock(100);
    CHECK(player.capture.phase() == Phase::done);
    CHECK(player.capture.end() == CaptureEnd::stopped);
    CHECK(player.capture.bars() == 0);
    CHECK(player.frames.empty());
}

TEST_CASE("A jump or a new tempo ends the recording at the last full bar") { // A4
    Player player(48000.0, 120.0, 32);
    const auto lineTwo = player.line(2);
    player.arm();
    player.start();
    player.playTo(lineTwo + 1000);
    SECTION("a stop and a start between two blocks") {
        player.transport.stop();
        player.transport.play();
    }
    SECTION("a small jump") {
        const double beatsPerSample = 120.0 / 60.0 / 48000.0;
        player.transport.setPosition(player.transport.position() + 1.5 * beatsPerSample);
    }
    SECTION("a new tempo") {
        player.transport.setTempo(121.0);
    }
    player.playBlock(100);
    player.transport.setTempo(120.0); // the calculation of the test uses it
    CHECK(player.capture.end() == CaptureEnd::jumped);
    player.checkBars(0, 2);
}

// --- interruption and a slow writer ---

TEST_CASE("An interruption ends the recording at the last full bar in the ring buffer") { // A4
    const auto cause = GENERATE(CaptureEnd::audioChanged, CaptureEnd::sessionChanged);
    Player player(48000.0, 120.0, 32);
    player.arm();
    player.transport.play();
    // At the sample 31 after the line, the last sample of the second bar is not there yet.
    const int samplesAfterLine = GENERATE(31, 32);
    player.playTo(player.line(2) + samplesAfterLine);
    if (cause == CaptureEnd::audioChanged)
        player.capture.audioInterrupted();
    else
        player.capture.interrupt(cause);
    CHECK(player.capture.end() == cause);
    player.playBlock(1000); // it has no effect
    player.checkBars(0, samplesAfterLine == 31 ? 1 : 2);
    player.capture.interrupt(CaptureEnd::closed);
    CHECK(player.capture.end() == cause); // the first cause stays
}

TEST_CASE("If nobody reads the ring buffer, the recording ends at the last full bar") { // A4
    Player player(48000.0, 97.3, 32);
    player.isWriterActive = false;
    player.arm();
    player.start();
    player.playTo(20 * 48000);
    CHECK(player.capture.end() == CaptureEnd::tooSlow);
    player.readAll();
    player.checkBars(0, 4); // 9.9 seconds. The ring buffer has 12 seconds
}

TEST_CASE("A new recording can start directly after the end of the last one") { // A4
    // The audio thread can still be in the block that ended the recording. The wrong result, a jump, is very
    // rare. The thread sanitizer finds the cause in a build without optimization.
    constexpr int kBlock = 64;
    BarCapture capture;
    capture.prepare(48000.0);
    std::atomic<bool> isRunning{true};
    std::thread audio([&] {
        std::vector<float> samples(kBlock, 0.5f);
        InternalTransport transport;
        transport.setTempo(180.0);
        transport.play();
        while (isRunning)
            capture.takeOutput(transport.advance(48000.0, kBlock), {samples.data(), samples.data()}, kBlock);
    });
    int numJumps = 0;
    for (int i = 0; i < 300; ++i) {
        capture.arm(0);
        const bool isCancelled = i % 3 == 0;
        while (!isCancelled && capture.phase() == Phase::waiting) {
        }
        capture.requestEnd();
        while (capture.phase() != Phase::done) {
            int count = 0;
            capture.peek(count);
            capture.consume(count);
        }
        numJumps += capture.end() == CaptureEnd::jumped;
        capture.release();
    }
    isRunning = false;
    audio.join();
    CHECK(numJumps == 0);
}

TEST_CASE("A capture can record again after its release") { // A4
    Player player(48000.0, 120.0);
    player.playBlock(100);
    CHECK(player.capture.phase() == Phase::idle);
    player.capture.interrupt(CaptureEnd::stopped); // nothing to end
    CHECK(player.capture.phase() == Phase::idle);
    player.arm();
    player.capture.requestEnd();
    player.playBlock(100);
    REQUIRE(player.capture.phase() == Phase::done);
    player.capture.release();
    CHECK(player.capture.phase() == Phase::idle);

    Player other(48000.0, 120.0);
    other.start();
    for (int i = 0; i < 2; ++i) { // the second recording starts in the middle of the ring buffer
        other.arm();
        other.playTo(other.line(4 * i + 3) + 100);
        other.capture.requestEnd();
        other.playTo(other.line(4 * i + 4));
        other.checkBars(4 * i, 4 * i + 4);
        other.frames.clear();
        other.capture.release();
    }
}
