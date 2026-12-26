// Helpers for the tests of the processor and the editor. The tests are the host: they call the processor
// directly, run its timers, and send mouse events to the components. No window and no audio device opens.
#pragma once
#include "FakeConnection.h"
#include "RunMessages.h"
#include "TemporaryFolder.h"
#include "octet/core/SessionCodec.h"
#include "plugin/PluginProcessor.h"
#include <CoreFoundation/CoreFoundation.h>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace octet::test {

inline constexpr double kSampleRate = 48000.0;
inline constexpr int kBlockSize = 256;
inline constexpr int kNewKnobs = 12; // of each slot: their parameters come after all old parameters (K5)

/// Runs the timers until the condition is true. False after 20 seconds.
template <typename Condition> bool runUntil(Condition condition) {
    const double end = CFAbsoluteTimeGetCurrent() + 20.0;
    while (!condition()) {
        if (CFAbsoluteTimeGetCurrent() > end)
            return false;
        runMessages(0.005);
    }
    return true;
}

struct PlayHead final : juce::AudioPlayHead {
    PositionInfo position;

    PlayHead() {
        position.setIsPlaying(true);
        position.setPpqPosition(0.0);
        position.setBpm(124.0);
    }
    juce::Optional<PositionInfo> getPosition() const override { return position; }
};

/// What a host hears from the plugin.
struct HostLog final : juce::AudioProcessorListener {
    std::vector<int> values;           // the index of each parameter that changed
    std::vector<std::string> gestures; // for example "begin 4"
    int projectChanges = 0;

    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float) override {
        values.push_back(index);
    }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        if (details.nonParameterStateChanged)
            ++projectChanges;
    }
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override {
        gestures.push_back("begin " + std::to_string(index));
    }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override {
        gestures.push_back("end " + std::to_string(index));
    }
    void clear() { *this = HostLog(); }
};

inline std::unique_ptr<PluginProcessor> makeProcessor(juce::AudioProcessor::WrapperType type,
                                                      std::shared_ptr<ModelConnection> connection,
                                                      const juce::File& presetFolder) {
    juce::AudioProcessor::setTypeOfNextNewPlugin(type);
    auto processor = std::make_unique<PluginProcessor>(std::move(connection), presetFolder);
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    return processor;
}

/// The processor as a host uses it.
class Host {
public:
    /// Without a connection, the host makes one with a fake agent tool. Without a folder for the presets, it
    /// has its own one.
    explicit Host(juce::AudioProcessor::WrapperType type = juce::AudioProcessor::wrapperType_VST3,
                  std::shared_ptr<ModelConnection> connection = nullptr, const juce::File& presets = {})
        : ownConnection_(connection == nullptr ? std::make_unique<FakeConnection>() : nullptr),
          presetFolder(presets == juce::File() ? files_.folder.getChildFile("Presets") : presets),
          processor(makeProcessor(type, connection != nullptr ? connection : ownConnection_->connection,
                                  presetFolder)) {
        processor->addListener(&log);
    }
    ~Host() {
        closeEditor();
        processor->setPlayHead(nullptr);
        processor->removeListener(&log);
    }
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    /// Without this call the host gives no position.
    void usePlayHead() { processor->setPlayHead(&head); }
    void prepare(bool withAllOutputs = false) {
        if (withAllOutputs)
            REQUIRE(processor->enableAllBuses());
        processor->setRateAndBufferSizeDetails(kSampleRate, kBlockSize);
        processor->prepareToPlay(kSampleRate, kBlockSize);
    }

    /// Plays the next samples and moves the play head.
    juce::AudioBuffer<float> play(int numSamples, int blockSize = kBlockSize) {
        juce::AudioBuffer<float> audio(processor->getTotalNumOutputChannels(), numSamples);
        juce::MidiBuffer midi;
        for (int done = 0; done < numSamples;) {
            const int count = juce::jmin(blockSize, numSamples - done);
            juce::AudioBuffer<float> block(audio.getArrayOfWritePointers(), audio.getNumChannels(), done,
                                           count);
            processor->processBlock(block, midi);
            const double beats = count * head.position.getBpm().orFallback(120.0) / 60.0 / kSampleRate;
            if (head.position.getIsPlaying())
                head.position.setPpqPosition(head.position.getPpqPosition().orFallback(0.0) + beats);
            done += count;
        }
        return audio;
    }
    void playOneBlock() { play(kBlockSize); }

    Session session() const { return *loadSession(processor->saveSessionText()).session; }
    double tempo() const { return session().tempo; }

    void setState(const std::string& state) {
        processor->setStateInformation(state.data(), static_cast<int>(state.size()));
    }
    std::string state() const {
        juce::MemoryBlock data;
        processor->getStateInformation(data);
        return {static_cast<const char*>(data.getData()), data.getSize()};
    }
    juce::AudioProcessorParameter& parameter(int slot, PluginProcessor::Param kind) const {
        const int first = static_cast<int>(PluginProcessor::Param::knob5); // in the old group of the slot
        const int place = static_cast<int>(kind);
        const int index =
            place < first ? first * slot + place : first * kMaxTracks + kNewKnobs * slot + place - first;
        return *processor->getParameters()[index];
    }

    /// Runs the timers until the worker has no work.
    void waitUntilIdle() const {
        REQUIRE(runUntil([&] {
            bool busy = true;
            processor->gate().tryRead([&](const SessionController& c) { busy = c.isBusy(); });
            return !busy;
        }));
        runMessages(0.1); // the timers take the results
    }

    juce::AudioProcessorEditor& openEditor() {
        editor_.reset(processor->createEditorAndMakeActive());
        REQUIRE(editor_ != nullptr);
        return *editor_;
    }
    void closeEditor() {
        if (editor_ != nullptr)
            processor->editorBeingDeleted(editor_.get());
        editor_ = nullptr;
    }

private:
    std::unique_ptr<FakeConnection> ownConnection_; // before the processor, which uses it
    const TemporaryFolder files_;

public:
    const juce::File presetFolder; // it does not exist at the start
    PlayHead head;
    HostLog log;
    std::unique_ptr<PluginProcessor> processor;

private:
    std::unique_ptr<juce::AudioProcessorEditor> editor_;
};

inline bool isEqual(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
        if (!std::equal(a.getReadPointer(channel), a.getReadPointer(channel) + a.getNumSamples(),
                        b.getReadPointer(channel)))
            return false;
    return true;
}

/// All components of the type C in the tree, parents first.
template <typename C> std::vector<C*> findAll(juce::Component& root) {
    std::vector<C*> found;
    if (auto* match = dynamic_cast<C*>(&root))
        found.push_back(match);
    for (auto* child : root.getChildren())
        for (auto* match : findAll<C>(*child))
            found.push_back(match);
    return found;
}

/// A mouse event at `position`. The button went down at `start`.
inline juce::MouseEvent mouseAt(juce::Component& component, juce::Point<float> position,
                                juce::Point<float> start, int moreModifiers = 0) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            position,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | moreModifiers),
            0.5f,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            &component,
            &component,
            now,
            start,
            now,
            1,
            position != start};
}

} // namespace octet::test
