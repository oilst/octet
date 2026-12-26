#include "ClipFile.h"
#include "octet/analysis/ClipAnalysis.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace octet {
namespace {

constexpr std::uintmax_t kMaxFileBytes = 512u * 1024 * 1024;
constexpr double kSilence = -50.0; // dBFS, as in the app
constexpr std::uint32_t kInteger = 1;
constexpr std::uint32_t kFloat = 3;
constexpr std::uint32_t kExtensible = 0xfffe; // the format is then in the first bytes of the GUID

std::uint32_t readNumber(std::string_view bytes, std::size_t at, int count) {
    std::uint32_t value = 0;
    for (int i = 0; i < count; ++i) {
        const auto byte = static_cast<unsigned char>(bytes[at + static_cast<std::size_t>(i)]);
        value |= static_cast<std::uint32_t>(byte) << (8 * i);
    }
    return value;
}

/// The content of the first chunk with this name, or an empty text. A data chunk that is cut is usable.
std::string_view findChunk(std::string_view file, std::string_view name) {
    std::size_t at = 12;
    while (file.size() >= 8 && at <= file.size() - 8) {
        const std::size_t size = readNumber(file, at + 4, 4);
        if (file.substr(at, 4) == name)
            return file.substr(at + 8, size);
        at += 8 + size + size % 2;
    }
    return {};
}

struct Format {
    std::uint32_t code = 0;
    std::size_t channels = 0;
    double sampleRate = 0.0;
    std::size_t sampleBytes = 0;
};

Format readFormat(std::string_view file) {
    const std::string_view chunk = findChunk(file, "fmt ");
    if (!file.starts_with("RIFF") || file.substr(0, 12).substr(8) != "WAVE" || chunk.size() < 16)
        throw std::runtime_error("The clip is not a WAV file.");
    Format format{readNumber(chunk, 0, 2), readNumber(chunk, 2, 2),
                  static_cast<double>(readNumber(chunk, 4, 4)), readNumber(chunk, 14, 2) / 8};
    if (format.code == kExtensible && chunk.size() >= 26)
        format.code = readNumber(chunk, 24, 2);
    const bool isKnown = (format.code == kInteger && (format.sampleBytes == 2 || format.sampleBytes == 3)) ||
                         (format.code == kFloat && format.sampleBytes == 4);
    if (!isKnown || format.channels < 1 || format.channels > 2)
        throw std::runtime_error("The clip needs one or two channels, and samples with 16 or 24 bits, or "
                                 "float samples with 32 bits.");
    if (format.sampleRate != kClipSampleRate)
        throw std::runtime_error("The clip needs 44100 samples in a second. Give octet_render the option "
                                 "--rate 44100.");
    return format;
}

float readSample(std::string_view data, std::size_t at, const Format& format) {
    const std::uint32_t bits = readNumber(data, at, static_cast<int>(format.sampleBytes));
    if (format.code == kFloat)
        return std::bit_cast<float>(bits);
    const int unused = 32 - 8 * static_cast<int>(format.sampleBytes); // moves the sign to its place
    return static_cast<float>(static_cast<double>(static_cast<std::int32_t>(bits << unused)) / 2147483648.0);
}

} // namespace

AudioResult readClipFile(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    std::ifstream stream(path, std::ios::binary);
    if (error || !stream)
        throw std::runtime_error("Cannot read the clip " + path.string());
    if (size > kMaxFileBytes)
        throw std::runtime_error("The file of the clip is too large.");
    const std::string file{std::istreambuf_iterator<char>(stream), {}};
    const Format format = readFormat(file);
    const std::string_view data = findChunk(file, "data");
    const std::size_t frameBytes = format.channels * format.sampleBytes;
    const std::size_t frames =
        std::min(data.size() / frameBytes, static_cast<std::size_t>(kMaxClipSeconds * kClipSampleRate));
    if (static_cast<double>(frames) < kMinClipSeconds * kClipSampleRate)
        throw std::runtime_error("The clip is too short. Use at least 0.2 seconds.");

    std::vector<float> left(frames);
    std::vector<float> right(frames);
    for (std::size_t i = 0; i < frames; ++i) {
        const std::size_t at = i * frameBytes;
        left[i] = readSample(data, at, format);
        right[i] = format.channels == 2 ? readSample(data, at + format.sampleBytes, format) : left[i];
    }
    AudioResult result;
    result.values = measureClip(left, right);
    if (result.values.peak < kSilence)
        throw std::runtime_error("The clip is silent.");
    result.clip = std::make_shared<const AudioClip>(makeClipWav(left, right));
    result.source.duration = result.values.length;
    return result;
}

} // namespace octet
