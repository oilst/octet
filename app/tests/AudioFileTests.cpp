// The audio file in the prompt (F5): the reader, its errors, the thread, and the jobs of the processor. All
// files are in a temporary folder.
#include "AllocationWatch.h"
#include "AudioTestFiles.h"
#include "FileReadHook.h"
#include "LockWatch.h"
#include "ShellTestSupport.h"
#include "audio/AudioFileReader.h"
#include "audio/AudioLoader.h"
#include "octet/analysis/ClipAnalysis.h"
#include <AudioToolbox/AudioToolbox.h>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <chrono>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <sys/stat.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>

using namespace octet;
using namespace octet::test;
using Catch::Matchers::WithinAbs;

namespace {

constexpr const char* kCannotOpen = "GrooveLM cannot open the file. Load it again.";
constexpr const char* kCannotRead =
    "GrooveLM cannot read this file. Use a WAV, AIFF, FLAC, MP3 or M4A file without copy protection.";
constexpr const char* kTooLong = "The file is longer than 20 minutes. Use a shorter file.";
constexpr const char* kTooShort = "The file is too short. Use at least 0.2 seconds.";
constexpr const char* kSilent = "This part of the file is silent. Select a different start.";

const std::atomic<bool> kNotCancelled{false};

octet::AudioSource sourceAt(const std::string& path, double start = 0.0) {
    octet::AudioSource source;
    source.path = path;
    source.name = "loop";
    source.start = start;
    return source;
}

AudioResult load(const std::string& path, double start = 0.0) {
    return loadAudio(sourceAt(path, start), kNotCancelled);
}
std::string problemOf(const std::string& path) {
    const AudioResult result = load(path);
    CHECK(result.clip == nullptr);
    return result.error;
}

/// The number of frames in a mono WAV file with 16 bits.
double framesOf(const AudioResult& result) {
    REQUIRE(result.clip != nullptr);
    return static_cast<double>(result.clip->wav.size() - 44) / 2.0;
}

/// The highest difference between a channel of the clip and the tone of a channel of the file.
double differenceFromTone(const std::vector<float>& samples, int channel, double start) {
    double highest = 0.0;
    for (std::size_t i = 100; i + 100 < samples.size(); ++i) { // the filter of the resampler starts at 0
        const double seconds = start + static_cast<double>(i) / kClipSampleRate;
        highest = std::max(highest, std::abs(static_cast<double>(samples[i] - toneSample(channel, seconds))));
    }
    return highest;
}

/// Writes a file with the encoder of macOS. JUCE has none for these formats.
void writeWithMacOs(const juce::File& file, AudioFileTypeID type, AudioFormatID format,
                    AudioChannelLayoutTag layoutTag, const juce::AudioBuffer<float>& audio) {
    const auto numChannels = static_cast<UInt32>(audio.getNumChannels());
    AudioStreamBasicDescription client{};
    client.mSampleRate = 44100.0;
    client.mFormatID = kAudioFormatLinearPCM;
    client.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    client.mBitsPerChannel = 32;
    client.mChannelsPerFrame = numChannels;
    client.mFramesPerPacket = 1;
    client.mBytesPerFrame = client.mBytesPerPacket = 4 * numChannels;
    AudioStreamBasicDescription data = client;
    if (format != kAudioFormatLinearPCM) {
        data = {};
        data.mSampleRate = client.mSampleRate;
        data.mFormatID = format;
        data.mChannelsPerFrame = numChannels;
    }
    if (type == kAudioFileAIFCType)
        data.mFormatFlags |= kAudioFormatFlagIsBigEndian;
    AudioChannelLayout layout{};
    layout.mChannelLayoutTag = layoutTag;
    const auto path = file.getFullPathName().toStdString();
    const auto url = CFURLCreateFromFileSystemRepresentation(
        nullptr, reinterpret_cast<const UInt8*>(path.data()), static_cast<CFIndex>(path.size()), false);
    ExtAudioFileRef output = nullptr;
    const auto status =
        ExtAudioFileCreateWithURL(url, type, &data, &layout, kAudioFileFlags_EraseFile, &output);
    CFRelease(url);
    REQUIRE(status == noErr);
    REQUIRE(ExtAudioFileSetProperty(output, kExtAudioFileProperty_ClientDataFormat, sizeof(client),
                                    &client) == noErr);
    std::vector<float> samples;
    for (int i = 0; i < audio.getNumSamples(); ++i)
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            samples.push_back(audio.getSample(channel, i));
    AudioBufferList list{};
    list.mNumberBuffers = 1;
    list.mBuffers[0] = {numChannels, static_cast<UInt32>(samples.size() * sizeof(float)), samples.data()};
    CHECK(ExtAudioFileWrite(output, static_cast<UInt32>(audio.getNumSamples()), &list) == noErr);
    CHECK(ExtAudioFileDispose(output) == noErr);
}

/// Changes a number with four bytes in a file. `offset` counts from the end of the name of the chunk.
void patch(const juce::File& file, const char* chunk, int offset, std::uint32_t value) {
    juce::MemoryBlock data;
    REQUIRE(file.loadFileAsData(data));
    const std::string bytes(static_cast<const char*>(data.getData()), data.getSize());
    const auto place = bytes.find(chunk);
    REQUIRE(place != std::string::npos);
    data.copyFrom(&value, static_cast<int>(place) + 4 + offset, 4);
    REQUIRE(file.replaceWithData(data.getData(), data.getSize()));
}

} // namespace

