#include "standalone/Recorder.h"
#include "plugin/TempoText.h"
#include <cmath>
#include <utility>

namespace octet {
namespace {

using Phase = BarCapture::Phase;
using StartError = RecordingWriter::StartError;

constexpr const char* kFolderKey = "recordingsFolder";
constexpr int kUpdatesPerSecond = 30;
constexpr double kPatienceForAudio = 500.0; // milliseconds
constexpr int kPatienceForWriter = 5000;    // milliseconds, at the end of the app
constexpr size_t kMaximumNameBytes = 180;   // macOS permits 255 for the complete name

constexpr const char* kNoAudioAtStart =
    "No audio device runs, so there is no recording. Open Session, then Audio settings.";

/// Why the recording ended, if the user did not end it.
juce::String causeText(CaptureEnd end) {
    switch (end) {
    case CaptureEnd::audioChanged:
        return "The audio device changed, so the recording ended. ";
    case CaptureEnd::noAudio:
        return "The audio device gave no more audio, so the recording ended. ";
    case CaptureEnd::sessionChanged:
        return "The session changed, so the recording ended. ";
    case CaptureEnd::jumped:
        return "The position or the tempo changed, so the recording ended. ";
    case CaptureEnd::tooSlow:
        return "The disk was too slow, so the recording ended. ";
    case CaptureEnd::writeFailed:
        return "GrooveLM could not write to the disk, so the recording ended. Look at the free space. ";
    case CaptureEnd::tooLong:
        return "A WAV file cannot have more than 4 GB, so the recording ended. ";
    case CaptureEnd::pressed:
    case CaptureEnd::cancelled:
    case CaptureEnd::stopped:
    case CaptureEnd::closed:
        break;
    }
    return {};
}

juce::String startErrorMessage(const RecordingWriter& writer) {
    const auto folder = writer.file().getParentDirectory().getFullPathName();
    switch (writer.startError()) {
    case StartError::noAccess:
        return "GrooveLM cannot write in the folder " + folder +
               ". Allow it in System Settings, Privacy & Security, Files and Folders, or select a different "
               "folder in the Session menu.";
    case StartError::folderMissing:
        return "The folder for recordings does not exist: " + folder +
               ". Select a different folder in the Session menu.";
    case StartError::none:
    case StartError::other:
        break;
    }
    return "GrooveLM could not make the file for the recording. Reason: " + writer.startErrorText() + ".";
}

/// Cuts the text at the border of a character.
juce::String withMaximumBytes(juce::String text, size_t bytes) {
    while (text.getNumBytesAsUTF8() > bytes)
        text = text.dropLastCharacters(1);
    return text;
}

} // namespace

juce::String recordingName(const juce::String& session, double tempo, juce::Time time) {
    const auto trimmed = [](const juce::String& text) {
        return text.trimCharactersAtStart(" .").trimCharactersAtEnd(" .");
    };
    auto name = trimmed(juce::File::createLegalFileName(session));
    name = trimmed(withMaximumBytes(name, kMaximumNameBytes));
    return (name.isEmpty() ? "Untitled" : name) + " " + tempoNumber(tempo) + "bpm " +
           time.formatted("%Y-%m-%d %H.%M.%S");
}

Recorder::Recorder(PluginProcessor& processor, juce::PropertiesFile& settings,
                   std::function<juce::String()> sessionName)
    : processor_(processor), settings_(settings), sessionName_(std::move(sessionName)) {
    processor_.setOutputTap(capture_.get());
}

Recorder::~Recorder() {
    close();
}

juce::File Recorder::folder() const {
    const auto path = settings_.getValue(kFolderKey);
    if (juce::File::isAbsolutePath(path))
        return juce::File(path);
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads");
}

void Recorder::setFolder(const juce::File& folder) {
    settings_.setValue(kFolderKey, folder.getFullPathName());
    settings_.saveIfNeeded();
}

RecordingView Recorder::view() const {
    using State = RecordingView::State;
    if (writer_ == nullptr)
        return {};
    switch (capture_->phase()) {
    case Phase::idle: // the file does not exist yet
        return {earlyEnd_ ? State::saving : State::waiting};
    case Phase::waiting:
        return {State::waiting};
    case Phase::recording:
        return {State::recording, capture_->bars() + 1};
    case Phase::ending:
        return {State::ending};
    case Phase::done:
        break;
    }
    return {State::saving};
}

void Recorder::toggle() {
    const auto state = view().state;
    if (state == RecordingView::State::ready) {
        start();
    } else if (state == RecordingView::State::waiting) {
        isCancelled_ = true;
        if (capture_->phase() == Phase::idle)
            endBeforeStart(CaptureEnd::cancelled);
        else
            capture_->requestEnd();
    } else if (state == RecordingView::State::recording) {
        capture_->requestEnd();
    }
    tellStateChange();
}

void Recorder::start() {
    if (processor_.notice() == lastMessage_)
        processor_.setNotice({});
    sampleRate_ = processor_.getSampleRate();
    if (sampleRate_ <= 0.0)
        return showMessage(kNoAudioAtStart);
    // The user can have changed the tempo a moment before. The capture and the name need the same value.
    processor_.gate().edit([this](SessionController& c) { tempo_ = c.session().tempo; });
    processor_.transport().setTempo(tempo_);

    earlyEnd_ = std::nullopt;
    isCancelled_ = hasStartedTransport_ = hadNoAudio_ = false;
    capture_->prepare(sampleRate_);
    const auto name = recordingName(sessionName_(), tempo_, juce::Time::getCurrentTime());
    writer_ =
        std::make_unique<RecordingWriter>(*capture_, RecordingWriter::Job{folder(), name, sampleRate_});
    startTimerHz(kUpdatesPerSecond);
}

/// The file is open. Only now, because a question of macOS must not remove the first bars.
void Recorder::arm() {
    if (processor_.getSampleRate() != sampleRate_)
        return endBeforeStart(CaptureEnd::audioChanged);
    lastBlockCount_ = processor_.blockCount();
    lastBlockTime_ = juce::Time::getMillisecondCounterHiRes();
    capture_->arm(processor_.getLatencySamples());
    hasStartedTransport_ = !processor_.transport().isPlaying();
    if (hasStartedTransport_)
        processor_.transport().play();
}

void Recorder::endBeforeStart(CaptureEnd cause) {
    if (!earlyEnd_)
        earlyEnd_ = cause;
    writer_->abandon();
}

void Recorder::interrupt(CaptureEnd cause) {
    if (writer_ == nullptr)
        return;
    if (capture_->phase() == Phase::idle)
        return endBeforeStart(cause);
    const juce::ScopedLock lock(processor_.getCallbackLock()); // no block runs
    capture_->interrupt(cause);
}

void Recorder::close() {
    stopTimer();
    interrupt(CaptureEnd::closed);
    processor_.setOutputTap(nullptr);
    if (writer_ != nullptr && !writer_->close(kPatienceForWriter)) {
        // The system still holds the thread in a file call. The program ends now, so the thread keeps its
        // objects.
        static_cast<void>(writer_.release());
        static_cast<void>(capture_.release());
    }
    writer_ = nullptr;
}

void Recorder::timerCallback() {
    if (writer_ == nullptr)
        return;
    if (writer_->hasEnded())
        complete();
    else if (capture_->phase() != Phase::idle)
        watch();
    else if (writer_->isOpen() && !earlyEnd_)
        arm();
    tellStateChange();
}

bool Recorder::blocksHaveStopped() {
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto count = processor_.blockCount();
    if (std::exchange(lastBlockCount_, count) != count)
        lastBlockTime_ = now;
    return now - lastBlockTime_ >= kPatienceForAudio;
}

/// Looks for an end that the audio thread does not see.
void Recorder::watch() {
    const auto phase = capture_->phase();
    if (phase == Phase::done)
        return;
    const bool isWaiting = phase == Phase::waiting;
    if (blocksHaveStopped()) {
        hadNoAudio_ = isWaiting;
        if (isWaiting && hasStartedTransport_)
            processor_.transport().stop();
        interrupt(isCancelled_ ? CaptureEnd::cancelled : CaptureEnd::noAudio);
    } else if (isWaiting && !processor_.transport().isPlaying()) {
        interrupt(isCancelled_ ? CaptureEnd::cancelled : CaptureEnd::stopped);
    }
}

void Recorder::complete() {
    const auto failure = writer_->failure();
    if (failure)
        interrupt(*failure);
    const auto end = earlyEnd_ ? *earlyEnd_ : failure.value_or(capture_->end());
    const auto message = resultMessage(end);
    capture_->release();
    writer_ = nullptr;
    stopTimer();
    if (message.isNotEmpty())
        showMessage(message);
}

juce::String Recorder::resultMessage(CaptureEnd end) const {
    if (end == CaptureEnd::cancelled)
        return {};
    if (writer_->startError() != StartError::none)
        return startErrorMessage(*writer_);
    if (hadNoAudio_)
        return kNoAudioAtStart;
    if (writer_->frames() == 0)
        return causeText(end) + "The recording has no full bar, so GrooveLM kept no file.";
    const double samplesPerBar = kBeatsPerBar * 60.0 * sampleRate_ / tempo_;
    const int bars = juce::roundToInt(static_cast<double>(writer_->frames()) / samplesPerBar);
    const auto file = writer_->file();
    return causeText(end) + "Recorded " + juce::String(bars) + (bars == 1 ? " bar" : " bars") + ": \"" +
           file.getFileName() + "\". Folder: " + file.getParentDirectory().getFullPathName();
}

void Recorder::showMessage(const juce::String& text) {
    lastMessage_ = text;
    processor_.setNotice(text);
}

void Recorder::tellStateChange() {
    const auto state = view().state;
    if (std::exchange(toldState_, state) != state && onStateChange)
        onStateChange();
}

} // namespace octet
