// The recorder of the standalone app (requirement A4), with real files in a temporary folder. The tests play
// faster than real time, so they never play more than some seconds without a pause for the writer.
#include "FakeInstrument.h"
#include "FileCallGate.h"
#include "FileSizeLimit.h"
#include "ShellTestSupport.h"
#include "TemporaryFolder.h"
#include "standalone/Recorder.h"
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <juce_audio_formats/juce_audio_formats.h>
#include <sys/stat.h>

using namespace octet;
using namespace octet::test;
using State = RecordingView::State;

namespace {

constexpr int kBar = 2 * 48000; // at 120 BPM

struct App : TemporaryFolder, Host {
    explicit App(double tempo = 120.0)
        : Host(juce::AudioProcessor::wrapperType_Standalone),
          settings(folder.getChildFile("test.settings"), juce::PropertiesFile::Options()),
          recordings(folder.getChildFile("Recordings")),
          recorder(*processor, settings, [this] { return sessionName; }) {
        REQUIRE(recordings.createDirectory());
        recorder.setFolder(recordings);
        prepare();
        processor->editSession([&](SessionController& c) { c.setTempo(tempo); });
        waitUntilIdle();
    }

    State state() const { return recorder.view().state; }
    bool isPlaying() const { return processor->transport().isPlaying(); }
    void press() { recorder.toggle(); }
    /// The file exists and the capture waits. No audio block runs here.
    void startFromStop() {
        press();
        CHECK(state() == State::waiting);
        CHECK_FALSE(isPlaying());
        REQUIRE(runUntil([&] { return isPlaying(); }));
    }
    void startFromPlayback(int samplesBefore) {
        processor->transport().play();
        play(samplesBefore);
        press();
        REQUIRE(runUntil([&] { return !files().isEmpty(); }));
        // The capture waits at the next timer call. The transport must have blocks in the meantime.
        runMessages(0.2);
        REQUIRE(state() == State::waiting);
    }
    void waitForResult() {
        REQUIRE(runUntil([&] { return state() == State::ready; }));
    }
    juce::String notice() const { return processor->notice(); }
    juce::Array<juce::File> files() const {
        return recordings.findChildFiles(juce::File::findFilesAndDirectories, true);
    }
    juce::File onlyFile() const {
        REQUIRE(files().size() == 1);
        return files().getFirst();
    }
    /// The message for a complete file.
    juce::String recorded(const juce::String& bars) const {
        return "Recorded " + bars + ": \"" + onlyFile().getFileName() + "\". Folder: " +
               recordings.getFullPathName();
    }

