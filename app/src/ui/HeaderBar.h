// The header of the window (requirements U1, S1, T3, M8, A4).
#pragma once
#include "plugin/PluginProcessor.h"
#include "ui/Chip.h"
#include "ui/ChoiceBox.h"
#include "ui/Fader.h"
#include "ui/LevelMeter.h"
#include "ui/ModelState.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/RecordButton.h"
#include "ui/TrackView.h"

namespace octet {

class HeaderBar final : public juce::Component {
public:
    explicit HeaderBar(PluginProcessor&);

    void setView(const SessionView&);
    /// `waiting` is the number of tracks that wait for the model (M8).
    void setModel(const ModelConnection::View&, int waiting);
    std::function<void()> onOpenModel;
    /// Asks the user before a change of the backend (S3). An answer after a new session opened does nothing.
    void askToChangeBackend(const std::string& id, const juce::String& name);
    /// Shows a question, and calls `onAnswer` with the number of the button. The tests replace it, because
    /// the dialog is a window of the system.
    std::function<void(const juce::MessageBoxOptions&, std::function<void(int)> onAnswer)> onQuestion;
    /// Call it 30 times each second.
    void showPlayback(float mainPeak);
    void toggleTransport();

    static int heightFor(int width);
    void resized() override;

private:
    void connectControls();
    void showEngineState();
    void showTransport();
    bool isTempoLocked() const;
    void showTempo();
    void leaveTempo();
    void showRecording();
    void showScale();
    void showBars(int bars);
    /// For the lists and the tempo. The session can be a different one before the header shows it, and then
    /// the edit does nothing.
    template <typename Action> void editShownSession(Action&&);
    template <typename Action> void editSession(std::uint64_t sessionNumber, Action&&);
    void showBackend();
    void showBackendMenu();
    void layoutTransport(juce::Rectangle<int>& row);
    void layoutSessionControls(juce::Rectangle<int>& row);
    void layoutMeter(juce::Rectangle<int>& row);
    void layoutState(juce::Rectangle<int>& row);

    PluginProcessor& processor_;
    SessionView view_;
    std::string checkedBackend_;
    juce::String backendProblem_;
    std::uint32_t lastBlockCount_ = 0;
    int updatesWithoutAudio_ = 0;

    juce::Label brand_;
    MenuButton session_{"Session"};
    juce::TextButton startStop_{"Start"};
    RecordButton record_;
    Fader tempo_{Fader::Style::horizontal};
    juce::Label hostTempo_;
    juce::Label scaleLabel_;
    ChoiceBox root_;
    ChoiceBox scaleType_;
    juce::Label barsLabel_;
    ChoiceBox bars_;
    MenuButton backend_;
    juce::Label levelLabel_;
    LevelMeter meter_{LevelMeter::Direction::horizontal};
    Chip engineState_;
    ChipButton modelState_;
};

} // namespace octet
