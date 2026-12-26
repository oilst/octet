#include "plugin/PluginProcessor.h"
#include "octet/core/SessionCodec.h"
#include "octet/csound/CsoundBackend.h"
#include "plugin/HostPosition.h"
#include "ui/PluginEditor.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace octet {
namespace {

constexpr int kUpdatesPerSecond = 30;
constexpr double kEffectTailSeconds = 10.0; // the backend does not report the length of its tails

BackendRegistry makeRegistry() {
    BackendRegistry registry;
    registry.add(makeCsoundBackend());
    return registry;
}

/// The transport for a later part of a block that is longer than announced.
Transport movedOn(Transport transport, int samples, double sampleRate) noexcept {
    if (!transport.playing)
        return transport;
    const bool startsBeforeLoopEnd = transport.beat < transport.loopEndBeat;
    transport.beat += samples * transport.tempo / (60.0 * sampleRate);
    const double length = transport.loopEndBeat - transport.loopStartBeat;
    if (transport.looping && startsBeforeLoopEnd && transport.beat >= transport.loopEndBeat)
        transport.beat =
            transport.loopStartBeat + std::fmod(transport.beat - transport.loopStartBeat, length);
    return transport;
}

StereoBuffer movedOn(StereoBuffer buffer, int samples) noexcept {
    if (buffer.left != nullptr)
        return {buffer.left + samples, buffer.right + samples};
    return buffer;
}

} // namespace

PluginProcessor::BusesProperties PluginProcessor::makeBuses() {
    const auto stereo = juce::AudioChannelSet::stereo();
    auto buses = BusesProperties().withOutput("Main", stereo, true);
    for (int slot = 1; slot <= kMaxTracks; ++slot)
        buses = buses.withOutput("Track " + juce::String(slot), stereo, false);
    return buses;
}

PluginProcessor::PluginProcessor(std::shared_ptr<ModelConnection> connection, juce::File presetFolder)
    : AudioProcessor(makeBuses()), registry_(makeRegistry()), parameters_(*this),
      gate_(registry_, engine_, parameters_), connection_(std::move(connection)),
      presets_(std::move(presetFolder)), usesInternalTransport_(wrapperType == wrapperType_Standalone) {
    gate_.edit([this](SessionController& controller) {
        controller.setPlugin(wrapperType != wrapperType_Standalone);
        controller.loadExampleSession();
    });
    startTimerHz(kUpdatesPerSecond);
}

PluginProcessor::~PluginProcessor() {
    stopTimer();
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layout) const {
    const auto stereo = juce::AudioChannelSet::stereo();
    return layout.inputBuses.isEmpty() && layout.getMainOutputChannelSet() == stereo &&
           std::all_of(layout.outputBuses.begin(), layout.outputBuses.end(),
                       [&](const auto& bus) { return bus.isDisabled() || bus == stereo; });
}

double PluginProcessor::getTailLengthSeconds() const {
    return kEffectTailSeconds;
}

void PluginProcessor::setOutputTap(OutputTap* tap) {
    const juce::ScopedLock lock(getCallbackLock());
    outputTap_ = tap;
}

void PluginProcessor::interruptTap() noexcept {
    if (outputTap_ != nullptr)
        outputTap_->audioInterrupted();
}

void PluginProcessor::prepareToPlay(double sampleRate, int maximumBlockSize) {
    interruptTap();
    const PlaybackSettings settings{sampleRate, std::max(1, maximumBlockSize)};
    int latency = 0;
    gate_.edit([&](SessionController& controller) {
        engine_.prepare(settings.sampleRate, settings.maxBlockSize);
        controller.prepare(settings);
        latency = engine_.latencySamples();
    });
    maximumBlockSize_.store(settings.maxBlockSize);
    setLatencySamples(latency); // it calls the host, so not in the gate
}

