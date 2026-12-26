#include "audio/AudioFileReader.h"
#include "octet/analysis/ClipAnalysis.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace octet {
namespace {

constexpr const char* kCannotOpen = "GrooveLM cannot open the file. Load it again.";
constexpr const char* kCannotRead =
    "GrooveLM cannot read this file. Use a WAV, AIFF, FLAC, MP3 or M4A file without copy protection.";
constexpr const char* kTooLong = "The file is longer than 20 minutes. Use a shorter file.";
constexpr const char* kTooShort = "The file is too short. Use at least 0.2 seconds.";

constexpr int kBlockFrames = 4096; // GrooveLM can stop after each block
/// A damaged header can have any number, and the resampler and the decoders get memory for it. With the
/// lowest rate, the shortest file still has one frame for each peak of the overview.
constexpr double kLowestSampleRate = 2000.0;
constexpr double kHighestSampleRate = 768000.0;
constexpr unsigned int kMaxChannels = 64;
constexpr std::int64_t kMaxWavMetadataBytes = 256 * 1024;

/// The view of a decoder on the file. Each decoder starts at the first byte.
class FileStream final : public juce::InputStream {
public:
    explicit FileStream(AudioFile& file) : file_(file) {}
    juce::int64 getTotalLength() override { return file_.size(); }
    /// Also true after a problem and after a cancel. If not, some decoders would try again without an end.
    bool isExhausted() override { return file_.hasStopped() || position_ >= file_.size(); }
    int read(void* out, int numBytes) override {
        const int count = file_.read(position_, out, numBytes);
        position_ += count;
        return count;
    }
    juce::int64 getPosition() override { return position_; }
    bool setPosition(juce::int64 position) override {
        position_ = std::max<juce::int64>(0, position);
        return true;
    }

private:
    AudioFile& file_;
    juce::int64 position_ = 0;
};

/// As registerBasicFormats(), but without the decoders of JUCE for AIFF and MP3. The one of macOS also reads
/// these files. The one for AIFF reads the header as audio if the file ends too early. The one for MP3 uses
/// memory outside of its tables for a damaged file, and it finds MP3 audio in random data.
void registerFormats(juce::AudioFormatManager& formats) {
    formats.registerFormat(new juce::WavAudioFormat(), true);
    formats.registerFormat(new juce::FlacAudioFormat(), false);
    formats.registerFormat(new juce::OggVorbisAudioFormat(), false);
    formats.registerFormat(new juce::OpusAudioFormat(), false);
    formats.registerFormat(new juce::CoreAudioFormat(), false); // AIFF, MP3, M4A, AAC, CAF
}

/// The WAV decoder of JUCE makes a text of each entry of the metadata. It needs 100 times the memory of the
/// chunks, and it does not look for a cancel. This walk through the chunks is the same as in that decoder.
bool hasMuchWavMetadata(AudioFile& file) {
    const auto textAt = [&file](std::int64_t position) {
        std::string text(4, '\0');
        file.read(position, text.data(), 4);
        return text;
    };
    const auto type = textAt(0);
    if ((type != "RIFF" && type != "RF64") || textAt(8) != "WAVE")
        return false;
    std::int64_t dataLength = 0; // of an RF64 file. It is in the chunk "ds64"
    if (type == "RF64" && textAt(12) == "ds64")
        file.read(28, &dataLength, 8);
    std::int64_t metadata = 0;
    for (std::int64_t position = 12; position + 8 <= file.size() && !file.hasStopped();) {
        const auto chunk = textAt(position);
        std::uint32_t shortLength = 0;
        file.read(position + 4, &shortLength, 4);
        position += 8;
        const bool isLongData = chunk == "data" && dataLength > 0;
        const std::int64_t length = isLongData ? dataLength : shortLength;
        if (chunk != "fmt " && chunk != "ds64" && chunk != "data")
            metadata += 8 + std::min(length, file.size() - position);
        if (metadata > kMaxWavMetadataBytes)
            return true;
        if (length > file.size() - position)
            return false;
        position += length + length % 2;
    }
    return false;
}

bool hasUsableFormat(const juce::AudioFormatReader& reader) {
    return reader.sampleRate >= kLowestSampleRate && reader.sampleRate <= kHighestSampleRate &&
           reader.numChannels > 0 && reader.numChannels <= kMaxChannels;
}

/// One sample that is not a number would stay in the filter of the resampler until the end of the clip.
void cleanSamples(float* samples, int count) {
    constexpr float kHighest = 100.0f; // as in the analysis
    for (int i = 0; i < count; ++i)
        samples[i] = std::isfinite(samples[i]) ? std::clamp(samples[i], -kHighest, kHighest) : 0.0f;
}

float highestSample(const float* samples, int count) {
    const auto range = juce::FloatVectorOperations::findMinAndMax(samples, count);
    return std::max(-range.getStart(), range.getEnd());
}

} // namespace

// --- the format ---

AudioFileReader::AudioFileReader(const std::string& path, const std::atomic<bool>& isCancelled)
    : file_(path, isCancelled), reader_(findFormat()), formatProblem_(describeFormatProblem()) {}

/// Asks each decoder, because the file name can have a wrong ending. JUCE gives the length 0 for a WAV file
/// with a data length behind the end of the file. The decoder of macOS can read some of these files. It also
/// reads the WAV files with much metadata.
std::unique_ptr<juce::AudioFormatReader> AudioFileReader::findFormat() {
    if (!file_.isOpen())
        return nullptr;
    juce::AudioFormatManager formats;
    registerFormats(formats);
    const bool mustSkipWav = hasMuchWavMetadata(file_);
    for (auto* format : formats) {
        if (mustSkipWav && dynamic_cast<juce::WavAudioFormat*>(format) != nullptr)
            continue;
        std::unique_ptr<juce::AudioFormatReader> reader(
            format->createReaderFor(new FileStream(file_), true));
        if (reader == nullptr || !hasUsableFormat(*reader))
            continue;
        if (reader->lengthInSamples > 0)
            return reader;
        const double bytesPerSecond = reader->sampleRate * reader->numChannels * reader->bitsPerSample / 8.0;
        isEmpty_ |= static_cast<double>(file_.size()) < kMinClipSeconds * bytesPerSecond;
    }
    return nullptr;
}

