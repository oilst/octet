// Writes stereo WAV files. octet_render writes 32-bit float samples, and the recorder of the standalone app
// writes 24-bit samples (requirement A4).
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace octet {

class WavFile {
public:
    enum class SampleFormat { float32, pcm24 };

    /// The largest number of frames that a WAV file can hold.
    static std::int64_t maxFrames(SampleFormat) noexcept;

    /// Replaces a file that exists.
    WavFile(const std::filesystem::path&, int sampleRate, SampleFormat = SampleFormat::float32);
    void write(const float* left, const float* right, int numSamples);
    /// Writes the header for all frames until now and gives everything to the system. The file is then a
    /// correct WAV file, and more frames can follow. Returns false if this or an earlier write failed.
    bool saveHeader();
    /// Writes the final header. Returns false if any write failed, for example because the disk is full.
    bool finish();
    /// Removes all frames after the first `frames` ones, writes the header and closes the file. It also works
    /// after a write that failed. Returns false if it was not possible.
    bool cutTo(std::int64_t frames);

private:
    void writeHeader();
    std::uint32_t bytesPerFrame() const noexcept;
    std::uint32_t headerBytes() const noexcept;

    std::filesystem::path path_;
    SampleFormat format_;
    std::ofstream file_;
    std::uint32_t sampleRate_;
    std::uint32_t frames_ = 0;
    std::vector<char> bytes_;
};

} // namespace octet
