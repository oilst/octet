// The JUCE shell around the core: buses, parameters, state and transport (requirements H1 to H8).
#pragma once
#include "audio/AudioLoader.h"
#include "model/ModelConnection.h"
#include "octet/core/Engine.h"
#include "plugin/InternalTransport.h"
#include "plugin/OutputTap.h"
#include "plugin/ParameterBank.h"
#include "plugin/PresetStore.h"
#include "plugin/SessionGate.h"
#include "plugin/StandaloneShell.h"
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <string>
#include <string_view>

namespace octet {

class PluginProcessor final : public juce::AudioProcessor, private juce::Timer {
public:
    using Param = SessionController::Param;

    /// A test gives its own folder for the presets (F3), because the default is the folder of the user.
    explicit PluginProcessor(std::shared_ptr<ModelConnection> = ModelConnection::shared(),
                             juce::File presetFolder = PresetStore::defaultFolder());
    ~PluginProcessor() override;

    // --- juce::AudioProcessor ---
    const juce::String getName() const override { return "GrooveLM"; }
    void prepareToPlay(double sampleRate, int maximumBlockSize) override;
    void releaseResources() override { interruptTap(); }
    /// Hosts call it between two passes, also on the audio thread. The next block starts from silence (H3).
    void reset() override { engine_.reset(); }
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    /// After a state that GrooveLM could not read, this gives the same bytes back until the user changes the
    /// session. The next save of the project thus does not destroy the data. An action that does not change
    /// the session, for example a paste that fails, keeps the bytes.
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int sizeInBytes) override;

    // --- session, any thread ---
    /// The same bytes as a session file (D4, H6).
    std::string saveSessionText();
    /// If the text is not a session, the current session stays and the notice has the reason.
    bool loadSessionText(std::string_view);

    // --- for the interface, message thread ---
    SessionGate& gate() noexcept { return gate_; }
    Engine& engine() noexcept { return engine_; }
    const BackendRegistry& registry() const noexcept { return registry_; }
    InternalTransport& transport() noexcept { return transport_; }
    bool usesInternalTransport() const noexcept {
        return usesInternalTransport_.load(std::memory_order_relaxed);
    }
    /// Empty until the host gives a tempo. Some hosts never do.
    std::optional<double> hostTempo() const noexcept {
        const double tempo = hostTempo_.load(std::memory_order_relaxed);
        return tempo > 0.0 ? std::optional(tempo) : std::nullopt;
    }
    /// Increases while the audio device or the host asks for audio.
    std::uint32_t blockCount() const noexcept { return blockCount_.load(std::memory_order_relaxed); }

    /// A change by the user that is not a parameter. The host then knows that the project has unsaved
    /// changes.
    template <typename Action> void editSession(Action&& action) {
        editParameter(std::forward<Action>(action));
        markProjectChanged();
    }
    /// A change by the user of a value that is a parameter. The host hears of it as a parameter change.
    template <typename Action> void editParameter(Action&& action) {
        gate_.edit([&](SessionController& controller) {
            if (unreadableState_.isEmpty()) {
                action(controller);
                return;
            }
            const Session before = controller.session();
            action(controller);
            if (controller.session() != before)
                unreadableState_.reset();
        });
    }
    /// The host gets the "project changed" message with the next timer call.
    void markProjectChanged() noexcept { projectChanged_ = true; }
    ModelConnection& connection() noexcept { return *connection_; }
    const PresetStore& presets() const noexcept { return presets_; }
    /// Starts a generation with the provider that the user chose (G1).
    void generate(std::uint64_t trackId);
    /// The provider that the user chose explains the current version (F12). The host hears of a change only
    /// with the result.
    void explain(std::uint64_t trackId);
    /// Reads this part of an audio file for the prompt of the track, and measures it (F5). It returns at
    /// once, and SessionController::audio() has the result later. `isNewFile` is true for a file from the
    /// dialog, and false for a different start. The session does not change, so the host hears nothing (H6).
    /// The other changes of TrackAudio go through gate().edit(). With a `sessionNumber`, a different session
    /// does not get the file.
    void startAudio(std::uint64_t trackId, AudioSource, bool isNewFile,
                    std::optional<std::uint64_t> sessionNumber = std::nullopt);
    void beginParameterGesture(int slot, Param kind) { parameters_.at(slot, kind).beginUserGesture(); }
    void endParameterGesture(int slot, Param kind) { parameters_.at(slot, kind).endUserGesture(); }

    /// A message for the user that does not belong to one track. Empty if there is none.
    juce::String notice() const;
    void setNotice(const juce::String&);

    /// The interface of this instance shows only the button of the step sequencer (F6). This is not a part of
    /// the session, but it stays when the user closes the window and opens it again.
    bool isSequencerHidden() const noexcept { return isSequencerHidden_; }
    void setSequencerHidden(bool isHidden) noexcept { isSequencerHidden_ = isHidden; }

    /// The side panel shows the code and not the explanation, for all tracks (F12). It stays in the same way.
    bool isCodeShown() const noexcept { return isCodeShown_; }
    void setCodeShown(bool isShown) noexcept { isCodeShown_ = isShown; }

    void setShell(StandaloneShell* shell) noexcept { shell_ = shell; }
    StandaloneShell* shell() const noexcept { return shell_; }

    /// Null removes the tap. After the return, no block uses the old tap (A4).
    void setOutputTap(OutputTap*);

private:
    static BusesProperties makeBuses();
    juce::AudioProcessorEditor* createEditor() override;
    void timerCallback() override;
    OutputBuffers mapOutputs(juce::AudioBuffer<float>&) const noexcept;
    Transport readTransport(int numSamples) noexcept;
    void interruptTap() noexcept;
    bool openSession(std::string_view, std::string& error);
    void followHostTempo(SessionController&);
    void followConnection(SessionController&);
    void startAudio(SessionController&, std::uint64_t trackId, AudioSource, bool isNewFile);
    void updateAudio(SessionController&);
    bool sendsAudio(const TrackAudio*) const;

    // The order is important: the controller in the gate stops before the engine, and the engine releases its
    // instruments before the backends go away.
    BackendRegistry registry_;
    Engine engine_;
    ParameterBank parameters_;
    SessionGate gate_;
    InternalTransport transport_;
    const std::shared_ptr<ModelConnection> connection_;
    const PresetStore presets_;
    std::uint64_t seenChoice_ = 0; // only in an action of the gate
    AudioLoader audioLoader_;      // the same, so its jobs always agree with the controller

    std::atomic<int> maximumBlockSize_{0};
    std::atomic<bool> usesInternalTransport_;
    std::atomic<double> hostTempo_{0.0}; // 0: not known
    std::atomic<std::uint32_t> blockCount_{0};
    std::uint64_t seenVersionChanges_ = 0; // message thread
    bool projectChanged_ = false;          // message thread
    bool isSequencerHidden_ = false;       // message thread
    bool isCodeShown_ = false;             // message thread
    StandaloneShell* shell_ = nullptr;
    OutputTap* outputTap_ = nullptr; // changes only with the callback lock, which JUCE holds in each block

    mutable juce::CriticalSection noticeLock_;
    juce::String notice_;

    // Only in an action of the gate.
    juce::MemoryBlock unreadableState_;            // empty if there are no bytes to keep
    std::uint64_t versionChangesAtUnreadable_ = 0; // a pasted part arrives after the action of the user

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace octet
