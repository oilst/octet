// The complete path with the real backend: session, controller, Csound, engine.
#include "FakeBackend.h"
#include "FakeClock.h"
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
    session.tracks[1].current()->part.knobs[12].value = 1234.5678;
    session.tracks[1].current()->part.knobs[12].locked = true;
    session.tracks[2].current()->part.knobs[10].value = 0.71;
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

/// The path starts at the folder of the project.
std::string readFile(const std::string& path) {
    std::ifstream file(std::filesystem::path(OCTET_SOURCE_DIR) / path);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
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

TEST_CASE("Two renders with probabilities and step values are equal") { // H3, F6
    Session session = exampleSession();
    session.bars = 2;
    for (Track& track : session.tracks) {
        Part& part = track.current()->part;
        for (int step = 0; step < 16; ++step) {
            StepSettings settings;
            settings.step = step;
            settings.shift = step % 3 == 0 ? -0.25 : 0.0;
            settings.condition =
                StepCondition{StepCondition::Kind::probability, 30 + step * 4, 1, 2, step % 5 == 0};
            const auto knob = static_cast<std::size_t>(step) % part.knobs.size();
            settings.values[knob] = part.knobs[knob].fromNormalised(step / 15.0);
            if (step % 4 == 1)
                settings.retrig = Retrig{RetrigRate::r32t, 2, -0.5};
            part.stepSettings.push_back(settings);
        }
    }
    const auto loaded = loadSession(saveSession(session));
    REQUIRE(loaded.session);
    const Audio expected = render(session, {512});
    CHECK(isEqual(expected, render(*loaded.session, {512})));
    CHECK(isEqual(expected, render(session, {17, 1, 480, 33, 1024, 7, 256})));
    for (Track& track : session.tracks)
        track.id += 100; // different sequences of the probabilities
    CHECK_FALSE(isEqual(expected, render(session, {512})));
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

TEST_CASE("The knobs of the example session cannot make an output go above full scale") { // Q7, F7
    Session session = exampleSession();
    const double position = GENERATE(0.0, 1.0);
    for (Track& track : session.tracks) {
        track.volume = 1.0;
        for (Knob& knob : track.current()->part.knobs)
            knob.value = knob.fromNormalised(position);
    }
    const Audio audio = render(session, {512});
    CHECK(audio.peak() > 0.05f);
    CHECK(audio.peak() <= 1.0f); // also not NaN or infinite, see peak()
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

TEST_CASE("The file examples/default.groovelm is the example session") {
    const std::string text = readFile("examples/default.groovelm");
    const auto loaded = loadSession(text);
    REQUIRE(loaded.session);
    // If one of these checks fails, run octet_render --write-example again.
    CHECK(*loaded.session == exampleSession());
    CHECK(text == saveSession(exampleSession()) + "\n");
}

TEST_CASE("The sessions of the versions 1 and 2 give the same samples, also after a save") { // D4, H6, F7
    const auto open = [](const std::string& path, const std::string& version) {
        const std::string text = readFile(path);
        REQUIRE(text.find("\"version\": " + version + ",") != std::string::npos);
        const auto result = loadSession(text);
        REQUIRE(result.session);
        for (const Track& track : result.session->tracks)
            CHECK(track.current()->part.knobs.size() == 4);
        return *result.session;
    };
    const Session first = open("tests/integration/session-v1.octet", "1");
    const Session second = open("tests/integration/session-v2.octet", "2");
    const Audio expected = render(second, {512});
    CHECK(expected.peak() > 0.1f);
    CHECK(isEqual(expected, render(first, {512})));
    const std::string saved = saveSession(second);
    CHECK(saved.find("\"version\": 3,") != std::string::npos);
    CHECK(loadSession(saved).session == second);
    CHECK(isEqual(expected, render(*loadSession(saved).session, {512})));
}

TEST_CASE("A track with large voices still loads after a dense retrig (F6)") {
    // The check accepts the part. With the retrig, the estimate of its voices is larger than the memory.
    Part part;
    part.title = "Echo";
    part.pitched = false;
    part.bars = 1;
    part.steps = kStepsPerBar;
    part.notes = {{0.0, 0.2, 60, 0.8}, {1.0, 0.2, 62, 0.8}, {2.0, 0.2, 64, 0.8}, {3.0, 0.2, 65, 0.8}};
    part.code = {{"voice", "aenv linsegr 0, 0.002, 1, 0.1, 0\n"
                           "a1 vco2 0.2 * iVel * (0.3 + kK1), iFreq * (1 + kK2)\n"
                           "a2 vdelay3 a1, a(200), 1500\n"
                           "a3 vdelay3 a1, a(300), 1500\n"
                           "aL = (a1 + a2 * 0.5) * aenv * (0.3 + kK3)\n"
                           "aR = (a1 + a3 * 0.5) * aenv * (0.3 + kK4)"}};
    for (Knob& knob : part.knobs)
        knob = {"Knob", 0.0, 1.0, 0.5, 0.5, ""};
    Engine engine;
    engine.prepare(48000.0, 512);
    SessionController controller(registry(), engine, test::FakeClock::now);
    const std::uint64_t id = controller.session().tracks[0].id;
    controller.importPart(id, writePart(part, ""));
    controller.waitUntilIdle();
    INFO(controller.status(id).message);
    REQUIRE(controller.status(id).phase == TrackPhase::ready);

    const auto addRoll = [](PatternData& data, const Scale&) {
        return setRetrig(data, 12, Retrig{RetrigRate::r64, 4, -0.5});
    };
    REQUIRE(controller.editPattern({id, 1}, 0, addRoll).changed);
    test::FakeClock::moveSeconds(2.1);
    controller.update();
    controller.waitUntilIdle();
    CHECK(controller.status(id).phase == TrackPhase::ready);
    CHECK(controller.status(id).message.empty());
    controller.prepare({96000.0, 512});
    controller.prepare({48000.0, 512});
    CHECK(controller.status(id).phase == TrackPhase::ready);

    const auto saved = loadSession(saveSession(controller.session()));
    REQUIRE(saved.session);
    controller.replaceSession(*saved.session);
    controller.waitUntilIdle();
    CHECK(controller.status(controller.session().tracks[0].id).phase == TrackPhase::ready);
    CHECK(render(controller.session(), {512}).peak() > 0.01f);
}