// --- the formats ---

TEST_CASE("GrooveLM reads WAV, AIFF, FLAC and Ogg files with different sample rates (F5)") {
    const AudioFiles files;
    const double sampleRate = GENERATE(8000.0, 44100.0, 48000.0, 96000.0, 192000.0);
    const auto name = GENERATE(as<std::string>(), "WAV", "AIFF", "FLAC", "Ogg");
    if (name == "Ogg" && sampleRate > 100000.0)
        return; // the encoder does not have this rate
    CAPTURE(sampleRate, name);
    std::unique_ptr<juce::AudioFormat> format;
    if (name == "WAV")
        format = std::make_unique<juce::WavAudioFormat>();
    else if (name == "AIFF")
        format = std::make_unique<juce::AiffAudioFormat>();
    else if (name == "FLAC")
        format = std::make_unique<juce::FlacAudioFormat>();
    else
        format = std::make_unique<juce::OggVorbisAudioFormat>();
    writeAudio(*format, files.file("a file"), makeTone(1.5, sampleRate), sampleRate); // without an ending

    AudioFileReader reader(files.path("a file"), kNotCancelled);
    CHECK(reader.problem().empty());
    CHECK_THAT(reader.duration(), WithinAbs(1.5, 0.001));
    const auto clip = reader.readClip(0.5);
    CHECK(reader.problem().empty());
    CHECK_THAT(static_cast<double>(clip.left.size()), WithinAbs(44100.0, 50.0));
    CHECK(clip.right.size() == clip.left.size());
    // The filter for 8 kHz has a delay of some samples. Ogg is not exact.
    const double limit = sampleRate < 10000.0 || name == "Ogg" ? 0.2 : 0.03;
    CHECK(differenceFromTone(clip.left, 0, 0.5) < limit);
    CHECK(differenceFromTone(clip.right, 1, 0.5) < limit);

    const AudioResult result = load(files.path("a file"));
    CHECK(result.error.empty());
    CHECK_FALSE(result.isSilent);
    CHECK_THAT(framesOf(result), WithinAbs(66150.0, 70.0));
    CHECK_THAT(result.values.length, WithinAbs(1.5, 0.002));
}

TEST_CASE("GrooveLM reads M4A and CAF files with the decoder of macOS (F5)") {
    const AudioFiles files;
    const bool isM4a = GENERATE(true, false);
    writeWithMacOs(files.file("loop"), isM4a ? kAudioFileM4AType : kAudioFileCAFType,
                   isM4a ? kAudioFormatMPEG4AAC : kAudioFormatLinearPCM, kAudioChannelLayoutTag_Stereo,
                   makeTone(2.0, 44100.0));
    AudioFileReader reader(files.path("loop"), kNotCancelled);
    CHECK(reader.problem().empty());
    CHECK_THAT(reader.duration(), WithinAbs(2.0, 0.001));
    const auto clip = reader.readClip(0.5);
    CHECK(differenceFromTone(clip.left, 0, 0.5) < 0.1);
    CHECK(differenceFromTone(clip.right, 1, 0.5) < 0.1);
}

TEST_CASE("The clip has the first two channels, and a mono file has the same audio on both sides (F5)") {
    const AudioFiles files;
    const int numChannels = GENERATE(range(1, 9));
    CAPTURE(numChannels);
    AudioFileReader reader(files.wav("loop.wav", makeTone(0.5, 44100.0, numChannels)), kNotCancelled);
    const auto clip = reader.readClip(0.0);
    CHECK(reader.problem().empty());
    CHECK(differenceFromTone(clip.left, 0, 0.0) < 0.01);
    CHECK(differenceFromTone(clip.right, numChannels == 1 ? 0 : 1, 0.0) < 0.01);
}

TEST_CASE("In a file with the centre as its first channel, the clip has the left and the right one (F5)") {
    const AudioFiles files;
    // The sequence of the file: C, Lc, Rc, L, R, Ls, Rs, LFE.
    writeWithMacOs(files.file("loop.caf"), kAudioFileCAFType, kAudioFormatLinearPCM,
                   kAudioChannelLayoutTag_MPEG_7_1_B, makeTone(0.5, 44100.0, 8));
    AudioFileReader reader(files.path("loop.caf"), kNotCancelled);
    const auto clip = reader.readClip(0.0);
    CHECK(reader.problem().empty());
    CHECK(differenceFromTone(clip.left, 3, 0.0) < 0.01);
    CHECK(differenceFromTone(clip.right, 4, 0.0) < 0.01);
}

