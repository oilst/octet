// Loads the built VST3 bundle in a JUCE host, as a DAW does (requirements H1 to H4, H6 to H8).
#include "AllocationWatch.h"
#include "OldParameters.h"
#include "PrivateHome.h"
#include "octet/core/SessionController.h"
#include "octet/csound/CsoundBackend.h"
#include <CoreFoundation/CoreFoundation.h>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <functional>
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include <optional>
#include <vector>

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kMaxBlockSize = 512;
constexpr int kBuses = 17;
constexpr int kParameters = 320;

/// Runs the timers and the messages of the plugin.
void runMessages(double seconds) {
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false);
}

struct PlayHead final : juce::AudioPlayHead {
    bool playing = true;
    double beat = 0.0;
    double tempo = 124.0;
    std::optional<LoopPoints> loop;

    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo position;
        position.setIsPlaying(playing);
        position.setBpm(tempo);
        position.setPpqPosition(beat);
        position.setTimeInSamples(static_cast<juce::int64>(beat * 60.0 / tempo * kSampleRate));
        position.setIsLooping(loop.has_value());
        if (loop)
            position.setLoopPoints(*loop);
        return position;
    }
};

std::unique_ptr<juce::AudioPluginInstance> loadPlugin() {
    juce::VST3PluginFormatHeadless format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile(types, OCTET_VST3_PATH);
    REQUIRE(types.size() == 1);
    CHECK(types[0]->name == "GrooveLM");
    CHECK(types[0]->isInstrument);
    juce::String error;
    auto plugin = format.createInstanceFromDescription(*types[0], kSampleRate, kMaxBlockSize, error);
    INFO(error);
    REQUIRE(plugin != nullptr);
    return plugin;
}

/// A plugin that is ready to play offline with all outputs.
struct LoadedPlugin {
    LoadedPlugin() : instance(loadPlugin()) {
        REQUIRE(instance->enableAllBuses());
        instance->setNonRealtime(true);
        instance->setPlayHead(&head);
        instance->prepareToPlay(kSampleRate, kMaxBlockSize);
    }
    ~LoadedPlugin() {
        instance->releaseResources();
        instance->setPlayHead(nullptr);
    }

    /// All channels, one after the other.
    juce::AudioBuffer<float> render(int numSamples, std::vector<int> blockSizes) {
        const int channels = instance->getTotalNumOutputChannels();
        juce::AudioBuffer<float> audio(channels, numSamples);
        juce::MidiBuffer midi;
        const double start = head.beat;
        std::size_t next = 0;
        for (int done = 0; done < numSamples;) {
            const int count = juce::jmin(blockSizes[next++ % blockSizes.size()], numSamples - done);
            juce::AudioBuffer<float> block(audio.getArrayOfWritePointers(), channels, done, count);
            head.beat = start + done * head.tempo / 60.0 / kSampleRate;
            instance->processBlock(block, midi);
            done += count;
        }
        head.beat = start + numSamples * head.tempo / 60.0 / kSampleRate;
        return audio;
    }

    juce::MemoryBlock state() {
        juce::MemoryBlock data;
        instance->getStateInformation(data);
        return data;
    }

    PlayHead head;
    std::unique_ptr<juce::AudioPluginInstance> instance;
};

bool isEqual(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
        if (!std::equal(a.getReadPointer(channel), a.getReadPointer(channel) + a.getNumSamples(),
                        b.getReadPointer(channel)))
            return false;
    return true;
}

/// The engine without the plugin and its wrapper. It plays the same example session.
class ReferenceEngine {
public:
    ReferenceEngine() {
        registry_.add(octet::makeCsoundBackend());
        controller_ = std::make_unique<octet::SessionController>(registry_, engine_);
        controller_->loadExampleSession();
        engine_.prepare(kSampleRate, kMaxBlockSize);
        controller_->prepare({kSampleRate, kMaxBlockSize});
    }

    /// Adds the main output of one block.
    void play(const octet::Transport& transport, juce::AudioBuffer<float>& audio, int offset, int count) {
        octet::OutputBuffers outputs;
        outputs.main = {audio.getWritePointer(0, offset), audio.getWritePointer(1, offset)};
        engine_.process(transport, outputs, count);
    }

private:
    octet::BackendRegistry registry_;
    octet::Engine engine_;
    std::unique_ptr<octet::SessionController> controller_;
};

