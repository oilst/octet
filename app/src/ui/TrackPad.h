// The pad of one track (requirement U2).
#pragma once
#include "ui/CellStrip.h"
#include "ui/Fader.h"
#include "ui/KnobControl.h"
#include "ui/LevelMeter.h"
#include "ui/TrackActions.h"
#include <memory>

namespace octet {

class TrackPad final : public juce::Component {
public:
    TrackPad(TrackActions&, const TrackView&);

    std::uint64_t trackId() const noexcept { return view_.id; }
    int slot() const noexcept { return view_.slot; }

    void setView(const TrackView&, bool isSelected);
    void setPlayStep(int loopStep); // -1 if stopped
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
    void connectControls();
    void connectKnob(int index);
    void connectGesture(ValueControl&, SessionController::Param);
    void showView();
    void showSteps();
    void chooseBar(int bar);
    int loopBars() const;

    TrackActions& actions_;
    TrackView view_;
    bool selected_ = false;
    int playStep_ = -1;
    int pinnedBar_ = -1; // the bar that the user chose, or -1 to follow the playing bar
    int shownBar_ = 0;

    juce::TextButton solo_{"S"};
    juce::TextButton mute_{"M"};
    juce::TextButton menu_{"..."};
    std::array<std::unique_ptr<KnobControl>, kKnobCount> knobs_;
    Fader volume_{Fader::Style::vertical};
    StepStrip steps_;
    BarStrip bars_;
    LevelMeter meter_{LevelMeter::Direction::horizontal};

    juce::Rectangle<int> numberArea_;
    juce::Rectangle<int> titleArea_;
    juce::Rectangle<int> promptArea_;
    juce::Rectangle<int> stateArea_;
};

} // namespace octet
