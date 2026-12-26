// The processor as a host uses it (requirements H1 to H8, T3).
#include "AllocationWatch.h"
#include "FakeInstrument.h"
#include "LockWatch.h"
#include "ShellTestSupport.h"
#include "octet/core/PartJson.h"
#include "standalone/BarCapture.h"
#include "ui/TrackActions.h"
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <thread>

using namespace octet;
using namespace octet::test;
using Param = PluginProcessor::Param;

namespace {

/// Knob 1 is the level of a sound that never stops. The notes have no sound.
TrackVersion levelVersion(int number, const char* gain, double knob) {
    const std::string level = std::string("a(kK1) * ") + gain;
    TrackVersion version;
    version.number = number;
    version.backendId = "csound";
    version.prompt = "a level";
    version.part.title = "Level";
    version.part.bars = 1;
    version.part.steps = kStepsPerBar;
    version.part.code = {{"voice", "aL = 0\naR = 0"}, {"fx", "aL = " + level + "\naR = " + level}};
    version.part.notes = {{0.0, 1.0, 60, 0.8}};
    for (auto& entry : version.part.knobs)
        entry.label = "Knob";
    version.part.knobs[0].def = version.part.knobs[0].value = knob;
    return version;
}

std::string withTempo(const Host& host, double tempo) {
    auto session = host.session();
    session.tempo = tempo;
    return saveSession(session);
}

/// A state from a later version of GrooveLM.
std::string newerState(const Host& host) {
    const std::string text = host.processor->saveSessionText();
    const auto key = text.find("\"version\"");
    REQUIRE(key != std::string::npos);
    auto changed = text;
    changed.replace(text.find_first_of("0123456789", key), 1, "9");
    return changed;
}

} // namespace

// --- reset ---

TEST_CASE("After a reset the plugin plays the same samples as a new plugin") { // H3
    const int samplesBefore = GENERATE(48000, 100001); // the second one ends in the middle of a frame
    Host fresh;
    fresh.usePlayHead();
    fresh.prepare(true);
    const auto expected = fresh.play(96000);
    REQUIRE(expected.getMagnitude(0, 0, 96000) > 0.1f);

    Host host;
    host.usePlayHead();
    host.prepare(true);
    host.play(samplesBefore);
    host.processor->reset();
    host.head.position.setPpqPosition(0.0);
    CHECK(isEqual(expected, host.play(96000)));
}

TEST_CASE("A reset stops all sound") {
    Host host;
    host.usePlayHead();
    host.prepare();
    REQUIRE(host.play(48000).getMagnitude(0, 24000, 24000) > 0.05f);
    host.processor->reset();
    host.head.position.setIsPlaying(false);
    CHECK(host.play(48000).getMagnitude(0, 48000) == 0.0f);
}

// --- knobs of a new version ---

TEST_CASE("A block between the switch of a version and its report to the host uses the new knobs") {
    Host host;
    auto session = makeNewSession("csound");
    session.tracks[0].versions = {levelVersion(1, "0", 1.0), levelVersion(2, "0.5", 0.0)};
    session.tracks[0].currentVersion = 0;
    host.setState(saveSession(session));
    host.prepare();
    host.play(4 * kBlockSize);

    host.processor->gate().edit([&](SessionController& c) {
        c.selectVersion(c.session().tracks[0].id, 1);
        c.waitUntilIdle(); // the new instrument is in the engine
        REQUIRE(c.session().tracks[0].currentVersion == 1);
        CHECK(host.play(2 * kBlockSize).getMagnitude(0, 2 * kBlockSize) == 0.0f);
    });
    CHECK(host.play(48000).getMagnitude(0, 48000) == 0.0f);
    CHECK(host.parameter(0, Param::knob1).getValue() == 0.0f);
}

TEST_CASE("Each value that the controller reports is in the parameter before the edit ends") {
    Host host;
    auto session = makeNewSession("csound");
    session.tracks[0].pan = -0.5;
    session.tracks[0].mute = true;
    host.processor->gate().edit([&](SessionController& c) {
        c.replaceSession(session);
        CHECK(host.parameter(0, Param::pan).getValue() == 0.25f);
        CHECK(host.parameter(0, Param::mute).getValue() == 1.0f);
    });
}

// --- tempo ---