TEST_CASE("Samples that are not numbers do not change the rest of the clip (F5)") {
    const AudioFiles files;
    auto tone = makeTone(1.0, 48000.0);
    tone.setSample(0, 200, std::numeric_limits<float>::quiet_NaN());
    tone.setSample(1, 300, std::numeric_limits<float>::infinity());
    tone.setSample(1, 301, -std::numeric_limits<float>::max());
    AudioFileReader reader(files.wav("float.wav", tone, 48000.0, 32), kNotCancelled);
    const auto clip = reader.readClip(0.0);
    CHECK_THAT(clip.left[30000], WithinAbs(toneSample(0, 30000 / kClipSampleRate), 0.03));
    CHECK_THAT(clip.right[30000], WithinAbs(toneSample(1, 30000 / kClipSampleRate), 0.03));
    for (const float peak : reader.readOverview())
        CHECK((peak >= 0.0f && peak <= 1.0f));
}

// --- the overview and the start ---

TEST_CASE("The overview has 400 peaks of the full file (F5)") {
    const AudioFiles files;
    const int numFrames = GENERATE(8820, 100003); // less and more than one block for each peak
    juce::AudioBuffer<float> audio(2, numFrames);
    audio.clear();
    for (int i = 0; i < numFrames; ++i) // a ramp, on one side in each half
        audio.setSample(i < numFrames / 2 ? 0 : 1, i,
                        static_cast<float>(i % 2 == 0 ? i : -i) / static_cast<float>(numFrames));
    const auto source = load(files.wav("ramp.wav", audio, 44100.0, 24)).source;
    CHECK_THAT(source.duration, WithinAbs(numFrames / 44100.0, 1e-9));
    REQUIRE(source.overview.size() == 400);
    for (std::size_t i = 0; i < 400; ++i)
        CHECK_THAT(source.overview[i], WithinAbs((static_cast<double>(i) + 1.0) / 400.0, 0.002));
}

TEST_CASE("The clip starts at the start and has 30 seconds at most (F5)") {
    const AudioFiles files;
    const auto path = files.wav("long.wav", makeTone(40.0, 8000.0), 8000.0);
    CHECK(framesOf(load(path)) == 30 * 44100);
    CHECK(framesOf(load(path, 9.5)) == 30 * 44100);
    CHECK(framesOf(load(path, 25.0)) == 15 * 44100);
    const auto late = load(path, 1000.0); // the shortest clip
    CHECK_THAT(late.source.start, WithinAbs(39.8, 1e-9));
    CHECK(framesOf(late) == 8820);
    CHECK(load(path, -3.0).source.start == 0.0);
    CHECK(load(path, std::numeric_limits<double>::quiet_NaN()).source.start == 0.0);
}

TEST_CASE("A new start reads only the clip (F5)") {
    const AudioFiles files;
    const auto path = files.tone("loop.wav", 40.0);
    int fullReads = 0;
    AudioResult first;
    {
        const FileReadHook count([](int) { return 0; });
        first = load(path);
        fullReads = FileReadHook::reads();
    }
    auto source = first.source;
    source.start = 39.0;
    {
        const FileReadHook count([](int) { return 0; });
        const auto next = loadAudio(source, kNotCancelled);
        CHECK(framesOf(next) == 44100);
        CHECK((next.source.overview == first.source.overview)); // without a long text
        CHECK(FileReadHook::reads() * 10 < fullReads);
    }
    auto quiet = makeTone(20.0, 44100.0);
    quiet.applyGain(0.5f);
    files.wav("loop.wav", quiet); // a different file with the same path
    const auto changed = loadAudio(source, kNotCancelled);
    CHECK_THAT(changed.source.duration, WithinAbs(20.0, 1e-9));
    CHECK_THAT(changed.source.start, WithinAbs(19.8, 1e-9));
    REQUIRE(changed.source.overview.size() == 400);
    CHECK_THAT(changed.source.overview[0], WithinAbs(0.4, 0.001));
    quiet.applyGain(0.5f);
    files.wav("loop.wav", quiet); // also with the same duration
    const auto again = loadAudio(changed.source, kNotCancelled);
    CHECK_THAT(again.source.duration, WithinAbs(20.0, 1e-9));
    CHECK_THAT(again.source.overview[0], WithinAbs(0.2, 0.001));
}

