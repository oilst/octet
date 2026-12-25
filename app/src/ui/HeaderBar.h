// The header of the window (requirements U1, S1, T3, M8).
#pragma once
#include "plugin/PluginProcessor.h"
#include "ui/Fader.h"
#include "ui/LevelMeter.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/TrackView.h"

namespace octet {

class HeaderBar final : public juce::Component {
public:
    explicit HeaderBar(PluginProcessor&);

    void setView(const SessionView&);
    /// Call it 30 times each second.
    void showPlayback(float mainPeak);
    void toggleTransport();

    static int heightFor(int width);
    void resized() override;

private:
    /// A framed text with a coloured dot. The text has the full meaning.
    class Chip final : public juce::Component, public juce::SettableTooltipClient {
    public:
        void setState(const juce::String& text, juce::Colour colour);
        void paint(juce::Graphics&) override;

    private:
        juce::String text_;
        juce::Colour colour_;
    };

    void connectControls();
    void showEngineState();
    void showTransport();
    void showBackend();
    void showBackendMenu();
    void askToChangeBackend(const std::string& id, const juce::String& name);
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
    Fader tempo_{Fader::Style::horizontal};
    juce::Label hostTempo_;
    juce::Label scaleLabel_;
    juce::ComboBox root_;
    juce::ComboBox scaleType_;
    juce::Label barsLabel_;
    juce::ComboBox bars_;
    MenuButton backend_;
    juce::Label levelLabel_;
    LevelMeter meter_{LevelMeter::Direction::horizontal};
    Chip engineState_;
    Chip modelState_;
};

} // namespace octet