TEST_CASE("A restored tempo stays until the host gives a tempo") { // T3
    Host host;
    host.setState(withTempo(host, 90.0));
    CHECK(host.tempo() == 90.0);
    runMessages(0.15); // timers, but no audio block
    CHECK(host.tempo() == 90.0);
    CHECK_FALSE(host.processor->hostTempo());

    host.prepare();
    SECTION("a host without a position uses the internal transport with the tempo of the session") {
        host.playOneBlock();
        runMessages(0.15);
        CHECK(host.processor->usesInternalTransport());
        CHECK(host.processor->transport().tempo() == 90.0);
        CHECK(host.tempo() == 90.0);
    }
    SECTION("a host that gives only a beat does not change the tempo") {
        host.head.position.setBpm({});
        host.usePlayHead();
        host.playOneBlock();
        runMessages(0.15);
        CHECK_FALSE(host.processor->usesInternalTransport());
        CHECK_FALSE(host.processor->hostTempo());
        CHECK(host.tempo() == 90.0);
    }
    SECTION("a host with a tempo replaces it") {
        host.usePlayHead();
        host.playOneBlock();
        runMessages(0.15);
        CHECK(host.processor->hostTempo() == 124.0);
        CHECK(host.tempo() == 124.0);
    }
}

TEST_CASE("A session that opens while the host runs gets the tempo of the host") { // T3
    const double hostTempo = GENERATE(120.0, 124.0, 200.0);
    Host host;
    host.head.position.setBpm(hostTempo);
    host.usePlayHead();
    host.prepare();
    host.playOneBlock();
    runMessages(0.15);
    host.setState(withTempo(host, 90.0));
    CHECK(host.tempo() == std::min(hostTempo, kMaxTempo)); // also in a save directly after the restore
    host.playOneBlock();
    runMessages(0.15);
    CHECK(host.tempo() == std::min(hostTempo, kMaxTempo));
}

// --- sounds with 4 and with 16 knobs ---

TEST_CASE("Only a plugin tells that automation moves different knobs (F7)") {
    using Type = juce::AudioProcessor;
    const auto type =
        GENERATE(Type::wrapperType_VST3, Type::wrapperType_AudioUnit, Type::wrapperType_Standalone);
    Host host(type);
    host.prepare();
    Session session = host.session();
    TrackVersion old = levelVersion(1, "0.5", 0.5);
    old.part.knobs[0].locked = true;
    session.tracks.resize(1);
    session.tracks[0].versions = {old};
    session.tracks[0].currentVersion = 0;
    host.setState(saveSession(session));
    host.waitUntilIdle();
    Part part = old.part;
    part.knobs = KnobList(kKnobCount);
    const auto id = session.tracks[0].id;
    std::string message;
    host.processor->editSession([&](SessionController& c) { c.importPart(id, writePart(part, "")); });
    host.waitUntilIdle();
    host.processor->editSession([&](SessionController& c) { message = c.status(id).message; });
    CAPTURE(message);
    CHECK(message.starts_with("This version has 16 knobs. The locks of version 1 are not in it."));
    CHECK((message.find(" Automation of the knobs 1 to 4 now moves the Texture knobs.") !=
           std::string::npos) == (type != Type::wrapperType_Standalone));
}

// --- state ---

TEST_CASE("The plugin gives a state that it cannot read back to the host") { // H6
    Host host;
    host.prepare();
    std::string state = newerState(host);
    SECTION("from a later version of GrooveLM") {}
    SECTION("that is damaged") {
        state.resize(state.size() / 2);
    }
    SECTION("that is not a session") {
        state = "nonsense";
    }
    host.setState(state);
    CHECK(host.state() == state);
    CHECK(host.processor->notice().contains("could not read"));
    const auto session = host.session();
    REQUIRE(session.tracks.size() == 1); // the example session must not play in the project
    CHECK(session.tracks[0].versions.empty());

    SECTION("also after automation, a tempo of the host and an open editor") {
        host.usePlayHead();
        host.parameter(0, Param::volume).setValue(0.3f);
        host.openEditor();
        host.playOneBlock();
        runMessages(0.2);
        CHECK(host.tempo() == 124.0);
        CHECK(host.session().tracks[0].volume < 0.31);
        CHECK(host.state() == state);
    }
    SECTION("also after actions that do not change the session") {
        juce::Component owner;
        TrackActions actions(*host.processor, owner);
        const auto id = session.tracks[0].id;
        host.processor->editSession([&](SessionController& c) { c.importPart(id, "not a part"); });
        actions.moveBy(id, 1);
        actions.cancel(id);
        actions.undoRemove();
        host.processor->editSession([&](SessionController& c) {
            auto part = levelVersion(1, "0", 0.5).part; // silent, so the check refuses it
            c.importPart(id, writePart(part, "silence"));
        });
        host.waitUntilIdle();
        CHECK(host.session() == session);
        CHECK(host.state() == state);
    }
    SECTION("until a new part passes its check") {
        const auto id = session.tracks[0].id;
        const auto part = host.processor->registry().find("csound")->examples()[0].part;
        host.processor->editSession(
            [&](SessionController& c) { c.importPart(id, writePart(part, "a part")); });
        CHECK(host.state() == state); // the part is not in the session yet
        host.waitUntilIdle();
        REQUIRE(host.session().tracks[0].versions.size() == 1);
        CHECK(host.state() == host.processor->saveSessionText());
    }
    SECTION("until the user changes the session") {
        host.processor->editSession([](SessionController& c) { c.setBars(2); });
        CHECK(host.state() == host.processor->saveSessionText());
    }
    SECTION("until the user moves a control") {
        host.processor->editParameter(
            [](SessionController& c) { c.setVolume(c.session().tracks[0].id, 0.5); });
        CHECK(host.state() == host.processor->saveSessionText());
    }
    SECTION("until the host gives a correct state") {
        const std::string correct = saveSession(makeNewSession("csound"));
        host.setState(correct);
        CHECK(host.state() == correct);
        CHECK(host.processor->notice().isEmpty());
    }
}

