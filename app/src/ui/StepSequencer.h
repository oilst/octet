// The step sequencer below the pads: one page of 16 steps of the selected track (F6).
#pragma once
#include "ui/CellStrip.h"
#include "ui/ChoiceBox.h"
#include "ui/NumberField.h"
#include "ui/TextBlock.h"
#include "ui/TrackActions.h"

namespace octet {

/// The pages as buttons with numbers.
class PageStrip final : public BarStrip {
public:
    PageStrip();

private:
    void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const override;
};

/// Command+C and Command+V, which copy and paste a step.
bool isCopyKey(const juce::KeyPress&);
bool isPasteKey(const juce::KeyPress&);

/// The steps of the shown page. A step is here a number from the start of the track.
class SequencerStrip final : public CellStrip {
public:
    SequencerStrip();

    /// A click, or the Return key. The keys left and right give the new step to onSelect. A drag to a
    /// different step, and Command with an arrow key, call onMove.
    std::function<void(int step)> onStep;
    std::function<void(int step)> onSelect;
    std::function<void(int step)> onRemoveNotes;
    std::function<void(int from, int to)> onMove;
    std::function<void(int step)> onCopy;
    std::function<void(int step)> onPaste;

    void setView(const SequencerView&);
    /// playingStep is a step of the track, or -1.
    void setPage(int page, int playingStep);
    /// Also moves the cursor to the step. -1: no step is selected.
    void setSelectedStep(int step);
    /// The page must not change while the user holds the mouse button.
    bool isPressed() const noexcept { return pressedStep_ >= 0; }
    /// The rest of the movement does nothing.
    void cancelDrag();

    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    int stepAt(int cell) const noexcept { return page_ * kStepsPerBar + cell; }
    void paintCell(juce::Graphics&, int cell, juce::Rectangle<float> area) const override;
    juce::String describeCell(int cell) const override;
    void paintContent(juce::Graphics&, int step, juce::Rectangle<float> area) const;
    void moveTo(int step);

    SequencerView view_;
    int page_ = 0;
    int playingStep_ = -1;
    int selectedStep_ = -1;
    int pressedStep_ = -1;
    int targetStep_ = -1;     // of a drag
    bool isDragged_ = false; // the mouse left the pressed step, so the release is not a click
};

/// The number of steps that play. The user drags it or types it.
class StepCountControl final : public NumberField {
public:
    StepCountControl();
    void setSteps(int steps, int maximum);
};

class StepSequencer final : public juce::Component {
public:
    explicit StepSequencer(TrackActions&);

    void setView(const SequencerView&);
    /// `beat` is the position of the song, below 0 if the transport is stopped.
    void showPlayback(double beat);
    /// Hidden: only the button "Show sequencer" stays.
    void setHidden(bool);
    std::function<void(bool isHidden)> onHiddenChange;
    /// For the keys in all other places of the window. False: no step is selected.
    bool copySelectedStep();
    bool pasteOnSelectedStep();
    /// `areaHeight` is the height for the pads and the sequencer together.
    int heightFor(int areaHeight) const;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    void connectControls();
    void showControls();
    void showLength();
    void showSelection();
    void showPage();
    void choosePage(int page);
    void pasteOn(int step);

    TrackActions& actions_;
    SequencerView view_;
    double playBeat_ = -1.0;
    int shownPage_ = 0;
    int shownSelection_ = -1;
    bool isHidden_ = false;
    std::uint64_t lengthGesture_ = 0;
    bool isLengthOld_ = false; // the user changed the length after the view

    PageStrip pages_;
    juce::TextButton follow_{"Follow"};
    StepCountControl playedSteps_;
    juce::Label slash_;
    ChoiceBox allSteps_;
    juce::TextButton reset_{"Reset notes"};
    juce::TextButton hide_{"Hide"};
    juce::TextButton show_{"Show sequencer"};
    SequencerStrip steps_;
    TextBlock emptyText_{theme::typeBody};
    juce::Rectangle<int> numberArea_;
};

} // namespace octet
