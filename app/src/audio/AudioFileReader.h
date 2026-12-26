// Reads the audio file of a prompt (F5): the format, the length, the peaks for the picture and the clip. It
// does file work, so it belongs to the thread of the AudioLoader.
#pragma once
#include "audio/AudioFile.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>
#include <string>
#include <vector>

namespace octet {

class AudioFileReader {
public:
    static constexpr int kOverviewPeaks = 400;
    /// An encoder can add silence to a file of exactly 20 minutes.
    static constexpr double kMaxFileSeconds = 20.0 * 60.0 + 0.5;

    /// Opens the file and looks for its format. After a cancel, no result has a use.
    AudioFileReader(const std::string& path, const std::atomic<bool>& isCancelled);

    /// Why GrooveLM cannot use the file, for the user. Empty if no function found a problem until now. After
    /// a problem, the other functions have no use.
    std::string problem() const;
    double duration() const noexcept; // seconds, of the file
    std::int64_t size() const noexcept { return file_.size(); }
    std::int64_t changeTime() const noexcept { return file_.changeTime(); }

    /// The highest samples of equal parts of the file, 0..1. This reads the full file.
    std::vector<float> readOverview();

    struct Clip {
        std::vector<float> left;
        std::vector<float> right; // the same as `left` for a mono file
    };
    /// From this second to the end of the file, but 30 seconds at most, with kClipSampleRate. It has only the
    /// first two channels. All samples are finite.
    Clip readClip(double start);

private:
    class Frames;
    std::unique_ptr<juce::AudioFormatReader> findFormat();
    std::string describeFormatProblem() const;
    bool readFrames(std::int64_t start, float* left, float* right, int numFrames);

    AudioFile file_; // before reader_, which uses it
    bool isEmpty_ = false; // the format is good, but there is no space for audio in the file
    std::unique_ptr<juce::AudioFormatReader> reader_; // null if GrooveLM does not know the format
    std::string formatProblem_;
    bool hasDecoderFailed_ = false;
    std::vector<float*> channels_; // of the file. Null for each channel that GrooveLM does not use
};

} // namespace octet
