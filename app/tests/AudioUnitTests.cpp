// Loads the built Audio Unit without an installation, and uses it as a host does (requirement H1). This does
// not replace Apple's auval, which needs an installed component.
#include "OldParameters.h"
#include "PrivateHome.h"
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <string>
#include <vector>

namespace {

const octet::test::PrivateHome home(octet::test::kSettingsWithOneKey);

constexpr UInt32 kFrames = 512;
constexpr double kSampleRate = 48000.0;
constexpr UInt32 kOutputs = 17;
constexpr UInt32 kParameters = 320;

constexpr OSType code(const char (&text)[5]) {
    return static_cast<OSType>(text[0]) << 24 | static_cast<OSType>(text[1]) << 16 |
           static_cast<OSType>(text[2]) << 8 | static_cast<OSType>(text[3]);
}

/// Makes the component known in this process only.
AudioComponent registerComponent() {
    const CFStringRef path = CFSTR(OCTET_AU_PATH);
    const CFURLRef url = CFURLCreateWithFileSystemPath(nullptr, path, kCFURLPOSIXPathStyle, true);
    const CFBundleRef bundle = CFBundleCreate(nullptr, url); // stays loaded until the end of the process
    CFRelease(url);
    REQUIRE(bundle != nullptr);
    REQUIRE(CFBundleLoadExecutable(bundle));
    const auto components =
        static_cast<CFArrayRef>(CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("AudioComponents")));
    REQUIRE(components != nullptr);
    const auto entry = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(components, 0));
    const auto name = static_cast<CFStringRef>(CFDictionaryGetValue(entry, CFSTR("factoryFunction")));
    const auto factory =
        reinterpret_cast<AudioComponentFactoryFunction>(CFBundleGetFunctionPointerForName(bundle, name));
    REQUIRE(factory != nullptr);
    const AudioComponentDescription description{kAudioUnitType_MusicDevice, code("Grl1"), code("Grlm"), 0, 0};
    return AudioComponentRegister(&description, CFSTR("Comerge: GrooveLM"), 1, factory);
}

struct Position {
    double beat = 0.0;
    double tempo = 120.0;
    bool playing = true;
};

OSStatus beatAndTempo(void* position, Float64* beat, Float64* tempo) {
    *beat = static_cast<Position*>(position)->beat;
    *tempo = static_cast<Position*>(position)->tempo;
    return noErr;
}

OSStatus transportState(void* position, Boolean* playing, Boolean* changed, Float64* sample, Boolean* cycling,
                        Float64* cycleStart, Float64* cycleEnd) {
    const auto& now = *static_cast<Position*>(position);
    if (playing != nullptr)
        *playing = now.playing;
    if (changed != nullptr)
        *changed = false;
    if (sample != nullptr)
        *sample = now.beat * 60.0 / now.tempo * kSampleRate;
    if (cycling != nullptr)
        *cycling = false;
    if (cycleStart != nullptr && cycleEnd != nullptr)
        *cycleStart = *cycleEnd = 0.0;
    return noErr;
}

/// An Audio Unit that is ready to play.
class LoadedUnit {
public:
    LoadedUnit() {
        static const AudioComponent component = registerComponent();
        REQUIRE(component != nullptr);
        REQUIRE(AudioComponentInstanceNew(component, &unit) == noErr);
        HostCallbackInfo callbacks{};
        callbacks.hostUserData = &position;
        callbacks.beatAndTempoProc = beatAndTempo;
        callbacks.transportStateProc = transportState;
        REQUIRE(AudioUnitSetProperty(unit, kAudioUnitProperty_HostCallbacks, kAudioUnitScope_Global, 0,
                                     &callbacks, sizeof(callbacks)) == noErr);
        const Float64 sampleRate = kSampleRate;
        for (UInt32 bus = 0; bus < kOutputs; ++bus)
            REQUIRE(AudioUnitSetProperty(unit, kAudioUnitProperty_SampleRate, kAudioUnitScope_Output, bus,
                                         &sampleRate, sizeof(sampleRate)) == noErr);
        const UInt32 maximum = kFrames;
        REQUIRE(AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global,
                                     0, &maximum, sizeof(maximum)) == noErr);
        REQUIRE(AudioUnitInitialize(unit) == noErr);
        time_.mFlags = kAudioTimeStampSampleTimeValid;
    }
    ~LoadedUnit() {
        CHECK(AudioUnitUninitialize(unit) == noErr);
        CHECK(AudioComponentInstanceDispose(unit) == noErr);
    }
    LoadedUnit(const LoadedUnit&) = delete;
    LoadedUnit& operator=(const LoadedUnit&) = delete;

    /// Plays the next blocks and returns the left channel of each output.
    std::array<std::vector<float>, kOutputs> play(int blocks) {
        std::array<std::vector<float>, kOutputs> result;
        std::vector<float> left(kFrames), right(kFrames);
        for (int block = 0; block < blocks; ++block) {
            for (UInt32 bus = 0; bus < kOutputs; ++bus) {
                std::array<std::byte, sizeof(AudioBufferList) + sizeof(AudioBuffer)> memory{};
                auto* list = reinterpret_cast<AudioBufferList*>(memory.data());
                list->mNumberBuffers = 2;
                list->mBuffers[0] = {1, kFrames * 4, left.data()};
                list->mBuffers[1] = {1, kFrames * 4, right.data()};
                AudioUnitRenderActionFlags flags = 0;
                REQUIRE(AudioUnitRender(unit, &flags, &time_, bus, kFrames, list) == noErr);
                const auto* samples = static_cast<const float*>(list->mBuffers[0].mData);
                result[bus].insert(result[bus].end(), samples, samples + kFrames);
            }
            time_.mSampleTime += kFrames;
            if (position.playing)
                position.beat += kFrames / kSampleRate * position.tempo / 60.0;
        }
        return result;
    }

    Position position;
    AudioUnit unit = nullptr;