TEST_CASE("The host hears that the project changed when a new version arrives") {
    Host host;
    host.prepare();
    host.waitUntilIdle();
    std::uint64_t id = 0;
    std::string part;
    host.processor->gate().edit([&](SessionController& c) {
        const Track& track = c.session().tracks[0];
        id = track.id;
        part = writePart(track.current()->part, "the same knobs"); // so there is no parameter message
    });
    runMessages(0.1);
    host.log.clear();
    host.processor->editSession([&](SessionController& c) { c.importPart(id, part); });
    REQUIRE(runUntil([&] { return host.log.projectChanges == 1; })); // the host saves here
    REQUIRE(host.session().tracks[0].versions.size() == 1);
    CHECK(runUntil([&] { return host.log.projectChanges == 2; }));
    CHECK(host.session().tracks[0].versions.size() == 2);

    host.parameter(0, Param::volume).setValue(0.3f); // automation changes the session, but not the project
    runMessages(0.2);
    CHECK(host.log.projectChanges == 2);
}

TEST_CASE("The host hears of an edit of the notes, and of undo and redo") { // H6
    Host host;
    host.prepare();
    host.waitUntilIdle();
    runMessages(0.1);
    const Session before = host.session();
    const Track& track = before.tracks[0];
    host.log.clear();
    host.processor->editSession([&](SessionController& c) {
        c.editPattern({track.id, track.current()->number}, 0, [](PatternData& data, const Scale& scale) {
            return addNote(data, 1, 60, scale);
        });
    });
    CHECK(runUntil([&] { return host.log.projectChanges == 1; }));
    const Session edited = host.session();
    CHECK(edited != before);
    host.processor->editSession([](SessionController& c) { c.undo(); });
    CHECK(runUntil([&] { return host.log.projectChanges == 2; }));
    CHECK(host.session() == before);
    host.processor->editSession([](SessionController& c) { c.redo(); });
    CHECK(runUntil([&] { return host.log.projectChanges == 3; }));
    CHECK(host.session() == edited);

    // The history is not in the state. A state from the host clears it.
    host.setState(host.state());
    CHECK(host.session() == edited);
    host.processor->editSession([](SessionController& c) { CHECK_FALSE(c.canUndo()); });
}

TEST_CASE("Prepare and state calls from a different thread do not stop the message thread") {
    const Host host;
    auto& processor = *host.processor;
    processor.setRateAndBufferSizeDetails(kSampleRate, kBlockSize);
    std::thread other([&] {
        for (int i = 0; i < 10; ++i) {
            processor.prepareToPlay(kSampleRate, kBlockSize);
            juce::MemoryBlock data;
            processor.getStateInformation(data);
            processor.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        }
    });
    for (int i = 0; i < 100; ++i)
        processor.editSession([&](SessionController& c) { c.setBars(i % 2 == 0 ? 2 : 4); });
    other.join();
    host.waitUntilIdle();
    CHECK(processor.getLatencySamples() == processor.engine().latencySamples());
    CHECK(host.session().tracks.size() == 4);
}

TEST_CASE("An offline render that starts directly after the state has all notes") { // H3
    Host host;
    host.usePlayHead();
    host.prepare();
    const auto state = host.state();
    host.processor->setNonRealtime(true);
    host.setState(state);
    const auto audio = host.play(48000);
    Host reference;
    reference.usePlayHead();
    reference.prepare();
    CHECK(audio.getMagnitude(0, 48000) > 0.1f);
    CHECK(isEqual(audio, reference.play(48000)));
}

// --- playback ---

