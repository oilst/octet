// Writes stereo WAV files with 32-bit float samples.
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace octet {

class WavFile {
public:
    /// The largest number of frames that a WAV file can hold.
    static constexpr std::int64_t kMaxFrames = (0xffffffffLL - 100) / 8;

    WavFile(const std::filesystem::path&, int sampleRate);
    void write(const float* left, const float* right, int numSamples);
    /// Writes the final header. Returns false if any write failed, for example because the disk is full.
    bool finish();

private:
    void writeHeader();

    std::ofstream file_;
    std::uint32_t sampleRate_;
    std::uint32_t frames_ = 0;
    std::vector<char> bytes_;
};

} // namespace octet
