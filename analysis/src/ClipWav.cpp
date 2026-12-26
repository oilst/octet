#include "clip_signal.h"
#include "octet/analysis/ClipAnalysis.h"
#include <cstdint>

namespace octet {
namespace {

void put(std::string& out, std::uint32_t value, int numBytes) {
    for (int i = 0; i < numBytes; ++i)
        out += static_cast<char>(value >> (8 * i) & 0xffu);
}

/// The mean of two samples as a value of 16 bits.
std::uint32_t encode(float left, float right) {
    const double mono = (analysis::cleanSample(left) + analysis::cleanSample(right)) / 2.0;
    const double value = std::clamp(std::round(mono * 32768.0), -32768.0, 32767.0);
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(value));
}

} // namespace

std::string makeClipWav(std::span<const float> left, std::span<const float> right) {
    constexpr std::uint32_t kHeaderBytes = 44;
    constexpr std::uint32_t kSampleBytes = 2;
    constexpr auto kSamplesPerSecond = static_cast<std::uint32_t>(kClipSampleRate);
    const std::size_t numSamples = std::min(left.size(), right.size());
    const auto dataBytes = static_cast<std::uint32_t>(numSamples) * kSampleBytes;
    std::string wav;
    wav.reserve(kHeaderBytes + dataBytes);
    wav += "RIFF";
    put(wav, kHeaderBytes - 8 + dataBytes, 4);
    wav += "WAVEfmt ";
    put(wav, 16, 4); // size of this chunk
    put(wav, 1, 2);  // PCM
    put(wav, 1, 2);  // mono
    put(wav, kSamplesPerSecond, 4);
    put(wav, kSamplesPerSecond * kSampleBytes, 4);
    put(wav, kSampleBytes, 2);
    put(wav, 8 * kSampleBytes, 2);
    wav += "data";
    put(wav, dataBytes, 4);
    for (std::size_t i = 0; i < numSamples; ++i)
        put(wav, encode(left[i], right[i]), kSampleBytes);
    return wav;
}

} // namespace octet