TEST_CASE("A file with opposite channels gives its louder channel (F5)") {
    const AudioFiles files;
    const float level = GENERATE(-1.0f, -0.999f); // the mix is silent, or almost silent
    const int louder = GENERATE(0, 1);
    auto audio = makeTone(3.0, 44100.0);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        audio.setSample(1 - louder, i, level * audio.getSample(louder, i));
    const auto result = load(files.wav("opposite.wav", audio, 44100.0, 24));
    CHECK(result.error.empty());
    REQUIRE(result.clip != nullptr);
    CHECK_THAT(result.values.peak, WithinAbs(louder == 0 ? -1.9 : -8.0, 0.1));
    CHECK(result.values.stereoWidth > 99.0);
    REQUIRE(result.values.notes.size() == 1);
    CHECK(result.values.notes[0].note == (louder == 0 ? 69 : 76)); // 440 Hz and 660 Hz
    // The audio is also there for the model.
    const auto* samples = reinterpret_cast<const std::int16_t*>(result.clip->wav.data() + 44);
    CHECK(*std::max_element(samples, samples + 44100) > (louder == 0 ? 26000 : 13000));
}

// --- the errors ---

TEST_CASE("GrooveLM tells why it cannot use a file (F5)") {
    const AudioFiles files;
    const auto good = files.tone("good.wav");

    SECTION("an unknown format") {
        files.file("text.wav").replaceWithText(juce::String::repeatedString("not audio ", 500));
        CHECK(problemOf(files.path("text.wav")) == kCannotRead);
        files.file("empty.mp3").create();
        CHECK(problemOf(files.path("empty.mp3")) == kCannotRead);
        juce::MemoryBlock noise(100000);
        juce::Random(7).fillBitsRandomly(noise.getData(), noise.getSize());
        files.file("noise.mp3").replaceWithData(noise.getData(), noise.getSize());
        CHECK(problemOf(files.path("noise.mp3")) == kCannotRead);
    }
    SECTION("no file") {
        const auto result = load(files.path("missing.wav"));
        CHECK(result.error == kCannotOpen);
        CHECK(result.source.path == files.path("missing.wav")); // the interface shows its name
        CHECK_FALSE(result.isSilent);
        CHECK(problemOf("") == kCannotOpen);
    }
    SECTION("no access") {
        if (::geteuid() == 0)
            SKIP("The administrator can open each file");
        REQUIRE(::chmod(good.c_str(), 0) == 0);
        CHECK(problemOf(good) == kCannotOpen);
    }
    SECTION("a duration at the limits") {
        CHECK(problemOf(files.tone("short.wav", 0.199)) == kTooShort);
        CHECK(problemOf(files.tone("nothing.wav", 0.0)) == kTooShort);
        CHECK(load(files.tone("shortest.wav", 0.2)).error.empty());
        juce::AudioBuffer<float> silence(1, 8000 * 1201);
        silence.clear();
        CHECK(problemOf(files.wav("long.wav", silence, 8000.0)) == kTooLong);
        silence.setSize(1, 8000 * 1200, true);
        CHECK(problemOf(files.wav("longest.wav", silence, 8000.0)) == kSilent); // it is not too long
    }
    SECTION("silence") {
        auto quiet = makeTone(2.0, 44100.0);
        quiet.applyGain(0, 44100, 0.0036f); // -51 dBFS in the mix
        const auto path = files.wav("quiet.wav", quiet, 44100.0, 24);
        const auto loud = load(path, 0.5);
        CHECK(loud.error.empty()); // the clip continues to the loud part
        quiet.applyGain(44100, 44100, 0.0036f);
        const auto result = load(files.wav("quiet.wav", quiet, 44100.0, 24), 0.5);
        CHECK(result.error == kSilent);
        CHECK(result.isSilent);
        CHECK(result.clip == nullptr);
        CHECK(result.source.duration == 2.0); // the user can select a different start
        CHECK(result.source.start == 0.5);
        CHECK(result.source.overview.size() == 400);
        quiet.applyGain(1.6f); // -47 dBFS
        CHECK(load(files.wav("quiet.wav", quiet, 44100.0, 24)).error.empty());
    }
    SECTION("no memory") {
        const FileReadHook hook([](int number) -> int {
            if (number == 3)
                throw std::bad_alloc();
            return 0;
        });
        CHECK(problemOf(good) == "There is not sufficient memory for this file.");
    }
}

TEST_CASE("GrooveLM reads only regular files and never waits for one (F5)") {
    const AudioFiles files;
    const auto pipe = files.path("pipe.wav");
    REQUIRE(::mkfifo(pipe.c_str(), 0600) == 0);
    REQUIRE(::symlink(pipe.c_str(), files.path("link to pipe.wav").c_str()) == 0);
    REQUIRE(::symlink("/dev/zero", files.path("link to device.wav").c_str()) == 0);
    REQUIRE(files.file("folder.wav").createDirectory());
    CHECK(problemOf(pipe) == kCannotRead);
    CHECK(problemOf(files.path("link to pipe.wav")) == kCannotRead);
    CHECK(problemOf(files.path("link to device.wav")) == kCannotRead);
    CHECK(problemOf(files.path("folder.wav")) == kCannotRead);
    const auto good = files.tone("good.wav");
    REQUIRE(::symlink(good.c_str(), files.path("link.wav").c_str()) == 0);
    CHECK(load(files.path("link.wav")).error.empty());
}