std::string AudioFileReader::describeFormatProblem() const {
    if (!file_.isOpen())
        return file_.isWrongKind() ? kCannotRead : kCannotOpen;
    if (reader_ == nullptr)
        return isEmpty_ ? kTooShort : kCannotRead;
    if (duration() < kMinClipSeconds)
        return kTooShort;
    return duration() > kMaxFileSeconds ? kTooLong : "";
}

std::string AudioFileReader::problem() const {
    // Errors of the disk come first, because they are a possible reason for the others.
    if (file_.isOpen() && !file_.isIntact())
        return kCannotOpen;
    return hasDecoderFailed_ ? kCannotRead : formatProblem_;
}

double AudioFileReader::duration() const noexcept {
    return reader_ != nullptr ? static_cast<double>(reader_->lengthInSamples) / reader_->sampleRate : 0.0;
}

// --- the samples ---

/// False if there is no more audio, because of a problem or a cancel. After the end of the file, the frames
/// are silent.
///
/// The decoder gets a place for each channel, also for those that GrooveLM does not use. The one for M4A
/// files writes the channels in a different sequence, and does not look at the number of places.
bool AudioFileReader::readFrames(std::int64_t start, float* left, float* right, int numFrames) {
    std::fill_n(left, numFrames, 0.0f); // a decoder does not always fill the end
    std::fill_n(right, numFrames, 0.0f);
    if (file_.hasStopped() || hasDecoderFailed_)
        return false;
    channels_.assign(reader_->numChannels, nullptr);
    channels_[0] = left;
    if (channels_.size() > 1)
        channels_[1] = right;
    hasDecoderFailed_ =
        !reader_->read(channels_.data(), static_cast<int>(channels_.size()), start, numFrames);
    cleanSamples(left, numFrames);
    if (channels_.size() > 1)
        cleanSamples(right, numFrames);
    else
        std::copy_n(left, numFrames, right);
    return !file_.hasStopped() && !hasDecoderFailed_;
}

std::vector<float> AudioFileReader::readOverview() {
    std::vector<float> peaks(kOverviewPeaks, 0.0f);
    std::array<float, kBlockFrames> left{};
    std::array<float, kBlockFrames> right{};
    const std::int64_t length = reader_->lengthInSamples;
    const auto firstFrame = [&](std::int64_t peak) { return peak * length / kOverviewPeaks; };
    std::int64_t done = 0;
    for (int peak = 0; peak < kOverviewPeaks;) {
        const auto count = static_cast<int>(std::min<std::int64_t>(kBlockFrames, length - done));
        if (!readFrames(done, left.data(), right.data(), count))
            break;
        // A block can have the end of one part and the start of the next ones.
        for (int offset = 0; offset < count;) {
            const auto end = static_cast<int>(std::min<std::int64_t>(count, firstFrame(peak + 1) - done));
            float& highest = peaks[static_cast<std::size_t>(peak)];
            highest = std::max({highest, highestSample(left.data() + offset, end - offset),
                                highestSample(right.data() + offset, end - offset)});
            offset = end;
            peak += done + end == firstFrame(peak + 1) ? 1 : 0;
        }
        done += count;
    }
    for (float& peak : peaks)
        peak = std::min(peak, 1.0f);
    // If the file ends too early, the FLAC decoder cannot go back. So the clip gets a new decoder. It can
    // find different numbers if a program changed the file in the meantime. problem() then tells it.
    reader_ = findFormat();
    hasDecoderFailed_ |= reader_ == nullptr;
    return peaks;
}

/// The frames of the file from one position, for the resampler.
class AudioFileReader::Frames final : public juce::AudioSource {
public:
    Frames(AudioFileReader& reader, std::int64_t start) : reader_(reader), next_(start) {}
    void prepareToPlay(int, double) override {}
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override {
        reader_.readFrames(next_, info.buffer->getWritePointer(0, info.startSample),
                           info.buffer->getWritePointer(1, info.startSample), info.numSamples);
        next_ += info.numSamples;
    }

private:
    AudioFileReader& reader_;
    std::int64_t next_;
};

AudioFileReader::Clip AudioFileReader::readClip(double start) {
    if (reader_ == nullptr)
        return {};
    const double length = std::clamp(duration() - start, 0.0, kMaxClipSeconds);
    const auto numFrames = static_cast<int>(std::lround(length * kClipSampleRate));
    Clip clip;
    clip.left.resize(static_cast<std::size_t>(numFrames));
    clip.right.resize(static_cast<std::size_t>(numFrames));
    std::array<float*, 2> channels{clip.left.data(), clip.right.data()};
    juce::AudioBuffer<float> buffer(channels.data(), 2, numFrames);

    Frames frames(*this, std::llround(start * reader_->sampleRate));
    juce::ResamplingAudioSource resampler(&frames, false, 2);
    resampler.setResamplingRatio(reader_->sampleRate / kClipSampleRate);
    resampler.prepareToPlay(kBlockFrames, kClipSampleRate);
    for (int done = 0; done < numFrames && !file_.hasStopped() && !hasDecoderFailed_; done += kBlockFrames)
        resampler.getNextAudioBlock({&buffer, done, std::min(kBlockFrames, numFrames - done)});
    return clip;
}

} // namespace octet
