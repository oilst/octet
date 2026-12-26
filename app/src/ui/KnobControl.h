// One of the sound knobs of a track, large in the side panel or small in a pad (requirements K1 to K4, U7).
// On the page "Step", it is the value of the knob on one step (F6).
#pragma once
#include "octet/core/Model.h"
#include "ui/ValueControl.h"

namespace octet {

class KnobControl final : public ValueControl {
public:
    enum class Size { small, large };

    /// track: the knob of the track, with the button Lock. step: the value on one step, with the button Reset
    /// and without a lock.
    enum class Mode { track, step };

    explicit KnobControl(Size, Mode = Mode::track);

    /// `context` is for the accessible name, for example "track 3" or "Filter, track 3" (F7).
    /// `stepsWithValue` is the number of steps that have their own value of this knob (F6).
    void setKnob(const Knob&, const juce::String& context, int stepsWithValue = 0);
    /// For the mode "step". Without a value, the knob shows the value of the track, dimmed.
    /// `page` is the name of the knob page, or empty.
    void setStepKnob(const Knob&, std::optional<double> value, int step, const juce::String& page = {});
    void setNoKnob();

    std::function<void(bool locked)> onLockChange;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    juce::Rectangle<int> valueArea() const override { return valueArea_; }
    juce::Rectangle<int> editorArea() const override;
    bool handleContextClick(const juce::MouseEvent&) override;
    void toggleLock();
    void updateButton();
    juce::Rectangle<float> diamondArea() const;
    void paintDial(juce::Graphics&) const;

    const Size size_;
    const Mode mode_;
    Knob knob_;
    int stepsWithValue_ = 0;
    bool isDimmed_ = false; // the step has no value of its own
    juce::TextButton button_;
    bool sideBySide_ = false; // is the text of a small knob beside the dial?
    juce::Rectangle<int> dialArea_;
    juce::Rectangle<int> labelArea_;
    juce::Rectangle<int> valueArea_;
};

/// The place of a large knob in the row of all knobs. The pages "Track" and "Step" have the same places.
juce::Rectangle<int> knobArea(juce::Rectangle<int> row, int index);

} // namespace octet