private:
    AudioTimeStamp time_{};
};

float peakOf(const std::vector<float>& samples) {
    float peak = 0.0f;
    for (const float sample : samples)
        peak = std::max(peak, std::abs(sample));
    return peak;
}

/// Takes the text and releases it, as a host does for the name of a parameter.
std::string toText(CFStringRef text) {
    std::array<char, 100> buffer{};
    CFStringGetCString(text, buffer.data(), buffer.size(), kCFStringEncodingUTF8);
    CFRelease(text);
    return buffer.data();
}

} // namespace

TEST_CASE("The Audio Unit has 17 stereo outputs and 320 parameters, and plays") {
    LoadedUnit loaded;
    const AudioUnit unit = loaded.unit;
    UInt32 outputs = 0;
    UInt32 size = sizeof(outputs);
    REQUIRE(AudioUnitGetProperty(unit, kAudioUnitProperty_ElementCount, kAudioUnitScope_Output, 0, &outputs,
                                 &size) == noErr);
    CHECK(outputs == kOutputs);
    REQUIRE(AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size,
                                     nullptr) == noErr);
    CHECK(size / sizeof(AudioUnitParameterID) == kParameters);

    const auto audio = loaded.play(400);
    for (UInt32 bus = 0; bus <= 4; ++bus) {
        INFO("output " << bus);
        CHECK(peakOf(audio[bus]) > 0.05f);
        CHECK(peakOf(audio[bus]) <= 1.0f);
    }
    CHECK(peakOf(audio[16]) == 0.0f);

    CFPropertyListRef state = nullptr;
    size = sizeof(state);
    REQUIRE(AudioUnitGetProperty(unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &state,
                                 &size) == noErr);
    CHECK(AudioUnitSetProperty(unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &state,
                               sizeof(state)) == noErr);
    CFRelease(state);
}

TEST_CASE("The old parameters of the Audio Unit keep their ids and their places") { // K5
    LoadedUnit loaded;
    std::vector<AudioUnitParameterID> list(kParameters);
    UInt32 size = kParameters * sizeof(AudioUnitParameterID);
    REQUIRE(AudioUnitGetProperty(loaded.unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0,
                                 list.data(), &size) == noErr);
    REQUIRE(size == kParameters * sizeof(AudioUnitParameterID));
    for (std::size_t i = 0; i < octet::test::kOldParameters.size(); ++i) {
        const auto& old = octet::test::kOldParameters[i];
        INFO(old.id);
        CHECK(list[static_cast<std::size_t>(old.audioUnitPlace)] == old.number);
        AudioUnitParameterInfo info{};
        size = sizeof(info);
        REQUIRE(AudioUnitGetProperty(loaded.unit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global,
                                     old.number, &info, &size) == noErr);
        const std::size_t slot = i / octet::test::kOldParametersPerTrack;
        CHECK(info.clumpID == slot + 1);
        if (!octet::test::hasLabelOfExample(i))
            CHECK(toText(info.cfNameString) == old.name);
    }
}

TEST_CASE("AudioUnitReset stops the sound, and the next pass is the same") { // H3
    LoadedUnit loaded;
    const auto first = loaded.play(250);
    REQUIRE(peakOf(first[0]) > 0.05f);
    REQUIRE(AudioUnitReset(loaded.unit, kAudioUnitScope_Global, 0) == noErr);
    loaded.position.beat = 0.0;
    const bool isEqual = first == loaded.play(250); // CHECK(a == b) prints all samples if it fails
    CHECK(isEqual);

    REQUIRE(AudioUnitReset(loaded.unit, kAudioUnitScope_Global, 0) == noErr);
    loaded.position.playing = false;
    CHECK(peakOf(loaded.play(100)[0]) == 0.0f);
}
