// H7 with the real backend: the audio thread plays while the user changes tracks.
#include "AllocationWatch.h"
#include "octet/core/SessionController.h"
#include "octet/csound/CsoundBackend.h"
#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

using namespace octet;
using octet::test::AllocationWatch;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 256;
constexpr double kTempo = 120.0;

struct Playback {
    std::atomic<bool> userIsDone{false};
    std::atomic<double> beat{0.0};
    float peak = 0.0f;
    double quietBeats = 0.0; // the longest time without sound on the main output
};

/// Plays at least 16 bars, and continues until the user is done.
void play(Engine& engine, Playback& playback) {
    std::vector<float> left(kBlockSize), right(kBlockSize), slotLeft(kBlockSize), slotRight(kBlockSize);
    OutputBuffers out;
    out.main = {left.data(), right.data()};
    out.slots[1] = {slotLeft.data(), slotRight.data()};
    Transport transport;
    transport.playing = true;
    transport.tempo = kTempo;
    double lastSound = 0.0;
    const AllocationWatch watch;
    while (transport.beat < 16 * kBeatsPerBar || !playback.userIsDone.load(std::memory_order_relaxed)) {
        engine.process(transport, out, kBlockSize);
        transport.beat += kBlockSize * kTempo / 60.0 / kSampleRate;
        playback.beat.store(transport.beat, std::memory_order_relaxed);
        for (std::size_t i = 0; i < left.size(); ++i) {
            const float level = std::max(std::abs(left[i]), std::abs(right[i]));
            playback.peak = std::isfinite(level) ? std::max(playback.peak, level) : 1e9f;
            if (level > 1e-3f)
                lastSound = transport.beat;
        }
        playback.quietBeats = std::max(playback.quietBeats, transport.beat - lastSound);
    }
}

/// Does the work of the 30 Hz timer until the condition is true.
template <typename Condition> bool updateUntil(SessionController& controller, Condition condition) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!condition()) {
        if (std::chrono::steady_clock::now() > end)
            return false;
        controller.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}

} // namespace

TEST_CASE("The audio thread does not allocate while the user imports a part and changes a version") { // H7
    BackendRegistry registry;
    registry.add(makeCsoundBackend());
    const auto examples = registry.all().front()->examples();
    REQUIRE(examples.size() > 4);
    Engine engine;
    engine.prepare(kSampleRate, kBlockSize);
    SessionController controller(registry, engine);
    controller.loadExampleSession();
    controller.prepare({kSampleRate, kBlockSize});
    const auto id = controller.session().tracks[1].id;
    const auto currentVersion = [&] { return controller.session().find(id)->currentVersion; };

    Playback playback;
    std::thread audio([&] { play(engine, playback); });

    controller.importPart(id, writePart(examples[4].part, "a different sound"));
    const bool imported = updateUntil(controller, [&] { return currentVersion() == 1; });
    controller.selectVersion(id, 0);
    const bool changedBack = updateUntil(controller, [&] { return currentVersion() == 0; });
    controller.setScale({7, ScaleType::major});
    controller.setKnobPosition(id, 0, 0.9, true);
    controller.toggleStep(controller.session().tracks[0].id, 0);
    controller.removeTrack(controller.session().tracks[2].id);
    controller.undoRemove();
    const bool restored = updateUntil(controller, [&] { return !controller.isBusy(); });
    const double beatAtEnd = playback.beat;
    playback.userIsDone = true;
    audio.join();

    INFO("The user was done at beat " << beatAtEnd);
    CHECK(imported);
    CHECK(changedBack);
    CHECK(restored);
    CHECK(beatAtEnd > 0.0);
    CHECK(AllocationWatch::allocations() == 0);
    CHECK(AllocationWatch::frees() == 0);
    CHECK(playback.peak > 0.1f);
    CHECK(playback.peak <= 1.0f);
    CHECK(playback.quietBeats < 1.0); // the other tracks do not stop (G9)
    for (const Track& track : controller.session().tracks)
        CHECK(controller.status(track.id).phase == TrackPhase::ready);
}
