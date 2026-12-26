// The pad of one track (requirement U2).
#pragma once
#include "ui/CellStrip.h"
#include "ui/Fader.h"
#include "ui/KnobControl.h"
#include "ui/LevelMeter.h"
#include "ui/TrackActions.h"
#include <memory>

namespace octet {

class TrackPad final : public juce::Component, public juce::SettableTooltipClient {
public:
    TrackPad(TrackActions&, const TrackView&);

    std::uint64_t trackId() const noexcept { return view_.id; }
    int slot() const noexcept { return view_.slot; }

    void setView(const TrackView&, bool isSelected);
    /// The knob page of the track changed (F7). It ends a drag and a value field of the knobs.
    void showKnobPage();
    void setPlayBeat(double beat); // the position of the song, below 0 if stopped
    void addPeak(float peak) { meter_.addPeak(peak); }

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    /// keyPressed() also gets the keys that a control in the pad did not use. The keys that remove or
    /// duplicate the track must not act then, because the user means the control.
    bool handleKey(const juce::KeyPress&, bool padHasFocus);
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    /// Generates the track again, or adapts its sound (F4). While the track works, it cancels the work (U2,
    /// G10). The picture shows which of the three it does.
    class GenerateButton final : public juce::Button {
    public:
        GenerateButton() : Button("generate") {}
        void setAction(bool working, bool adapts);
        bool isWorking() const noexcept { return working_; }
        bool adapts() const noexcept { return adapts_; }
        void paintButton(juce::Graphics&, bool isOver, bool isDown) override;

    private:
        bool working_ = false;
        bool adapts_ = false;
    };

    /// Opens the menu of the presets (F3).
    class PresetButton final : public juce::Button {
    public:
        PresetButton() : Button("presets") {}
        void paintButton(juce::Graphics&, bool isOver, bool isDown) override;
    };

    void connectControls();
    void connectKnob(int index);
    void connectGesture(ValueControl&, std::function<SessionController::Param()>);
    void showView();
    void showTitle();
    void showKnobs();
    void showKnobPages();
    void layoutPrompt();
    void showGenerate(const juce::String& trackName);
    void layoutState();
    void showSteps();
    void choosePage(int page);
    int playStep() const; // of the track, or -1 if stopped

    TrackActions& actions_;
    TrackView view_;
    bool selected_ = false;
    double playBeat_ = -1.0;
    int pinnedPage_ = -1; // the page that the user chose, or -1 to follow the playing page
    int shownPage_ = 0;

    juce::TextButton solo_{"S"};
    juce::TextButton mute_{"M"};
    GenerateButton generate_;
    PresetButton presets_;
    juce::TextButton menu_{"..."};
    KnobPageStrip knobPages_; // F7
    std::array<std::unique_ptr<KnobControl>, kKnobsPerPage> knobs_;
    int firstKnob_ = 0; // of the part, on the knob page that shows
    Fader volume_{Fader::Style::vertical};
    StepStrip steps_;
    BarStrip pages_;
    LevelMeter meter_{LevelMeter::Direction::horizontal};

    juce::Rectangle<int> numberArea_;
    juce::Rectangle<int> titleArea_;
    juce::Rectangle<int> textArea_; // above the knobs: the prompt, and the strip of the knob pages
    juce::Rectangle<int> promptArea_;
    juce::Rectangle<int> bottomArea_;
    juce::Rectangle<int> stateArea_;
};

} // namespace octet
