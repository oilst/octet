// The WAV files of octet_render and of the recorder (requirement A4).
#include "FileSizeLimit.h"
#include "octet/core/WavFile.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <iterator>
#include <string>
#include <unistd.h>
#include <vector>

using namespace octet;
using namespace octet::test;
using Format = WavFile::SampleFormat;

namespace {

constexpr int kRate = 48000;

/// A file in a folder of its own. Both disappear with the object.
struct TemporaryFile {
    TemporaryFile() {
        auto name = (std::filesystem::temp_directory_path() / "octet-wav-XXXXXX").string();
        REQUIRE(::mkdtemp(name.data()) != nullptr);
        folder = name;
        path = folder / "test.wav";
    }
    ~TemporaryFile() {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    }
    std::filesystem::path folder;
    std::filesystem::path path;
};

std::string readBytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

template <std::size_t size> std::string bytes(const std::array<int, size>& values) {
    std::string result;
    for (const int value : values)
        result.push_back(static_cast<char>(value));
    return result;
}

std::uint32_t numberAt(const std::string& text, std::size_t start, int numBytes) {
    std::uint32_t value = 0;
    for (int i = numBytes; --i >= 0;)
        value = value << 8 | static_cast<unsigned char>(text.at(start + static_cast<std::size_t>(i)));
    return value;
}

/// The sizes in the header and the size of the file agree with a 24-bit file with this number of frames.
void checkPcmFile(const std::string& content, std::uint32_t frames) {
    CHECK(content.size() == 44 + 6 * frames);
    CHECK(numberAt(content, 4, 4) == 36 + 6 * frames);
    CHECK(numberAt(content, 40, 4) == 6 * frames);
}

} // namespace

TEST_CASE("A 24-bit WAV file has the correct bytes (A4)") {
    const TemporaryFile file;
    WavFile wav(file.path, 44100, Format::pcm24);
    // Half of the smallest step goes away from zero, and full scale is one step below 1.
    const std::array left{-1.0f, 1.0f, 0.5f, 0.5f / 8388608.0f};
    const std::array right{0.0f, -2.0f, -1.0f / 8388608.0f, 0.4f / 8388608.0f};
    wav.write(left.data(), right.data(), 4);
    REQUIRE(wav.finish());
    const auto header = "RIFF" + bytes(std::array{60, 0, 0, 0}) + "WAVEfmt " +
                        bytes(std::array{16, 0, 0, 0, 1, 0, 2, 0, 0x44, 0xac, 0, 0}) +
                        bytes(std::array{0x98, 0x09, 0x04, 0, 6, 0, 24, 0}) +
                        "data" + bytes(std::array{24, 0, 0, 0});
    const auto frames =
        bytes(std::array{0, 0, 0x80, 0, 0, 0, 0xff, 0xff, 0x7f, 0, 0, 0x80}) +
        bytes(std::array{0, 0, 0x40, 0xff, 0xff, 0xff, 1, 0, 0, 0, 0, 0});
    CHECK(readBytes(file.path) == header + frames);
}

TEST_CASE("A float WAV file has the correct bytes (A4)") {
    const TemporaryFile file;
    WavFile wav(file.path, kRate);
    const std::array left{-1.0f, 1.0f};
    const std::array right{0.0f, 2.0f};
    wav.write(left.data(), right.data(), 2);
    REQUIRE(wav.finish());
    const auto header = "RIFF" + bytes(std::array{66, 0, 0, 0}) + "WAVEfmt " +
                        bytes(std::array{18, 0, 0, 0, 3, 0, 2, 0, 0x80, 0xbb, 0, 0}) +
                        bytes(std::array{0, 0xdc, 5, 0, 8, 0, 32, 0, 0, 0}) +
                        "fact" + bytes(std::array{4, 0, 0, 0, 2, 0, 0, 0}) + "data" +
                        bytes(std::array{16, 0, 0, 0});
    const auto frames =
        bytes(std::array{0, 0, 0x80, 0xbf, 0, 0, 0, 0, 0, 0, 0x80, 0x3f, 0, 0, 0, 0x40});
    CHECK(readBytes(file.path) == header + frames);
}

TEST_CASE("After saveHeader, the open file is a correct WAV file, and more frames can follow (A4)") {
    const TemporaryFile file;
    WavFile wav(file.path, kRate, Format::pcm24);
    REQUIRE(wav.saveHeader());
    checkPcmFile(readBytes(file.path), 0);
    const std::vector<float> samples(1000, 0.25f);
    wav.write(samples.data(), samples.data(), 1000);
    REQUIRE(wav.saveHeader());
    const auto first = readBytes(file.path);
    checkPcmFile(first, 1000);
    wav.write(samples.data(), samples.data(), 500);
    REQUIRE(wav.saveHeader());
    const auto second = readBytes(file.path);
    checkPcmFile(second, 1500);
    CHECK(second.substr(44, 6000) == first.substr(44));
    CHECK(second.substr(44 + 6000) == first.substr(44, 3000));
    REQUIRE(wav.finish());
    CHECK(readBytes(file.path) == second);
}

TEST_CASE("cutTo gives a file with the exact number of frames (A4)") {
    const TemporaryFile file;
    WavFile wav(file.path, kRate, Format::pcm24);
    std::vector<float> samples(1000);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = static_cast<float>(i) / 1000.0f;
    wav.write(samples.data(), samples.data(), 1000);
    REQUIRE(wav.saveHeader());
    const auto complete = readBytes(file.path);
    const std::uint32_t frames = GENERATE(0u, 1u, 999u, 1000u);
    REQUIRE(wav.cutTo(frames));
    const auto cut = readBytes(file.path);
    checkPcmFile(cut, frames);
    CHECK(cut.substr(44) == complete.substr(44, 6 * frames));
}

TEST_CASE("A full disk is an error, and cutTo repairs the file (A4)") {
    const TemporaryFile file;
    WavFile wav(file.path, kRate, Format::pcm24);
    const std::vector<float> samples(1000, 0.25f);
    wav.write(samples.data(), samples.data(), 1000);
    REQUIRE(wav.saveHeader());
    const auto good = readBytes(file.path);
    const FileSizeLimit limit(8000);
    wav.write(samples.data(), samples.data(), 1000);
    CHECK_FALSE(wav.saveHeader());
    CHECK_FALSE(wav.saveHeader()); // the error stays
    REQUIRE(wav.cutTo(1000));
    CHECK(readBytes(file.path) == good);
}

TEST_CASE("A WAV file has 4 GB at most (A4)") {
    CHECK(WavFile::maxFrames(Format::pcm24) * 6 <= 0xffffffffLL - 50);
    CHECK(WavFile::maxFrames(Format::float32) * 8 <= 0xffffffffLL - 50);
    CHECK(WavFile::maxFrames(Format::pcm24) / 48000.0 / 3600.0 > 4.1);
}
