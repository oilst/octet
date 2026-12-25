// The thread that writes a recording to its file (requirement A4). It does all file calls, because macOS can
// stop a call until the user answers a question.
#pragma once
#include "octet/core/WavFile.h"
#include "standalone/BarCapture.h"
#include <atomic>
#include <juce_core/juce_core.h>
#include <optional>

namespace octet {

/// Makes a new file and writes all full bars of the capture to it. The file is a correct WAV file with full
/// bars at any time. The thread ends after the end of the capture. A file without a bar goes away.
class RecordingWriter final : private juce::Thread {
public:
    struct Job {
        juce::File folder;
        juce::String name; // without ".wav". If the file exists, the new one gets a number
        double sampleRate = 0.0;
        std::int64_t maxFrames = WavFile::maxFrames(WavFile::SampleFormat::pcm24);
    };
    enum class StartError { none, noAccess, folderMissing, other };

    RecordingWriter(BarCapture&, Job);

    /// Only before the capture waits for a bar line. The thread removes the file and ends.
    void abandon() noexcept { isAbandoned_ = true; }
    /// The file exists, so the capture can start.
    bool isOpen() const noexcept { return isOpen_; }
    /// writeFailed or tooLong. The thread then ends, and the file keeps the bars before the problem.
    std::optional<CaptureEnd> failure() const noexcept;
    bool hasEnded() const { return !isThreadRunning(); }
    /// The thread writes the rest without a wait and ends. False if this needs more time.
    bool close(int milliseconds);

    // After the end of the thread.
    StartError startError() const noexcept { return startError_; }
    juce::String startErrorText() const { return startErrorText_; }
    juce::File file() const { return file_; }
    /// The number of frames in the file.
    std::int64_t frames() const noexcept { return savedFrames_; }

private:
    void run() override;
    bool mustEnd() const;
    bool makeFile();
    void failToStart(int systemError);
    void fail(CaptureEnd cause) noexcept { failure_ = cause; }
    void writeBars(WavFile&);
    bool writeReadyFrames(WavFile&);

    BarCapture& capture_;
    const Job job_;
    std::atomic<bool> isAbandoned_{false};
    std::atomic<bool> isOpen_{false};
    std::atomic<CaptureEnd> failure_{CaptureEnd::pressed}; // `pressed`: no failure

    // The thread uses these members until its end.
    juce::File file_;
    StartError startError_ = StartError::none;
    juce::String startErrorText_;
    std::int64_t savedFrames_ = 0;
};

} // namespace octet