TEST_CASE("A damaged header does not stop GrooveLM and does not use much memory (F5)") {
    const AudioFiles files;
    const auto path = files.tone("loop.wav");
    const auto wav = files.file("loop.wav");
    SECTION("a data length that is larger than the file, as from a program that writes to a pipe") {
        patch(wav, "data", 0, GENERATE(0xFFFFFFFFu, 0x7FFFFFFFu, 600000u));
        const auto result = load(path);
        CHECK(result.error.empty());
        CHECK_THAT(result.source.duration, WithinAbs(3.0, 0.001));
    }
    SECTION("a sample rate that no file has") {
        patch(wav, "fmt ", 8, GENERATE(0xFFFFFFFFu, 0u, 1u, 1000000u));
        const auto result = load(path);
        CHECK((result.error.empty() || result.error == kCannotRead)); // macOS corrects some of them
    }
    SECTION("the length of a FLAC file") {
        juce::FlacAudioFormat format;
        writeAudio(format, files.file("loop.flac"), makeTone(3.0, 44100.0), 44100.0);
        const auto bytes = GENERATE(0xFFFFFFFFu, 0x0000B400u); // about 1 day, and 268 s
        patch(files.file("loop.flac"), "fLaC", 18, bytes);
        const auto result = load(files.path("loop.flac"));
        CHECK(result.error == (bytes == 0xFFFFFFFFu ? kTooLong : ""));
    }
    SECTION("the file ends too early") {
        const bool isAiff = GENERATE(false, true);
        const int bits = GENERATE(16, 24, 32);
        CAPTURE(isAiff, bits);
        if (isAiff && bits == 32) { // JUCE writes no AIFF file with 32 bits
            writeWithMacOs(wav, kAudioFileAIFCType, kAudioFormatLinearPCM, kAudioChannelLayoutTag_Stereo,
                           makeTone(3.0, 44100.0));
        } else {
            juce::WavAudioFormat asWav;
            juce::AiffAudioFormat asAiff;
            writeAudio(isAiff ? static_cast<juce::AudioFormat&>(asAiff) : asWav, wav, makeTone(3.0, 44100.0),
                       44100.0, bits);
        }
        juce::MemoryBlock data;
        REQUIRE(wav.loadFileAsData(data));
        REQUIRE(wav.replaceWithData(data.getData(), data.getSize() / 2));
        const auto result = load(path);
        CHECK(result.error.empty());
        CHECK_THAT(result.source.duration, WithinAbs(isAiff ? 3.0 : 1.5, 0.01)); // macOS trusts the header
        AudioFileReader reader(path, kNotCancelled);
        const auto clip = reader.readClip(0.0);
        REQUIRE(clip.left.size() > 60000);
        CHECK(differenceFromTone({clip.left.begin(), clip.left.begin() + 60000}, 0, 0.0) < 0.01);
        CHECK(differenceFromTone({clip.right.begin(), clip.right.begin() + 60000}, 1, 0.0) < 0.01);
        if (isAiff)
            CHECK(std::all_of(clip.left.begin() + 67000, clip.left.end(), [](float x) { return x == 0.0f; }));
    }
}

TEST_CASE("Much metadata in a WAV file does not need much time or memory (F5)") {
    const AudioFiles files;
    const auto path = files.tone("loop.wav");
    juce::MemoryBlock wav;
    REQUIRE(files.file("loop.wav").loadFileAsData(wav));
    const auto chunkType = GENERATE(as<std::string>(), "smpl", "cue ", "LIST");
    const std::uint32_t length = GENERATE(1000u, 16u << 20);
    CAPTURE(chunkType, length);
    std::vector<std::uint32_t> words(length / 4);
    if (chunkType == "smpl") {
        words[7] = (length - 36) / 24; // the number of loops
    } else if (chunkType == "cue ") {
        words[0] = (length - 4) / 24; // the number of cues
    } else {
        std::memcpy(words.data(), "adtl", 4);
        for (std::size_t i = 1; i + 4 <= words.size(); i += 4) {
            std::memcpy(&words[i], "labl", 4);
            words[i + 1] = 8;
        }
    }
    const juce::int64 first = 12; // the first chunk, before the format
    juce::MemoryOutputStream chunk;
    chunk.write(chunkType.data(), 4);
    chunk.writeInt(static_cast<int>(length));
    chunk.write(words.data(), length);
    wav.insert(chunk.getData(), chunk.getDataSize(), static_cast<std::size_t>(first));
    const auto total = static_cast<std::uint32_t>(wav.getSize() - 8);
    wav.copyFrom(&total, 4, 4);
    REQUIRE(files.file("loop.wav").replaceWithData(wav.getData(), wav.getSize()));

    const auto start = std::chrono::steady_clock::now();
    const auto result = load(path);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5)); // before: 11 to 20 s
    CHECK(result.error.empty());
    CHECK_THAT(result.source.duration, WithinAbs(3.0, 0.001));
    AudioFileReader reader(path, kNotCancelled);
    const auto clip = reader.readClip(0.0);
    CHECK(differenceFromTone(clip.left, 0, 0.0) < 0.01);
    CHECK(differenceFromTone(clip.right, 1, 0.0) < 0.01);
}

