// A row of cells that work with the mouse and the keyboard: the 16 steps and the bars of a pad (requirements
// U2, T8).
#pragma once
#include "ui/TrackView.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class CellStrip : public juce::Component, public juce::SettableTooltipClient {
public:
    CellStrip();

    /// The user clicked the cell, or pressed Return on it.
    std::function<void(int cell)> onCell;

    void setAccentColour(juce::Colour);

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

protected:
    void setNumCells(int);
    int numCells() const noexcept { return numCells_; }
    juce::Colour accentColour() const noexcept { return accent_; }
    juce::Rectangle<int> cellArea(int cell) const;
    /// Tells a screen reader the new state of the selected cell.
    void announceCell();

    virtual void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const = 0;
    virtual juce::String describeCell(int cell) const = 0;

private:
    void moveCursor(int cell);

    int numCells_ = 1;
    int cursor_ = 0;
    juce::Colour accent_;
};

/// The 16 steps of the shown bar. The height shows the velocity. A muted step is an outline.
class StepStrip final : public CellStrip {
public:
    StepStrip();
    /// playingStep is from 0 to 15, or -1 if this bar does not play.
    void setSteps(const std::vector<StepView>& loop, int bar, int playingStep);

private:
    void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const override;
    juce::String describeCell(int cell) const override;

    std::array<StepView, kStepsPerBar> steps_{};
    int bar_ = 0;
    int playingStep_ = -1;
};

/// One button for each bar of the loop.
class BarStrip final : public CellStrip {
public:
    BarStrip();
    void setBars(int count, int shownBar, int playingBar);

private:
    void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const override;
    juce::String describeCell(int cell) const override;

    int shownBar_ = 0;
    int playingBar_ = -1;
};

} // namespace octet
