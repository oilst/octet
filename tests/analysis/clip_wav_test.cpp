// The clip as a WAV file (F5).
#include "octet/analysis/ClipAnalysis.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <limits>
#include <vector>

using namespace octet;

namespace {

std::string bytes(std::initializer_list<int> values) {
    std::string text;
    for (const int value : values)
        text += static_cast<char>(value);
    return text;
}

int sampleAt(const std::string& wav, std::size_t index) {
    const auto low = static_cast<unsigned char>(wav[44 + 2 * index]);
    const auto high = static_cast<unsigned char>(wav[45 + 2 * index]);
    return static_cast<std::int16_t>(low | high << 8);
}

} // namespace

TEST_CASE("The clip is a mono WAV file with 16 bits and only two chunks (F5)") {
    const std::array left{0.5f, -1.0f, 1.0f};
    const std::array right{0.0f, -1.0f, 1.0f};
    const std::string header = "RIFF" + bytes({42, 0, 0, 0}) + "WAVEfmt " +
                               bytes({16, 0, 0, 0, 1, 0, 1, 0, 0x44, 0xac, 0, 0}) +
                               bytes({0x88, 0x58, 1, 0, 2, 0, 16, 0}) + "data" + bytes({6, 0, 0, 0});
    CHECK(makeClipWav(left, right) == header + bytes({0, 0x20, 0, 0x80, 0xff, 0x7f}));
}

TEST_CASE("A clip of 30 seconds has 2.65 MB (F5)") {
    const std::vector<float> samples(30 * 44100, 0.25f);
    const std::string wav = makeClipWav(samples, samples);
    CHECK(wav.size() == 44 + 2 * samples.size());
    CHECK(wav.size() == 2'646'044);
    CHECK(sampleAt(wav, samples.size() - 1) == 8192);
}

TEST_CASE("The WAV file cuts samples above 1.0 and has silence for bad samples (F5)") {
    constexpr float kInfinity = std::numeric_limits<float>::infinity();
    const std::array samples{1.7f, -3.0f, 1e30f, -1e30f, kInfinity, std::numeric_limits<float>::quiet_NaN()};
    const std::string wav = makeClipWav(samples, samples);
    const std::array expected{32767, -32768, 32767, -32768, 0, 0};
    for (std::size_t i = 0; i < expected.size(); ++i)
        CHECK(sampleAt(wav, i) == expected[i]);
    CHECK(makeClipWav({}, {}).size() == 44);
}