TEST_CASE("GrooveLM finds a problem of the disk and a change of the file during the read (F5)") {
    const AudioFiles files;
    const auto path = files.tone("loop.wav", 10.0);
    const int when = GENERATE(1, 2, 12); // at the format, at the overview, and at the clip
    enum class Event { diskError, shorter, longer, newData, deleted, replaced };
    const auto event = GENERATE(Event::diskError, Event::shorter, Event::longer, Event::newData,
                                Event::deleted, Event::replaced);
    CAPTURE(when, static_cast<int>(event));
    const FileReadHook hook([&](int number) {
        if (number != when)
            return 0;
        const auto file = files.file("loop.wav");
        switch (event) {
        case Event::diskError:
            return EIO; // as after the removal of a volume
        case Event::shorter:
            ::truncate(path.c_str(), 1000);
            break;
        case Event::longer:
            file.appendText("more");
            break;
        case Event::newData:
            ::utimes(path.c_str(), nullptr);
            break;
        case Event::deleted:
            file.deleteFile();
            break;
        case Event::replaced: // as programs save a file: the open file does not change
            files.tone("other.wav", 1.0);
            files.file("other.wav").moveFileTo(file);
            break;
        }
        return 0;
    });
    const auto result = load(path);
    if (event == Event::deleted || event == Event::replaced) {
        CHECK(result.error.empty());
        CHECK_THAT(result.source.duration, WithinAbs(10.0, 1e-9));
        CHECK(result.clip != nullptr);
    } else {
        CHECK(result.error == kCannotOpen);
        CHECK(result.clip == nullptr);
        // A picture that is not complete must not stay for the next job.
        CHECK((result.source.overview.empty() || when == 12));
    }
}

TEST_CASE("A cancel stops the read in each step (F5)") {
    const AudioFiles files;
    juce::FlacAudioFormat format;
    writeAudio(format, files.file("loop.flac"), makeTone(60.0, 44100.0), 44100.0);
    if (GENERATE(false, true)) // JUCE decodes the full file if the header does not have the length
        patch(files.file("loop.flac"), "fLaC", 18, 0);
    const auto path = files.path("loop.flac");
    int allReads = 0;
    {
        const FileReadHook count([](int) { return 0; });
        REQUIRE(load(path).error.empty());
        allReads = FileReadHook::reads();
    }
    const int when = GENERATE_COPY(1, 2, allReads / 2, allReads - 1);
    CAPTURE(when, allReads);
    std::atomic<bool> isCancelled{false};
    const FileReadHook hook([&](int number) {
        if (number == when)
            isCancelled = true;
        return 0;
    });
    CHECK(loadAudio(sourceAt(path), isCancelled).clip == nullptr);
    CHECK(FileReadHook::reads() == when);
}

// --- the thread ---

namespace {

/// Waits for this number of results. Fewer after 10 seconds.
std::vector<AudioLoader::Finished> waitForResults(AudioLoader& loader, std::size_t count) {
    std::vector<AudioLoader::Finished> all;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (all.size() < count && std::chrono::steady_clock::now() < end) {
        for (auto& finished : loader.takeFinished())
            all.push_back(std::move(finished));
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return all;
}

/// A volume that needs 20 ms for each read. The file with 40 s then needs more than 2 s.
int readSlowly(int) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    return 0;
}

} // namespace