/// What the host does, block by block. Each step starts at its beat, or continues if there is no beat.
struct HostStep {
    int blocks = 1;
    std::optional<double> beat = {};
    std::optional<double> tempo = {};
    bool playing = true;
};
struct HostScript {
    std::vector<HostStep> steps;
    std::optional<juce::AudioPlayHead::LoopPoints> loop;
};
using PlayBlock =
    std::function<void(const octet::Transport&, juce::AudioBuffer<float>&, int offset, int count)>;

/// Calls `play` for each block with the position that a host gives. After the end of the loop, the host goes
/// back to its start.
juce::AudioBuffer<float> run(const HostScript& script, const PlayBlock& play) {
    constexpr int kBlock = 500; // the loop ends are then inside a block
    int blocks = 0;
    for (const auto& step : script.steps)
        blocks += step.blocks;
    juce::AudioBuffer<float> audio(2, blocks * kBlock);
    audio.clear();
    octet::Transport transport;
    transport.tempo = 124.0;
    if (script.loop) {
        transport.looping = true;
        transport.loopStartBeat = script.loop->ppqStart;
        transport.loopEndBeat = script.loop->ppqEnd;
    }
    int done = 0;
    for (const auto& step : script.steps) {
        transport.playing = step.playing;
        transport.beat = step.beat.value_or(transport.beat);
        transport.tempo = step.tempo.value_or(transport.tempo);
        for (int i = 0; i < step.blocks; ++i, done += kBlock) {
            play(transport, audio, done, kBlock);
            if (!transport.playing)
                continue;
            transport.beat += kBlock * transport.tempo / 60.0 / kSampleRate;
            if (transport.looping && transport.beat >= transport.loopEndBeat)
                transport.beat -= transport.loopEndBeat - transport.loopStartBeat;
        }
    }
    return audio;
}

juce::AudioBuffer<float> runReference(const HostScript& script) {
    ReferenceEngine reference;
    return run(script, [&](const auto& transport, auto& audio, int offset, int count) {
        reference.play(transport, audio, offset, count);
    });
}

juce::AudioBuffer<float> runPlugin(const HostScript& script) {
    LoadedPlugin plugin;
    plugin.head.loop = script.loop;
    juce::AudioBuffer<float> block(plugin.instance->getTotalNumOutputChannels(), kMaxBlockSize);
    juce::MidiBuffer midi;
    return run(script, [&](const auto& transport, auto& audio, int offset, int count) {
        plugin.head.playing = transport.playing;
        plugin.head.beat = transport.beat;
        plugin.head.tempo = transport.tempo;
        juce::AudioBuffer<float> part(block.getArrayOfWritePointers(), block.getNumChannels(), 0, count);
        plugin.instance->processBlock(part, midi);
        for (int channel = 0; channel < 2; ++channel)
            audio.copyFrom(channel, offset, part, channel, 0, count);
    });
}

juce::AudioProcessorParameter* findParameter(juce::AudioPluginInstance& plugin, const juce::String& name) {
    for (auto* parameter : plugin.getParameters())
        if (parameter->getName(100) == name)
            return parameter;
    return nullptr;
}

} // namespace

TEST_CASE("The plugin has 17 stereo outputs and 320 parameters") {
    LoadedPlugin plugin;
    auto& instance = *plugin.instance;
    CHECK(instance.getBusCount(true) == 0);
    REQUIRE(instance.getBusCount(false) == kBuses);
    for (int bus = 0; bus < kBuses; ++bus)
        CHECK(instance.getChannelCountOfBus(false, bus) == 2);
    CHECK(instance.getBus(false, 0)->getName() == "Main");
    CHECK(instance.getBus(false, 16)->getName() == "Track 16");

    // JUCE adds the parameter "Bypass" to each VST3 plugin.
    CHECK(instance.getParameters().size() == kParameters + 1);
    CHECK(findParameter(instance, "Bypass") != nullptr);
    CHECK(instance.getParameters()[0]->getName(100) == "T1 Volume");
    for (int i = 0; i < kParameters; ++i)
        CHECK(instance.getParameters()[i]->isAutomatable());
    CHECK(instance.getLatencySamples() == 32);
}