OutputBuffers PluginProcessor::mapOutputs(juce::AudioBuffer<float>& buffer) const noexcept {
    OutputBuffers outputs;
    int channel = 0;
    const int buses = std::min(getBusCount(false), kMaxTracks + 1);
    for (int bus = 0; bus < buses; ++bus) {
        if (getChannelCountOfBus(false, bus) != 2 || channel + 2 > buffer.getNumChannels())
            continue;
        auto& target = bus == 0 ? outputs.main : outputs.slots[static_cast<std::size_t>(bus - 1)];
        target = {buffer.getWritePointer(channel), buffer.getWritePointer(channel + 1)};
        channel += 2;
    }
    return outputs;
}

Transport PluginProcessor::readTransport(int numSamples) noexcept {
    if (wrapperType != wrapperType_Standalone) {
        const double replacement = hostTempo().value_or(transport_.tempo());
        if (const auto host = readHostPosition(getPlayHead(), getSampleRate(), replacement)) {
            if (host->hasTempo)
                hostTempo_.store(host->transport.tempo, std::memory_order_relaxed);
            usesInternalTransport_.store(false, std::memory_order_relaxed);
            return host->transport;
        }
        usesInternalTransport_.store(true, std::memory_order_relaxed);
    }
    return transport_.advance(getSampleRate(), numSamples);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const juce::ScopedNoDenormals noDenormals;
    midi.clear();
    buffer.clear();
    const int maximum = maximumBlockSize_.load(std::memory_order_relaxed);
    if (maximum <= 0)
        return;
    blockCount_.fetch_add(1, std::memory_order_relaxed);

    const int total = buffer.getNumSamples();
    const auto start = readTransport(total);
    const auto outputs = mapOutputs(buffer);
    parameters_.pushTo(engine_);
    engine_.setOverloadProtection(!isNonRealtime()); // slow is correct in an offline render

    // Some hosts send more samples than they announced.
    int done = 0;
    do {
        const int count = std::min(maximum, total - done);
        OutputBuffers part;
        part.main = movedOn(outputs.main, done);
        for (std::size_t i = 0; i < part.slots.size(); ++i)
            part.slots[i] = movedOn(outputs.slots[i], done);
        engine_.process(done == 0 ? start : movedOn(start, done, getSampleRate()), part, count);
        done += count;
    } while (done < total);
    if (outputTap_ != nullptr && outputs.main.left != nullptr)
        outputTap_->takeOutput(start, outputs.main, total);
}

std::string PluginProcessor::saveSessionText() {
    std::string text;
    gate_.edit([&](SessionController& controller) { text = saveSession(controller.session()); });
    return text;
}

bool PluginProcessor::openSession(std::string_view text, std::string& error) {
    auto result = loadSession(text);
    if (!result.session) {
        error = std::move(result.error);
        return false;
    }
    gate_.edit([&](SessionController& controller) {
        controller.replaceSession(std::move(*result.session));
        unreadableState_.reset();
        followHostTempo(controller); // a save directly after this call must have the tempo of the host (T3)
        // An offline render can start directly after this call and must not miss a note (H3).
        if (isNonRealtime())
            controller.waitUntilIdle();
    });
    setNotice({});
    return true;
}

bool PluginProcessor::loadSessionText(std::string_view text) {
    std::string error;
    if (openSession(text, error))
        return true;
    setNotice("GrooveLM could not read the session. The current session stays. Reason: " +
              juce::String::fromUTF8(error.c_str()));
    return false;
}

void PluginProcessor::getStateInformation(juce::MemoryBlock& data) {
    gate_.edit([&](SessionController& controller) {
        if (!unreadableState_.isEmpty() && controller.versionChanges() == versionChangesAtUnreadable_) {
            data = unreadableState_;
            return;
        }
        unreadableState_.reset();
        const auto text = saveSession(controller.session());
        data.replaceAll(text.data(), text.size());
    });
}

void PluginProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const auto size = static_cast<std::size_t>(sizeInBytes);
    std::string error;
    if (openSession({static_cast<const char*>(data), size}, error))
        return;
    // The project belongs to a different session. The example session must not play in it.
    gate_.edit([&](SessionController& controller) {
        controller.newSession();
        unreadableState_.replaceAll(data, size);
        versionChangesAtUnreadable_ = controller.versionChanges();
    });
    setNotice(
        "GrooveLM could not read the session of this project, so the session is empty. The project keeps the "
        "old data until you change something in GrooveLM. Reason: " +
        juce::String::fromUTF8(error.c_str()));
}

