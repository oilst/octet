// Audio files for the tests of the prompt with a file (F5). All signals come from code.
#pragma once
#include "TemporaryFolder.h"
#include <cmath>
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>
#include <numbers>
#include <string>

namespace octet::test {

inline float sine(double frequency, double seconds) {
    return static_cast<float>(std::sin(2.0 * std::numbers::pi * frequency * seconds));
}

/// 440 Hz in the first channel and 660 Hz in the others, with a different level for each channel: 0.8, 0.4,
/// 0.2 and so on.
inline float toneSample(int channel, double seconds) {
    return 0.8f * std::pow(0.5f, static_cast<float>(channel)) * sine(channel == 0 ? 440.0 : 660.0, seconds);
}

inline juce::AudioBuffer<float> makeTone(double seconds, double sampleRate, int numChannels = 2) {
    juce::AudioBuffer<float> audio(numChannels, juce::roundToInt(seconds * sampleRate));
    for (int channel = 0; channel < numChannels; ++channel)
        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample(channel, i, toneSample(channel, i / sampleRate));
    return audio;
}

/// The bits of a WAV file: 16, 24, or 32 for float samples.
inline void writeAudio(juce::AudioFormat& format, const juce::File& file,
                       const juce::AudioBuffer<float>& audio, double sampleRate, int bits = 16) {
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    REQUIRE(stream != nullptr);
    const auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions()
                                                           .withSampleRate(sampleRate)
                                                           .withNumChannels(audio.getNumChannels())
                                                           .withBitsPerSample(bits));
    REQUIRE(writer != nullptr);
    REQUIRE(writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()));
}

struct AudioFiles : TemporaryFolder {
    juce::File file(const juce::String& name) const { return folder.getChildFile(name); }
    std::string path(const juce::String& name) const { return file(name).getFullPathName().toStdString(); }

    std::string wav(const juce::String& name, const juce::AudioBuffer<float>& audio,
                    double sampleRate = 44100.0, int bits = 16) const {
        juce::WavAudioFormat format;
        writeAudio(format, file(name), audio, sampleRate, bits);
        return path(name);
    }
    std::string tone(const juce::String& name, double seconds = 3.0) const {
        return wav(name, makeTone(seconds, 44100.0));
    }
};

} // namespace octet::test