    juce::PropertiesFile settings;
    juce::File recordings;
    juce::String sessionName = "My session";
    Recorder recorder;
};

/// The content of a WAV file. It must have two channels with 24 bits.
juce::AudioBuffer<float> readWav(const juce::File& file) {
    juce::WavAudioFormat format;
    const std::unique_ptr<juce::AudioFormatReader> reader(
        format.createReaderFor(file.createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    CHECK(reader->numChannels == 2);
    CHECK(reader->bitsPerSample == 24);
    CHECK_FALSE(reader->usesFloatingPointData);
    CHECK(reader->sampleRate == kSampleRate);
    const auto numFrames = static_cast<int>(reader->lengthInSamples);
    CHECK(file.getSize() == 44 + 6 * static_cast<juce::int64>(numFrames));
    juce::AudioBuffer<float> audio(2, numFrames);
    REQUIRE(reader->read(&audio, 0, numFrames, 0, true, true));
    return audio;
}

/// Is the recording the output from this sample, rounded to 24 bits?
bool isPartOf(const juce::AudioBuffer<float>& recording, const juce::AudioBuffer<float>& output, int start) {
    constexpr float kScale = 8388608.0f;
    for (int channel = 0; channel < 2; ++channel)
        for (int i = 0; i < recording.getNumSamples(); ++i)
            if (recording.getSample(channel, i) !=
                std::round(output.getSample(channel, start + i) * kScale) / kScale)
                return false;
    return true;
}

juce::Time exampleTime() {
    return {2026, 11, 25, 14, 30, 5, 0, true}; // JUCE counts the months from 0
}

} // namespace

// --- the file ---

TEST_CASE("A recording from a stopped transport is the output of the first bars") { // A4
    App app;
    app.startFromStop();
    CHECK(app.processor->transport().position() == 0.0);
    juce::AudioBuffer<float> output(2, 4 * kBar);
    auto playTo = [&, done = 0](int position) mutable {
        const auto part = app.play(position - done);
        for (int channel = 0; channel < 2; ++channel)
            output.copyFrom(channel, done, part, channel, 0, position - done);
        done = position;
    };
    playTo(1000);
    CHECK(app.recorder.view() == RecordingView{State::recording, 1});
    app.processor->editSession([](SessionController& c) { c.setMute(c.session().tracks[1].id, true); });
    playTo(kBar + 1000);
    CHECK(app.recorder.view() == RecordingView{State::recording, 2});
    app.press();
    playTo(kBar + 2000);
    CHECK(app.state() == State::ending);
    app.press(); // no effect
    playTo(2 * kBar + 2000);
    CHECK(app.state() == State::saving);
    app.press(); // no effect
    app.waitForResult();
    CHECK(app.isPlaying());

    const auto recording = readWav(app.onlyFile());
    CHECK(recording.getNumSamples() == 2 * kBar);
    CHECK(recording.getMagnitude(0, kBar) > 0.1f);
    CHECK(recording.getMagnitude(kBar, kBar) > 0.1f);
    CHECK(isPartOf(recording, output, app.processor->getLatencySamples()));
    CHECK(app.notice() == app.recorded("2 bars"));
    CHECK(app.onlyFile().getFileName().startsWith("My session 120bpm "));
}

TEST_CASE("A note on a bar line starts at the first frame of the recording") { // A4
    // The bar line is at the sample 118396.7, between two blocks of the output.
    constexpr double kTempo = 97.3;
    App app(kTempo);
    app.processor->gate().edit([](SessionController& c) { c.newSession(); });
    app.processor->gate().edit([&](SessionController& c) { c.setTempo(kTempo); });
    Engine::Program program;
    program.instrument = std::make_shared<FakeInstrument>();
    program.pattern.events = {{0.0, 0.25, 60, 0.5f}, {1.0, 0.25, 60, 0.5f}};
    program.pattern.loopBeats = 4.0;
    app.processor->engine().setProgram(0, std::move(program));

    app.startFromPlayback(20000);
    app.play(240000); // to bar 2 of the recording
    app.press();
    app.play(2 * kBar);
    app.waitForResult();
    const auto recording = readWav(app.onlyFile());
    const double samplesPerBeat = 60.0 * kSampleRate / kTempo;
    std::vector<int> notes;
    for (int i = 0; i < recording.getNumSamples(); ++i)
        if (recording.getSample(0, i) != 0.0f)
            notes.push_back(i);
    REQUIRE(notes.size() == 4);
    CHECK(notes[0] == 0);
    CHECK(std::abs(notes[1] - samplesPerBeat) <= 1.0);
    CHECK(std::abs(notes[2] - 4 * samplesPerBeat) <= 1.0);
    CHECK(std::abs(recording.getNumSamples() - 8 * samplesPerBeat) <= 1.0);
}

TEST_CASE("The user presses Stop during a recording") { // A4
    App app;
    app.startFromStop();
    SECTION("after a full bar") {
        app.play(kBar + 5000);
        app.processor->transport().stop();
        app.play(5000);
        app.waitForResult();
        CHECK(readWav(app.onlyFile()).getNumSamples() == kBar);
        CHECK(app.notice() == app.recorded("1 bar"));
    }
    SECTION("before a full bar") {
        app.play(5000);
        app.processor->transport().stop();
        app.play(5000);
        app.waitForResult();
        CHECK(app.files().isEmpty());
        CHECK(app.notice() == "The recording has no full bar, so GrooveLM kept no file.");
        app.startFromStop(); // a new recording removes the message
        CHECK(app.notice().isEmpty());
    }
    CHECK(app.processor->transport().isPlaying() == app.notice().isEmpty());
}

TEST_CASE("A press before the first bar line cancels the recording") { // A4
    App app;
    SECTION("while the transport plays") {
        app.startFromPlayback(5000);
        app.press();
        app.play(1000);
    }
    SECTION("before the file exists") {
        app.press();
        app.press();
        CHECK(app.state() == State::saving);
    }
    const bool wasPlaying = app.isPlaying();
    app.waitForResult();
    CHECK(app.files().isEmpty());
    CHECK(app.notice().isEmpty());
    CHECK(app.isPlaying() == wasPlaying);

    // The cancelled recording has no effect on the message of the next one.
    app.recorder.setFolder(app.folder.getChildFile("Missing"));
    app.press();
    app.waitForResult();
    CHECK(app.notice().startsWith("The folder for recordings does not exist"));
}

TEST_CASE("The recording has the tempo that the user selected a moment before") { // A4
    App app;
    app.processor->editSession([](SessionController& c) { c.setTempo(97.3); });
    app.startFromStop(); // the timer of the processor did not run after the change
    app.play(kBar); // it ends in bar 1
    app.press();
    app.play(kBar);
    app.waitForResult();
    CHECK(app.notice().startsWith("Recorded 1 bar: \"My session 97.3bpm "));
    CHECK(readWav(app.onlyFile()).getNumSamples() == juce::roundToInt(240.0 * kSampleRate / 97.3));
}

// --- the name ---

TEST_CASE("The name of a recording has the session, the tempo and the time") { // A4
    const auto name = [](const juce::String& session, double tempo = 120.0) {
        return recordingName(session, tempo, exampleTime());
    };
    const juce::String time = " 2026-12-25 14.30.05";
    CHECK(name("My session") == "My session 120bpm" + time); // the example of the owner
    CHECK(name("My session", 97.3) == "My session 97.3bpm" + time);
    CHECK(name("a/b\\c:d*e?\"f\"<g>|h") == "abcdefgh 120bpm" + time);
    CHECK(name(" ..Song.. ") == "Song 120bpm" + time);
    CHECK(name("Song v1.2") == "Song v1.2 120bpm" + time);
    CHECK(name("") == "Untitled 120bpm" + time);
    CHECK(name("./.") == "Untitled 120bpm" + time);

    const auto drum = juce::String::fromUTF8("\xf0\x9f\xa5\x81"); // 4 bytes
    const auto longName = name(juce::String::repeatedString(drum, 100));
    CHECK(longName == juce::String::repeatedString(drum, 45) + " 120bpm" + time);
    CHECK(name("a" + juce::String::repeatedString(drum, 100)) ==
          "a" + juce::String::repeatedString(drum, 44) + " 120bpm" + time);
}

TEST_CASE("A name can start with a tilde") { // A4: JUCE reads "~" as a home folder
    App app;
    app.sessionName = "~user";
    app.startFromStop();
    CHECK(app.onlyFile().getFileName().startsWith("~user 120bpm "));
}

TEST_CASE("A file that exists does not change") { // A4
    TemporaryFolder folder;
    const auto first = folder.folder.getChildFile("Song.wav");
    REQUIRE(first.replaceWithText("first"));
    REQUIRE(folder.folder.getChildFile("Song (2).wav").replaceWithText("second"));
    BarCapture capture;
    capture.prepare(kSampleRate);
    RecordingWriter writer(capture, {folder.folder, "Song", kSampleRate});
    REQUIRE(runUntil([&] { return writer.isOpen(); }));
    CHECK(writer.file() == folder.folder.getChildFile("Song (3).wav"));
    CHECK(writer.file().existsAsFile());
    writer.abandon();
    REQUIRE(runUntil([&] { return writer.hasEnded(); }));
    CHECK_FALSE(writer.file().existsAsFile());
    CHECK(first.loadFileAsString() == "first");
    CHECK(folder.folder.getChildFile("Song (2).wav").loadFileAsString() == "second");
}

// --- the folder ---

TEST_CASE("The folder for recordings is a setting") { // A4
    App app;
    CHECK(app.recorder.folder() == app.recordings);
    juce::PropertiesFile nextStart(app.settings.getFile(), juce::PropertiesFile::Options());
    CHECK(nextStart.getValue("recordingsFolder") == app.recordings.getFullPathName());
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    nextStart.removeValue("recordingsFolder");
    app.recorder.close();
    const Recorder other(*app.processor, nextStart, [] { return juce::String(); });
    CHECK(other.folder() == home.getChildFile("Downloads"));
}

TEST_CASE("Without access to the folder there is no recording") { // A4
    App app;
    juce::String expected;
    juce::File folder = app.folder.getChildFile("Other");
    SECTION("the folder is missing") {
        expected = "The folder for recordings does not exist: " + folder.getFullPathName() +
                   ". Select a different folder in the Session menu.";
    }
    SECTION("the user must not write in the folder") {
        REQUIRE(folder.createDirectory());
        REQUIRE(::chmod(folder.getFullPathName().toRawUTF8(), 0500) == 0);
        expected = "GrooveLM cannot write in the folder " + folder.getFullPathName() +
                   ". Allow it in System Settings, Privacy & Security, Files and Folders, or select a "
                   "different folder in the Session menu.";
    }
    SECTION("the folder is a file") {
        REQUIRE(folder.replaceWithText("text"));
        expected = "GrooveLM could not make the file for the recording. Reason: Not a directory.";
    }
    const auto before = app.folder.findChildFiles(juce::File::findFilesAndDirectories, true).size();
    app.recorder.setFolder(folder);
    app.press();
    app.waitForResult();
    CHECK(app.notice() == expected);
    CHECK_FALSE(app.isPlaying());
    CHECK(app.folder.findChildFiles(juce::File::findFilesAndDirectories, true).size() == before);
}

TEST_CASE("While macOS asks for the access to the folder, the recording waits") { // A4
    App app;
    FileCallGate question;
    app.press();
    REQUIRE(runUntil([&] { return question.held() == 1; }));
    runMessages(0.3);
    CHECK(app.state() == State::waiting);
    CHECK_FALSE(app.isPlaying());
    SECTION("the user gives the access") {
        question.open();
        REQUIRE(runUntil([&] { return app.isPlaying(); }));
        app.play(kBar + 5000);
        app.processor->transport().stop();
        app.play(100);
        app.waitForResult();
        CHECK(readWav(app.onlyFile()).getNumSamples() == kBar);
    }
    SECTION("the user cancels the recording before the answer") {
        app.press();
        runMessages(0.3);
        CHECK(app.state() == State::saving); // until the system returns from the call
        app.press(); // no effect
        CHECK(app.state() == State::saving);
        question.open();
        app.waitForResult();
        CHECK(app.files().isEmpty());
        CHECK(app.notice().isEmpty());
        CHECK_FALSE(app.isPlaying());
    }
}

// --- interruptions ---

TEST_CASE("Without audio blocks there is no recording") { // A4
    constexpr const char* kMessage =
        "No audio device runs, so there is no recording. Open Session, then Audio settings.";
    App app;
    SECTION("from a stopped transport") {
        app.startFromStop();
        app.waitForResult();
        CHECK(app.notice() == kMessage);
        CHECK_FALSE(app.isPlaying());
    }
    SECTION("before the next bar line") {
        app.startFromPlayback(5000);
        app.waitForResult();
        CHECK(app.notice() == kMessage);
        CHECK(app.isPlaying()); // the recorder did not start the transport
    }
    SECTION("after the user cancelled it") {
        app.startFromPlayback(5000);
        app.press();
        app.waitForResult();
        CHECK(app.notice().isEmpty());
    }
    CHECK(app.files().isEmpty());
}

TEST_CASE("Without a sample rate there is no recording") { // A4
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    const TemporaryFolder folder;
    juce::PropertiesFile settings(folder.folder.getChildFile("test.settings"),
                                  juce::PropertiesFile::Options());
    Recorder recorder(*host.processor, settings, [] { return juce::String("Song"); });
    recorder.setFolder(folder.folder);
    recorder.toggle();
    CHECK(recorder.view().state == State::ready);
    CHECK(host.processor->notice().startsWith("No audio device runs"));
}

TEST_CASE("An interruption keeps the full bars and tells the reason") { // A4
    App app;
    app.startFromStop();
    app.play(kBar + 5000);
    juce::String reason;
    SECTION("the audio settings change") {
        app.prepare();
        reason = "The audio device changed, so the recording ended. ";
    }
    SECTION("the audio device goes away") {
        app.processor->releaseResources();
        reason = "The audio device changed, so the recording ended. ";
    }
    SECTION("there are no more audio blocks") {
        reason = "The audio device gave no more audio, so the recording ended. ";
    }
    SECTION("the session changes") {
        app.recorder.interrupt(CaptureEnd::sessionChanged);
        CHECK(app.state() == State::saving);
        CHECK(app.notice().isEmpty()); // the message comes after the file
        reason = "The session changed, so the recording ended. ";
    }
    SECTION("the position jumps") {
        app.processor->transport().setPosition(1.0);
        app.play(1000);
        reason = "The position or the tempo changed, so the recording ended. ";
    }
    SECTION("the disk is too slow") {
        app.recorder.interrupt(CaptureEnd::tooSlow); // the tests of BarCapture have the real cause
        reason = "The disk was too slow, so the recording ended. ";
    }
    SECTION("the file is too long") {
        app.recorder.interrupt(CaptureEnd::tooLong); // a different test has the real cause
        reason = "A WAV file cannot have more than 4 GB, so the recording ended. ";
    }
    app.waitForResult();
    CHECK(app.notice() == reason + app.recorded("1 bar"));
    CHECK(readWav(app.onlyFile()).getNumSamples() == kBar);
    CHECK(app.isPlaying());
}

TEST_CASE("An interruption before the first full bar gives no file") { // A4
    App app;
    app.press();
    SECTION("before the file exists") {}
    SECTION("in bar 1") {
        REQUIRE(runUntil([&] { return app.isPlaying(); }));
        app.play(5000);
    }
    app.recorder.interrupt(CaptureEnd::sessionChanged);
    app.waitForResult();
    CHECK(app.files().isEmpty());
    CHECK(app.notice() == "The session changed, so the recording ended. The recording has no full bar, so "
                          "GrooveLM kept no file.");
}

TEST_CASE("A new sample rate before the start ends the recording") { // A4
    App app;
    app.press();
    app.processor->setRateAndBufferSizeDetails(44100.0, kBlockSize);
    app.processor->prepareToPlay(44100.0, kBlockSize);
    app.waitForResult();
    CHECK(app.notice().startsWith("The audio device changed, so the recording ended. The recording has no"));
    CHECK_FALSE(app.isPlaying());
    CHECK(app.files().isEmpty());
}

TEST_CASE("If the disk is full, the file keeps the bars before the problem") { // A4
    App app;
    app.startFromStop();
    app.play(kBar + 100);
    REQUIRE(runUntil([&] { return app.onlyFile().getSize() == 44 + 6 * kBar; }));
    {
        const FileSizeLimit limit(44 + 6 * kBar + 100000);
        app.play(kBar);
        app.waitForResult();
    }
    CHECK(app.notice() ==
          "GrooveLM could not write to the disk, so the recording ended. Look at the free space. " +
              app.recorded("1 bar"));
    CHECK(readWav(app.onlyFile()).getNumSamples() == kBar);
}

TEST_CASE("A recording that is too long for a WAV file ends before its limit") { // A4
    const TemporaryFolder folder;
    BarCapture capture;
    capture.prepare(kSampleRate);
    RecordingWriter writer(capture, {folder.folder, "Song", kSampleRate, 2 * kBar});
    REQUIRE(runUntil([&] { return writer.isOpen(); }));
    capture.arm(0);
    const auto file = writer.file();
    std::vector<float> samples(static_cast<std::size_t>(kBar), 0.5f);
    for (int bar = 0; bar < 3; ++bar) {
        CHECK_FALSE(writer.failure());
        capture.takeOutput({true, 4.0 * bar}, {samples.data(), samples.data()}, kBar);
        REQUIRE(runUntil([&] { return writer.hasEnded() || file.getSize() == 44 + 6 * (bar + 1) * kBar; }));
    }
    CHECK(writer.failure() == CaptureEnd::tooLong);
    CHECK(writer.frames() == 2 * kBar);
    CHECK(readWav(writer.file()).getNumSamples() == 2 * kBar);
}

TEST_CASE("The end of the app keeps the full bars") { // A4
    App app;
    app.startFromStop();
    const bool hasBar = GENERATE(false, true);
    if (hasBar)
        app.play(kBar + 5000);
    app.recorder.close();
    CHECK(app.state() == State::ready);
    CHECK(app.notice().isEmpty());
    if (hasBar)
        CHECK(readWav(app.onlyFile()).getNumSamples() == kBar);
    else
        CHECK(app.files().isEmpty());
    app.play(1000); // the processor does not use the recorder any more
}

TEST_CASE("The end of the app waits 5 seconds at most for a question of macOS") { // A4
    App app;
    FileCallGate question;
    app.press();
    REQUIRE(runUntil([&] { return question.held() == 1; }));
    const auto start = juce::Time::getMillisecondCounterHiRes();
    app.recorder.close();
    const auto duration = juce::Time::getMillisecondCounterHiRes() - start;
    CHECK(duration >= 4900.0);
    CHECK(duration < 10000.0);
    CHECK(app.state() == State::ready);
    CHECK(app.files().isEmpty());
    app.play(1000); // the processor does not use the recorder any more

    // A late answer: the thread still has its objects, and it removes the file.
    question.open();
    REQUIRE(runUntil([&] { return question.completed() == 1; }));
    CHECK(runUntil([&] { return app.files().isEmpty(); }));
}

TEST_CASE("The app hears of each new state") { // A4
    App app;
    std::vector<State> states;
    app.recorder.onStateChange = [&] { states.push_back(app.state()); };
    app.startFromStop();
    app.play(1000);
    REQUIRE(runUntil([&] { return app.state() == states.back() && states.size() == 2; }));
    app.press();
    app.play(1000);
    REQUIRE(runUntil([&] { return states.size() == 3; }));
    app.play(kBar);
    app.waitForResult();
    CHECK(states.front() == State::waiting);
    CHECK(states[1] == State::recording);
    CHECK(states[2] == State::ending);
    CHECK(states.back() == State::ready);
}
