// Records the output of the standalone app to a WAV file with full bars (requirement A4).
//
// BarCapture finds the bar lines, RecordingWriter writes the file, and this class connects them with the
// transport, the settings and the messages for the user. It belongs to the message thread.
#pragma once
#include "plugin/PluginProcessor.h"
#include "standalone/BarCapture.h"
#include "standalone/RecordingWriter.h"
#include <functional>
#include <juce_data_structures/juce_data_structures.h>
#include <memory>
#include <optional>

namespace octet {

class Recorder final : private juce::Timer {
public:
    Recorder(PluginProcessor&, juce::PropertiesFile& settings, std::function<juce::String()> sessionName);
    ~Recorder() override;

    /// The function of the record button: starts, cancels before the first bar line, or ends at the next one.
    void toggle();
    /// Ends the recording now, at the last full bar. Call it before the session changes.
    void interrupt(CaptureEnd);
    /// Ends the recording and waits for the file. Call it before the app ends.
    void close();

    RecordingView view() const;
    /// The folder of the next recording. The default is the folder "Downloads".
    juce::File folder() const;
    void setFolder(const juce::File&);

    std::function<void()> onStateChange;

private:
    void timerCallback() override;
    void start();
    void arm();
    void endBeforeStart(CaptureEnd);
    void watch();
    bool blocksHaveStopped();
    void complete();
    void tellStateChange();
    void showMessage(const juce::String&);
    juce::String resultMessage(CaptureEnd) const;

    PluginProcessor& processor_;
    juce::PropertiesFile& settings_;
    const std::function<juce::String()> sessionName_;
    std::unique_ptr<BarCapture> capture_ = std::make_unique<BarCapture>();
    std::unique_ptr<RecordingWriter> writer_; // null: no recording
    RecordingView::State toldState_ = RecordingView::State::ready;
    juce::String lastMessage_;

    // Of the current recording.
    double tempo_ = 0.0;
    double sampleRate_ = 0.0;
    std::optional<CaptureEnd> earlyEnd_; // the recording ended before the capture started
    bool isCancelled_ = false;           // the user pressed the button before the first bar line
    bool hasStartedTransport_ = false;
    bool hadNoAudio_ = false; // no audio block came before the first bar line
    std::uint32_t lastBlockCount_ = 0;
    double lastBlockTime_ = 0.0; // milliseconds

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Recorder)
};

/// The name of the file, without ".wav".
juce::String recordingName(const juce::String& session, double tempo, juce::Time);

} // namespace octet