/// The session always has the tempo of the host (T3). The controller limits the value and ignores an equal
/// one.
void PluginProcessor::followHostTempo(SessionController& controller) {
    if (const auto tempo = hostTempo(); tempo && !usesInternalTransport())
        controller.setTempo(*tempo);
    transport_.setTempo(controller.session().tempo);
}

void PluginProcessor::followConnection(SessionController& controller) {
    const auto choice = connection_->choiceRevision(); // before the values: a later change comes again
    if (std::exchange(seenChoice_, choice) != choice)
        controller.setProvider(connection_->provider(), connection_->view().model);
}

void PluginProcessor::generate(std::uint64_t trackId) {
    editSession([&](SessionController& controller) {
        followConnection(controller);
        controller.generate(trackId, sendsAudio(controller.audio(trackId)));
    });
}

void PluginProcessor::explain(std::uint64_t trackId) {
    gate_.edit([&](SessionController& controller) {
        followConnection(controller);
        controller.explain(trackId);
    });
}

// --- the audio file in the prompt (F5) ---

/// The connection of this moment counts, not the one that the editor shows.
bool PluginProcessor::sendsAudio(const TrackAudio* audio) const {
    return audio != nullptr && !audio->isUploadRefused && connection_->mayUploadAudio() &&
           connection_->view().audioInput().value_or(AudioInput::none) != AudioInput::none;
}

void PluginProcessor::startAudio(std::uint64_t trackId, AudioSource source, bool isNewFile,
                                 std::optional<std::uint64_t> sessionNumber) {
    gate_.edit([&](SessionController& controller) {
        if (sessionNumber.value_or(controller.sessionNumber()) == controller.sessionNumber())
            startAudio(controller, trackId, std::move(source), isNewFile);
    });
}

void PluginProcessor::startAudio(SessionController& controller, std::uint64_t trackId, AudioSource source,
                                 bool isNewFile) {
    if (const auto job = controller.startAudio(trackId, source, isNewFile); job != 0)
        audioLoader_.start(trackId, job, std::move(source));
}

/// Takes the results. A duplicate, and a track that comes back during its job, get a new job. The jobs of
/// tracks and files that are gone stop.
void PluginProcessor::updateAudio(SessionController& controller) {
    for (auto& [trackId, job, result] : audioLoader_.takeFinished())
        controller.finishAudio(trackId, job, std::move(result));
    std::vector<std::uint64_t> jobs;
    for (const Track& track : controller.session().tracks) {
        const TrackAudio* audio = controller.audio(track.id);
        if (audio == nullptr || !audio->needsMeasure)
            continue;
        if (audio->job == 0)
            startAudio(controller, track.id, audio->pending->source, audio->pending->isNewFile);
        jobs.push_back(controller.audio(track.id)->job);
    }
    audioLoader_.keepOnly(jobs);
}

void PluginProcessor::timerCallback() {
    int latency = getLatencySamples();
    gate_.tryEdit([&](SessionController& controller) {
        followHostTempo(controller);
        followConnection(controller);
        updateAudio(controller);
        controller.update();
        // A new version arrives long after the action of the user. The host can have saved the project
        // before.
        const auto changes = controller.versionChanges();
        if (std::exchange(seenVersionChanges_, changes) != changes)
            projectChanged_ = true;
        latency = engine_.latencySamples();
    });
    setLatencySamples(latency); // a program that loaded later can change it; the host hears only of a change

    if (parameters_.takeDescriptionChange())
        updateHostDisplay(ChangeDetails().withParameterInfoChanged(true));
    if (std::exchange(projectChanged_, false))
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

juce::String PluginProcessor::notice() const {
    const juce::ScopedLock lock(noticeLock_);
    return notice_;
}

void PluginProcessor::setNotice(const juce::String& text) {
    const juce::ScopedLock lock(noticeLock_);
    notice_ = text;
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() {
    return new PluginEditor(*this);
}

} // namespace octet

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new octet::PluginProcessor();
}
