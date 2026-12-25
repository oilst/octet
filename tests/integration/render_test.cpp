// The complete path with the real backend: session, controller, Csound, engine.
#include "FakeBackend.h"
#include "OfflineRenderer.h"
#include "octet/core/SessionCodec.h"
#include "octet/core/SessionController.h"
#include "octet/csound/CsoundBackend.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

using namespace octet;

namespace {

BackendRegistry& registry() {
    static BackendRegistry instance;
    if (instance.all().empty())
        instance.add(makeCsoundBackend());
    return instance;
}

Session exampleSession() {
    Engine engine;
    SessionController controller(registry(), engine);
    controller.loadExampleSession();
    return controller.session();
}

/// The example session after the user changed something of each kind.
Session editedSession() {
    Session session = exampleSession();
    session.tempo = 97.3;
    session.scale = {2, ScaleType::dorian};
    session.bars = 2;
    session.tracks[0].volume = 0.631;
    session.tracks[0].current()->part.mutedSteps = {0, 5, 12};
    session.tracks[1].pan = -0.37;
    session.tracks[1].current()->part.knobs[0].value = 1234.5678;
    session.tracks[1].current()->part.knobs[0].locked = true;
    session.tracks[2].current()->part.knobs[2].value = 0.71;
    session.tracks[3].mute = true;
    std::swap(session.tracks[0], session.tracks[2]);
    return session;
}

struct Audio {
    std::array<std::vector<float>, 2 * (kMaxTracks + 1)> channels; // the slots, then the main output
    bool operator==(const Audio&) const = default;

    const std::vector<float>& mainLeft() const { return channels[2 * kMaxTracks]; }
    float peak() const {
        float highest = 0.0f;
        for (const auto& channel : channels)
            for (const float sample : channel)
                highest = std::max(highest, std::isfinite(sample) ? std::abs(sample) : 1e9f);
        return highest;
    }
};

Audio render(const Session& session, std::vector<int> blockSizes, double sampleRate = 48000.0) {
    Audio audio;
    OfflineOptions options;
    options.sampleRate = sampleRate;
    options.blockSizes = std::move(blockSizes);
    const auto result = renderOffline(registry(), session, options, [&](const OutputBuffers& out, int count) {
        const auto keep = [&](std::size_t index, const StereoBuffer& source) {
            auto& left = audio.channels[2 * index];
            auto& right = audio.channels[2 * index + 1];
            left.insert(left.end(), source.left, source.left + count);
            right.insert(right.end(), source.right, source.right + count);
        };
        for (std::size_t slot = 0; slot < out.slots.size(); ++slot)
            keep(slot, out.slots[slot]);
        keep(out.slots.size(), out.main);
    });
    REQUIRE(result.problems.empty());
    return audio;
}

// CHECK(a == b) prints all samples if it fails.
bool isEqual(const Audio& a, const Audio& b) {
    return a == b;
}

} // namespace

TEST_CASE("The example session gives the same samples in each render") { // H3
    const Session session = exampleSession();
    const Audio first = render(session, {512});
    CHECK(first.mainLeft().size() == 8 * 48000);
    CHECK(first.peak() > 0.1f);
    CHECK(isEqual(first, render(session, {512})));
}

TEST_CASE("The samples do not depend on the block size") { // H3, C9
    const Session session = GENERATE(exampleSession(), editedSession());
    const Audio expected = render(session, {512});
    CHECK(isEqual(expected, render(session, {64})));
    CHECK(isEqual(expected, render(session, {4096})));
    CHECK(isEqual(expected, render(session, {17, 1, 480, 33, 1024, 7, 256})));
}

TEST_CASE("A session that was saved and opened gives the same samples") { // H6, G12
    const Session session = editedSession();
    const auto loaded = loadSession(saveSession(session));
    REQUIRE(loaded.session);
    CHECK(*loaded.session == session);
    const Audio expected = render(session, {512});
    CHECK(isEqual(expected, render(*loaded.session, {512})));
    CHECK_FALSE(isEqual(expected, render(exampleSession(), {512})));
}

TEST_CASE("No output goes above full scale") { // Q7, G8
    Session session = exampleSession();
    for (Track& track : session.tracks)
        track.volume = 1.0;
    session.tempo = GENERATE(60.0, 120.0, 180.0);
    const double sampleRate = GENERATE(44100.0, 96000.0);
    const float peak = render(session, {512}, sampleRate).peak();
    CHECK(peak > 0.5f);
    CHECK(peak <= 1.0f);
}

TEST_CASE("An offline render keeps a track that is slower than real time") { // H3
    struct SlowBackend final : test::FakeBackend {
        LoadResult load(const Part&, double, const PlaybackSettings& settings) override {
            test::FakeInstrument::Options options;
            options.sound = test::FakeSound::constant;
            options.onRender = [rate = settings.sampleRate](int samples) {
                const auto start = std::chrono::steady_clock::now();
                while (std::chrono::steady_clock::now() - start <
                       std::chrono::duration<double>(1.5 * samples / rate)) {
                }
            };
            return {std::make_unique<test::FakeInstrument>(options), {}, 0.0};
        }
    };
    BackendRegistry backends;
    backends.add(std::make_unique<SlowBackend>());
    Session session = makeNewSession("fake");
    session.bars = 1;
    session.tempo = 180.0;
    session.tracks[0].versions = {backends.all()[0]->examples()[0]};
    session.tracks[0].currentVersion = 0;

    float lastLevel = 0.0f;
    const auto result = renderOffline(backends, session, {}, [&](const OutputBuffers& out, int count) {
        lastLevel = std::abs(out.slots[0].left[count - 1]);
    });
    CHECK(result.problems.empty());
    CHECK(lastLevel > 0.1f);
}

TEST_CASE("The file examples/default.octet is the example session") {
    std::ifstream file(std::filesystem::path(OCTET_SOURCE_DIR) / "examples/default.octet");
    std::ostringstream text;
    text << file.rdbuf();
    const auto loaded = loadSession(text.str());
    REQUIRE(loaded.session);
    CHECK(*loaded.session == exampleSession()); // If this fails, run octet_render --write-example again.
}