TEST_CASE("The old parameters of the VST3 keep their ids, their places and their groups") { // K5
    LoadedPlugin plugin;
    for (std::size_t i = 0; i < octet::test::kOldParameters.size(); ++i) {
        const auto& old = octet::test::kOldParameters[i];
        INFO(old.id);
        auto* parameter = plugin.instance->getHostedParameter(static_cast<int>(i));
        REQUIRE(parameter != nullptr);
        CHECK(parameter->getParameterID() == juce::String(static_cast<juce::int64>(old.number)));
        const auto groups = plugin.instance->getParameterTree().getGroupsForParameter(parameter);
        REQUIRE(groups.size() == 1);
        const auto slot = static_cast<int>(i / octet::test::kOldParametersPerTrack);
        CHECK(groups[0]->getName() == "Track " + juce::String(slot + 1));
        if (!octet::test::hasLabelOfExample(i))
            CHECK(parameter->getName(100) == old.name);
    }
}

TEST_CASE("The plugin plays with each block size and gives the same samples") {
    LoadedPlugin first;
    LoadedPlugin second;
    const auto expected = first.render(4 * 48000, {512});
    CHECK(expected.getMagnitude(0, 0, expected.getNumSamples()) > 0.1f);
    for (int track = 1; track <= 4; ++track)
        CHECK(expected.getMagnitude(2 * track, 0, expected.getNumSamples()) > 0.05f);
    for (int channel = 0; channel < expected.getNumChannels(); ++channel)
        CHECK(expected.getMagnitude(channel, 0, expected.getNumSamples()) <= 1.0f);
    CHECK(isEqual(expected, second.render(4 * 48000, {64, 1, 333, 512, 17, 480})));
}

TEST_CASE("The plugin is silent while the host does not play") {
    LoadedPlugin plugin;
    plugin.head.playing = false;
    CHECK(plugin.render(24000, {256}).getMagnitude(0, 24000) == 0.0f);
}

TEST_CASE("The plugin follows the loop, the position and the tempo of the host") { // H1, H2
    HostScript script;
    HostScript without; // the same, but without the event of the test: the sound must then be different
    SECTION("a loop that ends inside a block") {
        script.steps = {{300, 4.0}};
        script.loop = juce::AudioPlayHead::LoopPoints{4.0, 6.5};
        without.steps = script.steps;
    }
    SECTION("a jump") {
        script.steps = {{100, 0.0}, {150, 9.25}};
        without.steps = {{250, 0.0}};
    }
    SECTION("a tempo change") {
        script.steps = {{100, 0.0}, {50, {}, 90.0}, {100, {}, 150.5}};
        without.steps = {{250, 0.0}};
    }
    SECTION("a start at bar 3") {
        script.steps = {{250, 8.0}};
        without.steps = {{250, 0.0}};
    }
    SECTION("a stop and a new start at a different position") {
        script.steps = {{100, 0.0}, {50, {}, {}, false}, {150, 6.0}};
        without.steps = {{300, 0.0}};
    }
    const auto expected = runReference(script);
    CHECK(expected.getMagnitude(0, 0, expected.getNumSamples()) > 0.1f);
    CHECK_FALSE(isEqual(expected, runReference(without)));
    CHECK(isEqual(expected, runPlugin(script)));
}

TEST_CASE("The host can repeat a pass after a reset") { // H3
    LoadedPlugin plugin;
    const auto first = plugin.render(96000, {512});
    CHECK(first.getMagnitude(0, 0, 96000) > 0.1f);
    plugin.instance->reset();
    plugin.head.beat = 0.0;
    CHECK(isEqual(first, plugin.render(96000, {512})));
}

TEST_CASE("The state of the plugin has the session, the parameters and the sound") { // H6
    LoadedPlugin source;
    runMessages(0.2); // the tempo of the host goes to the session
    auto* volume = findParameter(*source.instance, "T1 Volume");
    auto* knob = findParameter(*source.instance, "T2 Cutoff");
    REQUIRE(volume != nullptr);
    REQUIRE(knob != nullptr);
    volume->setValue(0.25f);
    knob->setValue(0.75f);
    source.render(kMaxBlockSize, {kMaxBlockSize}); // sends the values to the plugin
    runMessages(0.2);
    const auto state = source.state();
    CHECK(state.getSize() > 1000);

    LoadedPlugin target;
    runMessages(0.2);
    target.instance->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(target.state() == state);
    runMessages(0.2);
    CHECK(std::abs(findParameter(*target.instance, "T1 Volume")->getValue() - 0.25f) < 1e-5f);
    CHECK(std::abs(findParameter(*target.instance, "T2 Cutoff")->getValue() - 0.75f) < 1e-5f);

    for (auto* plugin : {&source, &target}) {
        plugin->instance->releaseResources(); // the host class ignores prepareToPlay if nothing changed
        plugin->instance->prepareToPlay(kSampleRate, kMaxBlockSize);
        plugin->head.beat = 0.0;
    }
    const auto expected = source.render(2 * 48000, {512});
    CHECK(expected.getMagnitude(0, 0, 2 * 48000) > 0.1f);
    CHECK(isEqual(expected, target.render(2 * 48000, {512})));
}

