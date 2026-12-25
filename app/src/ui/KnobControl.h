// One of the four sound knobs of a track, large in the side panel or small in a pad (requirements K1 to K4,
// U7).
#pragma once
#include "octet/core/Model.h"
#include "ui/ValueControl.h"

namespace octet {

class KnobControl final : public ValueControl {
public:
    enum class Size { small, large };

    explicit KnobControl(Size);

    /// `context` is for the accessible name, for example "track 3".
    void setKnob(const Knob&, const juce::String& context);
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
    void updateLockButton();
    void paintDial(juce::Graphics&) const;
    void paintLockMark(juce::Graphics&, juce::Rectangle<float>) const;

    const Size size_;
    Knob knob_;
    juce::TextButton lockButton_;
    bool sideBySide_ = false; // is the text of a small knob beside the dial?
    juce::Rectangle<int> dialArea_;
    juce::Rectangle<int> labelArea_;
    juce::Rectangle<int> valueArea_;
};

} // namespace octet