TEST_CASE("A block that is longer than announced gives the same samples") {
    Host first;
    Host second;
    for (Host* host : {&first, &second}) {
        host->usePlayHead();
        host->prepare(true);
    }
    const auto expected = first.play(96000);
    CHECK(expected.getMagnitude(0, 0, 96000) > 0.1f);
    CHECK(isEqual(expected, second.play(96000, 4 * kBlockSize)));
}

TEST_CASE("The solo of an output without a track does not silence the tracks") {
    Host host;
    host.usePlayHead();
    host.prepare();
    host.parameter(15, Param::solo).setValue(1.0f);
    CHECK(host.play(48000).getMagnitude(0, 48000) > 0.05f);
}

TEST_CASE(
    "A muted track stays silent when its slot gets a new track") { // T9, with the parameters of the host
    Host host;
    auto session = makeNewSession("csound");
    session.tracks[0].versions = {levelVersion(1, "0.5", 1.0)};
    session.tracks[0].currentVersion = 0;
    session.tracks[0].mute = true;
    host.setState(saveSession(session));
    host.prepare();
    CHECK(host.play(48000).getMagnitude(0, 48000) == 0.0f);
    host.processor->editSession([](SessionController& c) {
        c.removeTrack(c.session().tracks[0].id);
        c.addTrack();
    });
    CHECK(host.play(48000).getMagnitude(0, 48000) == 0.0f);
}

TEST_CASE("In 10 minutes of playback, the processor does not allocate or lock") { // H7
    constexpr int kSections = 120;                                                // each has 5 seconds
    constexpr int kBlocks = 5 * 48000 / kBlockSize;
    Host host;
    host.usePlayHead();
    host.prepare(true);
    const auto id = host.session().tracks[1].id;
    host.processor->editSession([&](SessionController& c) {
        c.importPart(id, writePart(c.session().tracks[2].current()->part, "a second version"));
        c.waitUntilIdle();
        REQUIRE(c.session().tracks[1].versions.size() == 2);
    });
    juce::AudioBuffer<float> audio(host.processor->getTotalNumOutputChannels(), kBlockSize);
    juce::MidiBuffer midi;
    REQUIRE(LockWatch::works() == AllocationWatch::kWorks); // both are off with a sanitizer
    int calls = 0;
    int locks = 0;
    float peak = 0.0f;
    double beat = 0.0;
    for (int section = 0; section < kSections; ++section) {
        // Between the sections, the user and the host make changes. The audio thread gets them in the
        // section.
        host.processor->editSession([&](SessionController& c) {
            c.selectVersion(id, section % 2);
            c.waitUntilIdle();
            c.setMute(c.session().tracks[0].id, section % 3 == 0);
        });
        host.parameter(1, Param::knob1).setValue(static_cast<float>(section % 10) / 10.0f);
        if (section % 7 == 6)
            host.processor->reset();
        if (section % 5 == 4)
            beat = 1.3; // a jump
        const AllocationWatch allocations;
        const LockWatch watch;
        for (int i = 0; i < kBlocks; ++i) {
            host.head.position.setPpqPosition(beat);
            beat += kBlockSize * 124.0 / 60.0 / kSampleRate;
            host.processor->processBlock(audio, midi);
            peak = std::max(peak, audio.getMagnitude(0, 0, kBlockSize));
        }
        calls += AllocationWatch::calls();
        locks += LockWatch::locks();
    }
    CHECK(calls == 0);
    CHECK(locks == 0);
    CHECK(peak > 0.1f);
}

TEST_CASE("In 5 minutes of a recording, the processor does not allocate or lock") { // H7, A4
    constexpr int kSections = 60; // each has 5 seconds
    constexpr int kBlocks = 5 * 48000 / kBlockSize;
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    host.prepare();
    host.waitUntilIdle();
    BarCapture capture;
    capture.prepare(kSampleRate);
    host.processor->setOutputTap(&capture);
    capture.arm(host.processor->getLatencySamples());
    host.processor->transport().play();
    juce::AudioBuffer<float> audio(host.processor->getTotalNumOutputChannels(), kBlockSize);
    juce::MidiBuffer midi;
    REQUIRE(LockWatch::works() == AllocationWatch::kWorks); // both are off with a sanitizer
    int calls = 0;
    int locks = 0;
    float peak = 0.0f;
    std::int64_t frames = 0;
    for (int section = 0; section < kSections; ++section) {
        if (section == kSections - 1)
            capture.requestEnd();
        {
            const AllocationWatch allocations;
            const LockWatch watch;
            for (int i = 0; i < kBlocks; ++i)
                host.processor->processBlock(audio, midi);
            calls += AllocationWatch::calls();
            locks += LockWatch::locks();
        }
        for (int count = 0; capture.readyFrames() > frames; frames += count) { // the work of the writer
            const auto ready = capture.peek(count);
            peak = std::max(peak, *std::max_element(ready.left, ready.left + count));
            capture.consume(count);
        }
    }
    host.processor->setOutputTap(nullptr);
    CHECK(calls == 0);
    CHECK(locks == 0);
    CHECK(peak > 0.1f);
    CHECK(capture.phase() == BarCapture::Phase::done);
    CHECK(capture.end() == CaptureEnd::pressed);
    CHECK(frames == 148 * 96000); // the press comes after 295 seconds, in bar 148
}

