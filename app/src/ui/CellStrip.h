// A row of cells that work with the mouse and the keyboard: the 16 steps, the pages and the knob pages of a
// track, on a pad and in the sequencer (requirements U2, T8, F6, F7).
#pragma once
#include "ui/TrackView.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

/// For a component with a cursor: a screen reader reads the title of the component and the text of
/// `describe` for the place at the cursor. `press` is the action of the Return key.
std::unique_ptr<juce::AccessibilityHandler> makeCursorHandler(juce::Component&,
                                                              std::function<juce::String()> describe,
                                                              std::function<void()> press);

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
    /// The cell that the keyboard selected.
    int cursor() const noexcept { return cursor_; }
    void moveCursor(int cell);
    juce::Colour accentColour() const noexcept { return accent_; }
    juce::Rectangle<int> cellArea(int cell) const;
    /// The nearest cell.
    int cellAt(int x) const;
    /// Tells a screen reader the new state of the selected cell.
    void announceCell();

    virtual void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const = 0;
    virtual juce::String describeCell(int cell) const = 0;
    /// True if the cell has the full colour of the track behind the frame of the focus.
    virtual bool isFilled(int) const { return false; }

private:
    int numCells_ = 1;
    int cursor_ = 0;
    juce::Colour accent_;
};

/// For the steps that do not play, because the track repeats before them.
inline constexpr float kAfterEndAlpha = 0.35f;
/// The sign on each step after the end of the track, and the line where the track ends.
void drawAfterEnd(juce::Graphics&, juce::Rectangle<float> area);
void drawEndLine(juce::Graphics&, juce::Rectangle<float> area);

/// The 16 steps of the shown page of a pad. The height shows the velocity. A muted step is an outline.
class StepStrip final : public CellStrip {
public:
    StepStrip();
    /// `steps` has the steps of all pages. playingStep is from 0 to 15, or -1 if this page does not play.
    void setSteps(const std::vector<StepView>& steps, int playedSteps, int page, int playingStep);

private:
    void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const override;
    juce::String describeCell(int cell) const override;

    int firstAfterEnd() const { return playedSteps_ - page_ * kStepsPerBar; }

    std::array<StepView, kStepsPerBar> steps_{};
    int playedSteps_ = kStepsPerBar;
    int page_ = 0;
    int playingStep_ = -1;
};

/// One thin bar for each page of the track.
class BarStrip : public CellStrip {
public:
    BarStrip();
    /// playingPage is -1 if the transport is stopped.
    void setPages(int count, int shownPage, int playingPage);

protected:
    bool isShown(int page) const noexcept { return page == shownPage_; }
    bool isPlaying(int page) const noexcept { return page == playingPage_; }

private:
    void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const override;
    juce::String describeCell(int cell) const override;

    int shownPage_ = 0;
    int playingPage_ = -1;
};

/// The four knob pages of a pad. A click shows the knob page of the cell (F7).
class KnobPageStrip final : public CellStrip {
public:
    KnobPageStrip();
    /// Also moves the cursor to a new knob page.
    void setPages(KnobPage shown, const KnobPageViews&);
    /// The full names, if each fits with 90 percent of its width. If not, all names are short.
    bool hasFullNames() const;
    juce::String getTooltip() override; // of the cell below the mouse
    juce::String tooltipOf(int cell) const;

private:
    void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const override;
    juce::String describeCell(int cell) const override;
    bool isFilled(int cell) const override { return cell == static_cast<int>(shown_); }

    KnobPage shown_ = KnobPage::texture;
    KnobPageViews pages_;
};

} // namespace octet
