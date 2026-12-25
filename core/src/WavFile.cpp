#include "octet/core/WavFile.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <string_view>
#include <system_error>

namespace octet {
namespace {

using SampleFormat = WavFile::SampleFormat;

constexpr std::uint32_t kChannels = 2;
constexpr std::uint32_t kPcmFormat = 1;
constexpr std::uint32_t kFloatFormat = 3;
constexpr std::int64_t kMaxFileBytes = 0xffffffffLL - 100; // the size fields have 32 bits
constexpr float kPcmScale = 8388608.0f;                    // 2 to the power of 23

constexpr std::uint32_t bytesPerSample(SampleFormat format) {
    return format == SampleFormat::pcm24 ? 3 : 4;
}

void put(std::vector<char>& out, std::uint32_t value, std::uint32_t numBytes) {
    for (std::uint32_t i = 0; i < numBytes; ++i)
        out.push_back(static_cast<char>(value >> (8 * i) & 0xffu));
}

void put(std::vector<char>& out, std::string_view text) {
    out.insert(out.end(), text.begin(), text.end());
}

/// The bits of the sample. The last byte of a 24-bit value has no use.
std::uint32_t encode(float sample, SampleFormat format) {
    if (format == SampleFormat::float32)
        return std::bit_cast<std::uint32_t>(sample);
    const float value = std::clamp(std::round(sample * kPcmScale), -kPcmScale, kPcmScale - 1.0f);
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(value));
}

} // namespace

std::int64_t WavFile::maxFrames(SampleFormat format) noexcept {
    return kMaxFileBytes / (kChannels * bytesPerSample(format));
}

WavFile::WavFile(const std::filesystem::path& path, int sampleRate, SampleFormat format)
    : path_(path), format_(format), file_(path, std::ios::binary | std::ios::trunc),
      sampleRate_(static_cast<std::uint32_t>(sampleRate)) {
    writeHeader();
}

std::uint32_t WavFile::bytesPerFrame() const noexcept {
    return kChannels * bytesPerSample(format_);
}

/// A float file needs two more fields in the format chunk and a chunk with the number of frames.
std::uint32_t WavFile::headerBytes() const noexcept {
    return format_ == SampleFormat::pcm24 ? 44 : 58;
}

void WavFile::writeHeader() {
    const bool isFloat = format_ == SampleFormat::float32;
    const std::uint32_t dataBytes = frames_ * bytesPerFrame();
    bytes_.clear();
    put(bytes_, "RIFF");
    put(bytes_, headerBytes() - 8 + dataBytes, 4);
    put(bytes_, "WAVEfmt ");
    put(bytes_, isFloat ? 18 : 16, 4); // size of this chunk
    put(bytes_, isFloat ? kFloatFormat : kPcmFormat, 2);
    put(bytes_, kChannels, 2);
    put(bytes_, sampleRate_, 4);
    put(bytes_, sampleRate_ * bytesPerFrame(), 4);
    put(bytes_, bytesPerFrame(), 2);
    put(bytes_, 8 * bytesPerSample(format_), 2);
    if (isFloat) {
        put(bytes_, 0, 2); // no more format data
        put(bytes_, "fact");
        put(bytes_, 4, 4);
        put(bytes_, frames_, 4);
    }
    put(bytes_, "data");
    put(bytes_, dataBytes, 4);
    file_.write(bytes_.data(), static_cast<std::streamsize>(bytes_.size()));
}

void WavFile::write(const float* left, const float* right, int numSamples) {
    const std::uint32_t numBytes = bytesPerSample(format_);
    bytes_.clear();
    for (int i = 0; i < numSamples; ++i) {
        put(bytes_, encode(left[i], format_), numBytes);
        put(bytes_, encode(right[i], format_), numBytes);
    }
    file_.write(bytes_.data(), static_cast<std::streamsize>(bytes_.size()));
    frames_ += static_cast<std::uint32_t>(numSamples);
}

bool WavFile::saveHeader() {
    file_.seekp(0);
    writeHeader();
    file_.seekp(static_cast<std::streamoff>(headerBytes()) +
                static_cast<std::streamoff>(frames_) * bytesPerFrame());
    file_.flush();
    return !file_.fail();
}

bool WavFile::finish() {
    file_.seekp(0);
    writeHeader();
    file_.close();
    return !file_.fail();
}

bool WavFile::cutTo(std::int64_t frames) {
    file_.close(); // this can write the rest of a buffer, so the new size comes after it
    frames_ = static_cast<std::uint32_t>(frames);
    std::error_code error;
    std::filesystem::resize_file(path_, headerBytes() + static_cast<std::uint64_t>(frames) * bytesPerFrame(),
                                 error);
    file_.clear();
    file_.open(path_, std::ios::binary | std::ios::in | std::ios::out); // keeps the content
    writeHeader();
    file_.close();
    return !error && !file_.fail();
}

} // namespace octet