TEST_CASE("Each track has one job, and a new one stops the job before (F5)") {
    const AudioFiles files;
    const auto first = files.tone("first.wav", 1.0);
    const auto second = files.tone("second.wav", 2.0);
    AudioLoader loader;
    {
        HeldReads held;
        loader.start(1, 10, sourceAt(first));
        REQUIRE(held.waitForRead());
        loader.start(2, 11, sourceAt(first)); // these wait
        loader.start(2, 12, sourceAt(second));
        loader.start(3, 13, sourceAt(first));
        loader.start(1, 14, sourceAt(second));
        CHECK(loader.takeFinished().empty());
        held.open();
        const auto finished = waitForResults(loader, 3);
        REQUIRE(finished.size() == 3);
        for (std::size_t i = 0; i < 3; ++i) {
            CHECK(finished[i].job == std::vector<std::uint64_t>{12, 13, 14}[i]);
            CHECK(finished[i].trackId == std::vector<std::uint64_t>{2, 3, 1}[i]);
            CHECK(finished[i].result.source.duration == std::vector<double>{2.0, 1.0, 2.0}[i]);
        }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(loader.takeFinished().empty());
}

TEST_CASE("The loader stops the jobs that nobody needs (F5)") {
    const AudioFiles files;
    const auto path = files.tone("loop.wav", 1.0);
    AudioLoader loader;
    HeldReads held;
    for (std::uint64_t i = 1; i <= 4; ++i)
        loader.start(i, 10 + i, sourceAt(path));
    REQUIRE(held.waitForRead());
    loader.keepOnly({13, 99});
    loader.start(5, 15, sourceAt(path));
    held.open();
    const auto finished = waitForResults(loader, 2);
    REQUIRE(finished.size() == 2);
    CHECK(finished[0].job == 13);
    CHECK(finished[1].job == 15);
}

TEST_CASE("The destructor of the loader does not wait for the end of a job (F5)") {
    const AudioFiles files;
    const auto path = files.tone("loop.wav", 40.0);
    const FileReadHook slow(readSlowly);
    {
        AudioLoader loader;
        loader.start(1, 1, sourceAt(path));
        loader.start(2, 2, sourceAt(path));
        while (FileReadHook::reads() < 3)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(FileReadHook::reads() < 40);
}

// --- the jobs of the processor ---

namespace {

/// A host with an empty session and a file.
struct AudioHost : AudioFiles, Host {
    AudioHost() {
        setState(saveSession(makeNewSession("csound")));
        runMessages(0.1);
        log.clear();
    }

    std::uint64_t id(std::size_t index = 0) const { return session().tracks.at(index).id; }
    void start(const std::string& path, double startSeconds = 0.0, std::uint64_t trackId = 0) {
        processor->startAudio(trackId != 0 ? trackId : id(), sourceAt(path, startSeconds), true);
    }
    /// A copy of the data. Empty without a file.
    std::optional<TrackAudio> audio(std::uint64_t trackId = 0) const {
        const auto track = trackId != 0 ? trackId : id();
        std::optional<TrackAudio> copy;
        processor->gate().edit([&](SessionController& c) {
            if (const auto* found = c.audio(track))
                copy = *found;
        });
        return copy;
    }
    bool waitForAudio(std::uint64_t trackId = 0) const {
        return runUntil([&] {
            const auto now = audio(trackId);
            return now && !now->needsMeasure;
        });
    }
    void edit(const std::function<void(SessionController&)>& action) const { processor->gate().edit(action); }
};

} // namespace

TEST_CASE("The processor measures a file, and the project does not change (F5, H6)") {
    AudioHost host;
    std::string state = host.state();
    if (GENERATE(false, true)) { // also after a state that GrooveLM cannot read: the bytes must stay
        state = "nonsense";
        host.setState(state);
        runMessages(0.1);
        host.log.clear();
    }
    host.start(host.tone("loop.wav", 2.0), 0.5);
    REQUIRE(host.audio());
    CHECK(host.audio()->needsMeasure);
    REQUIRE(host.waitForAudio());
    const auto audio = *host.audio();
    CHECK(audio.problem.empty());
    CHECK(audio.job == 0);
    REQUIRE(audio.clip);
    CHECK(audio.clip->wav.size() == 44 + 2 * 66150);
    CHECK_THAT(audio.values.length, WithinAbs(1.5, 1e-6));
    CHECK(audio.source.start == 0.5);
    CHECK(audio.source.overview.size() == 400);

    host.start(host.path("missing.wav"));
    REQUIRE(host.waitForAudio());
    CHECK(host.audio()->problem == kCannotOpen);
    CHECK(host.audio()->clip == audio.clip); // the clip from before stays
    host.edit([&](SessionController& c) { c.setAudioMode(host.id(), AudioMode::imitate); });
    host.edit([&](SessionController& c) { c.removeAudio(host.id()); });
    runMessages(0.15);
    CHECK(host.log.projectChanges == 0);
    CHECK(host.log.values.empty());
    CHECK(host.state() == state);
}

TEST_CASE("A job continues if the user closes the editor (F5)") {
    AudioHost host;
    host.openEditor();
    HeldReads held(2);
    host.start(host.tone("loop.wav"));
    REQUIRE(held.waitForRead());
    host.closeEditor();
    held.open();
    REQUIRE(host.waitForAudio());
    CHECK(host.audio()->clip);
}

TEST_CASE("A processor can go away during a job (F5)") {
    const AudioFiles files;
    const auto path = files.tone("loop.wav", 40.0);
    const FileReadHook slow(readSlowly);
    {
        AudioHost host;
        host.start(path);
        REQUIRE(runUntil([] { return FileReadHook::reads() >= 3; }));
    }
    CHECK(FileReadHook::reads() < 40);
}

TEST_CASE("Two instances measure their own files (F5)") {
    AudioHost first;
    AudioHost second;
    REQUIRE(first.id() == second.id());
    HeldReads held;
    first.start(first.tone("loop.wav", 1.0));
    second.start(second.tone("loop.wav", 2.0));
    REQUIRE(held.waitForRead());
    held.open();
    REQUIRE(first.waitForAudio());
    REQUIRE(second.waitForAudio());
    CHECK(first.audio()->source.duration == 1.0);
    CHECK(second.audio()->source.duration == 2.0);
}

TEST_CASE("The last start of a file wins (F5)") {
    AudioHost host;
    const auto path = host.tone("loop.wav");
    HeldReads held;
    host.start(path);
    REQUIRE(held.waitForRead());
    host.processor->startAudio(host.id(), sourceAt(path, 1.0), false);
    host.processor->startAudio(host.id(), sourceAt(path, 2.0), false);
    held.open();
    REQUIRE(host.waitForAudio());
    CHECK(host.audio()->source.start == 2.0);
    CHECK_THAT(host.audio()->values.length, WithinAbs(1.0, 1e-6));
}

TEST_CASE("A duplicate and a track that comes back during a job get their result (F5)") {
    AudioHost host;
    const auto original = host.id();
    std::uint64_t copy = 0;
    HeldReads held;
    host.start(host.tone("loop.wav"));
    REQUIRE(held.waitForRead());
    host.edit([&](SessionController& c) { copy = c.duplicateTrack(original).value(); });
    host.edit([&](SessionController& c) { c.removeTrack(original); });
    const bool comesBackLater = GENERATE(false, true);
    if (comesBackLater)
        runMessages(0.15); // the job of the removed track stops
    host.edit([&](SessionController& c) { c.undoRemove(); });
    held.open();
    REQUIRE(host.waitForAudio(copy));
    REQUIRE(host.waitForAudio(original));
    CHECK(host.audio(copy)->clip);
    CHECK(host.audio(original)->clip);
    CHECK(host.audio(copy)->source.name == "loop");
}

TEST_CASE("The job of a removed track or file stops (F5)") {
    AudioHost host;
    const auto path = host.tone("loop.wav", 40.0);
    const FileReadHook slow(readSlowly);
    host.start(path);
    REQUIRE(runUntil([] { return FileReadHook::reads() >= 3; }));
    const auto id = host.id();
    host.edit([&](SessionController& c) {
        if (GENERATE(false, true))
            c.removeTrack(id);
        else
            c.removeAudio(id);
    });
    runMessages(0.3);
    const int reads = FileReadHook::reads();
    CHECK(reads < 40);
    runMessages(0.2);
    CHECK(FileReadHook::reads() == reads);
}

TEST_CASE("A session that opens during a job does not get the file (F5)") {
    AudioHost host;
    const auto state = host.state();
    const auto id = host.id();
    HeldReads held;
    host.start(host.tone("old.wav"));
    REQUIRE(held.waitForRead());
    if (GENERATE(false, true))
        host.setState(state);
    else
        host.edit([](SessionController& c) { c.newSession(); });
    REQUIRE(host.id() == id); // the ids start again in each session
    CHECK_FALSE(host.audio());
    if (GENERATE(false, true)) {
        host.start(host.tone("new.wav", 1.0));
        held.open();
        REQUIRE(host.waitForAudio());
        CHECK(host.audio()->source.duration == 1.0);
    } else {
        held.open();
        runMessages(0.2);
        CHECK_FALSE(host.audio());
    }
}

TEST_CASE("A job does no work on the audio thread, and playback continues (F5, H7)") {
    Host host;
    const AudioFiles files;
    const auto path = files.tone("loop.wav", 40.0);
    host.usePlayHead();
    host.prepare(true);
    host.play(48000);
    const auto id = host.session().tracks[0].id;
    juce::AudioBuffer<float> audio(host.processor->getTotalNumOutputChannels(), kBlockSize);
    juce::MidiBuffer midi;
    REQUIRE(LockWatch::works() == AllocationWatch::kWorks); // both are off with a sanitizer
    int calls = 0;
    int locks = 0;
    float peak = 0.0f;
    bool isReady = false;
    for (int section = 0; section < 2000 && !isReady; ++section) {
        if (section % 20 == 0 && section < 200) // new jobs stop the ones before
            host.processor->startAudio(id, sourceAt(path, section / 20.0), section == 0);
        {
            const AllocationWatch allocations;
            const LockWatch watch;
            for (int i = 0; i < 20; ++i) {
                host.processor->processBlock(audio, midi);
                peak = std::max(peak, audio.getMagnitude(0, 0, kBlockSize));
            }
            calls += AllocationWatch::calls();
            locks += LockWatch::locks();
        }
        runMessages(0.002); // the message thread takes the results between the blocks
        host.processor->gate().edit([&](SessionController& c) { isReady = !c.audio(id)->needsMeasure; });
        isReady = isReady && section >= 200;
    }
    CHECK(isReady);
    CHECK(calls == 0);
    CHECK(locks == 0);
    CHECK(peak > 0.05f);
}