TEST_CASE("A recording does not change the output") { // A4
    Host first(juce::AudioProcessor::wrapperType_Standalone);
    Host second(juce::AudioProcessor::wrapperType_Standalone);
    BarCapture capture;
    capture.prepare(kSampleRate);
    second.processor->setOutputTap(&capture);
    for (Host* host : {&first, &second}) {
        host->prepare();
        host->waitUntilIdle();
        host->processor->transport().play();
    }
    capture.arm(second.processor->getLatencySamples());
    const auto expected = first.play(5 * 48000);
    CHECK(expected.getMagnitude(0, 5 * 48000) > 0.1f);
    CHECK(isEqual(expected, second.play(5 * 48000)));
    CHECK(capture.bars() == 2);
    second.processor->setOutputTap(nullptr);
}

TEST_CASE("The output tap gets each block with the transport of its first sample") { // A4
    struct Tap final : OutputTap {
        void takeOutput(const Transport& start, StereoBuffer main, int numSamples) noexcept override {
            beats.push_back(start.beat);
            samples += numSamples;
            peak = std::max(peak, *std::max_element(main.left, main.left + numSamples));
        }
        void audioInterrupted() noexcept override { ++interruptions; }
        std::vector<double> beats;
        int samples = 0;
        float peak = 0.0f;
        int interruptions = 0;
    } tap;
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    host.prepare();
    host.waitUntilIdle();
    host.processor->setOutputTap(&tap);
    host.processor->transport().play();
    host.play(4 * 4 * kBlockSize, 4 * kBlockSize); // the blocks are longer than announced
    CHECK(tap.beats.size() == 4);
    CHECK(tap.beats[1] == 4 * kBlockSize * host.tempo() / 60.0 / kSampleRate);
    CHECK(tap.samples == 16 * kBlockSize);
    CHECK(tap.peak > 0.0f);
    CHECK(tap.interruptions == 0);
    host.prepare();
    CHECK(tap.interruptions == 1);
    host.processor->releaseResources();
    CHECK(tap.interruptions == 2);
    host.processor->setOutputTap(nullptr);
    host.play(kBlockSize);
    host.prepare();
    CHECK(tap.beats.size() == 4);
    CHECK(tap.interruptions == 2);
}

TEST_CASE("The standalone app and the plugin open the sessions of each other") { // D4
    Host app(juce::AudioProcessor::wrapperType_Standalone);
    Host plugin;
    app.processor->editSession([](SessionController& c) { c.setBars(2); });
    const auto fromApp = app.state();
    REQUIRE(plugin.state() != fromApp);
    plugin.setState(fromApp);
    CHECK(plugin.state() == fromApp);
    plugin.processor->editSession([](SessionController& c) { c.setScale({7, ScaleType::dorian}); });
    const auto fromPlugin = plugin.state();
    REQUIRE(app.processor->loadSessionText(fromPlugin));
    CHECK(app.state() == fromPlugin);
}

TEST_CASE("Only real-time playback stops a track that needs too much time") { // Q9
    const bool isOffline = GENERATE(false, true);
    Host host;
    host.processor->gate().edit([](SessionController& c) { c.newSession(); });
    host.prepare();
    host.processor->setNonRealtime(isOffline);

    // Each block needs two times as long as it lasts.
    FakeInstrument::Options options;
    options.sound = FakeSound::constant;
    options.onRender = [](int samples) {
        const auto end =
            std::chrono::steady_clock::now() + std::chrono::duration<double>(2.0 * samples / kSampleRate);
        while (std::chrono::steady_clock::now() < end) {
        }
    };
    Engine::Program program;
    program.instrument = std::make_shared<FakeInstrument>(options);
    host.processor->engine().setProgram(0, std::move(program));
    const auto audio = host.play(48000);
    CHECK(host.processor->engine().stoppedByOverload(0) == !isOffline);
    CHECK((audio.getMagnitude(0, 47000, 1000) > 0.1f) == isOffline);
}