TEST_CASE("Two plugins in one host play different sessions") { // H8
    LoadedPlugin alone;
    const auto expected = alone.render(48000, {512});
    LoadedPlugin first;
    LoadedPlugin second;
    auto* mute = findParameter(*second.instance, "T1 Mute");
    REQUIRE(mute != nullptr);
    mute->setValue(1.0f);
    second.render(kMaxBlockSize, {kMaxBlockSize});
    runMessages(0.2);
    second.instance->releaseResources();
    second.instance->prepareToPlay(kSampleRate, kMaxBlockSize);
    second.head.beat = 0.0;

    juce::AudioBuffer<float> changed(expected.getNumChannels(), 48000);
    juce::AudioBuffer<float> unchanged(expected.getNumChannels(), 48000);
    for (int done = 0; done < 48000; done += 480) { // the two plugins play in turns
        const auto a = first.render(480, {480});
        const auto b = second.render(480, {480});
        for (int channel = 0; channel < expected.getNumChannels(); ++channel) {
            unchanged.copyFrom(channel, done, a, channel, 0, 480);
            changed.copyFrom(channel, done, b, channel, 0, 480);
        }
    }
    CHECK(isEqual(expected, unchanged));
    CHECK(changed.getMagnitude(2, 0, 48000) == 0.0f); // the muted track
    CHECK(changed.getMagnitude(4, 0, 48000) > 0.05f);
}

TEST_CASE("The complete plugin does not allocate while it plays") { // H7, with the VST3 wrapper of JUCE
    using octet::test::AllocationWatch;
    LoadedPlugin plugin;
    const bool allOutputs = GENERATE(true, false);
    if (!allOutputs) {
        plugin.instance->releaseResources();
        REQUIRE(plugin.instance->disableNonMainBuses());
        plugin.instance->prepareToPlay(kSampleRate, kMaxBlockSize);
    }
    plugin.instance->setNonRealtime(false);
    juce::AudioBuffer<float> audio(plugin.instance->getTotalNumOutputChannels(), kMaxBlockSize);
    juce::MidiBuffer midi;
    plugin.instance->processBlock(audio, midi);
    {
        const AllocationWatch watch;
        for (int i = 0; i < 1000; ++i) {
            plugin.head.beat += kMaxBlockSize * plugin.head.tempo / 60.0 / kSampleRate;
            plugin.instance->processBlock(audio, midi);
        }
    }
    CHECK(audio.getNumChannels() == (allOutputs ? 34 : 2));
    CHECK(AllocationWatch::allocations() == 0);
    CHECK(AllocationWatch::frees() == 0);
}

TEST_CASE("The plugin gives a state that is not a GrooveLM session back to the host") { // H6
    LoadedPlugin plugin;
    // The host class of JUCE puts the state of the plugin into an XML element.
    const auto original = plugin.state();
    const auto xml =
        juce::AudioProcessor::getXmlFromBinary(original.getData(), static_cast<int>(original.getSize()));
    REQUIRE(xml != nullptr);
    auto* component = xml->getChildByName("IComponent");
    REQUIRE(component != nullptr);
    const juce::String text = "a session from the future";
    component->deleteAllTextElements();
    component->addTextElement(
        juce::MemoryBlock(text.toRawUTF8(), text.getNumBytesAsUTF8()).toBase64Encoding());
    juce::MemoryBlock changed;
    juce::AudioProcessor::copyXmlToBinary(*xml, changed);

    plugin.instance->setStateInformation(changed.getData(), static_cast<int>(changed.getSize()));
    const auto saved = plugin.state();
    const auto savedXml =
        juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(savedXml != nullptr);
    juce::MemoryBlock data;
    REQUIRE(data.fromBase64Encoding(savedXml->getChildByName("IComponent")->getAllSubText()));
    CHECK(data.toString().startsWith(text)); // the VST3 wrapper adds its own data at the end
}

int main(int argc, char** argv) {
    const octet::test::PrivateHome home(octet::test::kSettingsWithOneKey);
    const juce::ScopedJuceInitialiser_GUI juceIsRunning;
    return Catch::Session().run(argc, argv);
}
