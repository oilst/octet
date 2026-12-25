#include "WavFile.h"
#include <bit>
#include <string_view>

namespace octet {
namespace {

constexpr std::uint32_t kChannels = 2;
constexpr std::uint32_t kBytesPerFrame = kChannels * 4;
constexpr std::uint32_t kFloatFormat = 3;
constexpr std::uint32_t kHeaderBytes = 58;

void put(std::vector<char>& out, std::uint32_t value, int numBytes) {
    for (int i = 0; i < numBytes; ++i)
        out.push_back(static_cast<char>(value >> (8 * i) & 0xffu));
}

void put(std::vector<char>& out, std::string_view text) {
    out.insert(out.end(), text.begin(), text.end());
}

} // namespace

WavFile::WavFile(const std::filesystem::path& path, int sampleRate)
    : file_(path, std::ios::binary | std::ios::trunc), sampleRate_(static_cast<std::uint32_t>(sampleRate)) {
    writeHeader();
}

void WavFile::writeHeader() {
    const std::uint32_t dataBytes = frames_ * kBytesPerFrame;
    bytes_.clear();
    put(bytes_, "RIFF");
    put(bytes_, kHeaderBytes - 8 + dataBytes, 4);
    put(bytes_, "WAVEfmt ");
    put(bytes_, 18, 4); // size of this chunk
    put(bytes_, kFloatFormat, 2);
    put(bytes_, kChannels, 2);
    put(bytes_, sampleRate_, 4);
    put(bytes_, sampleRate_ * kBytesPerFrame, 4);
    put(bytes_, kBytesPerFrame, 2);
    put(bytes_, 32, 2); // bits per sample
    put(bytes_, 0, 2);  // no more format data
    put(bytes_, "fact");
    put(bytes_, 4, 4);
    put(bytes_, frames_, 4);
    put(bytes_, "data");
    put(bytes_, dataBytes, 4);
    file_.write(bytes_.data(), static_cast<std::streamsize>(bytes_.size()));
}

void WavFile::write(const float* left, const float* right, int numSamples) {
    bytes_.clear();
    for (int i = 0; i < numSamples; ++i) {
        put(bytes_, std::bit_cast<std::uint32_t>(left[i]), 4);
        put(bytes_, std::bit_cast<std::uint32_t>(right[i]), 4);
    }
    file_.write(bytes_.data(), static_cast<std::streamsize>(bytes_.size()));
    frames_ += static_cast<std::uint32_t>(numSamples);
}

bool WavFile::finish() {
    file_.seekp(0);
    writeHeader();
    file_.close();
    return !file_.fail();
}

} // namespace octet
