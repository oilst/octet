// A fader for volume, and a horizontal slider for pan and tempo.
#pragma once
#include "ui/ValueControl.h"

namespace octet {

class Fader final : public ValueControl {
public:
    enum class Style {
        vertical,   // the fill grows from the bottom
        horizontal, // the fill grows from the left, with the value as text
        centred     // the fill grows from the middle, with the value as text
    };

    explicit Fader(Style style) : style_(style) { setDragsHorizontally(style != Style::vertical); }

    void paint(juce::Graphics&) override;

private:
    static constexpr int kTextWidth = 70;

    juce::Rectangle<int> valueArea() const override;
    juce::Rectangle<int> editorArea() const override;
    juce::Rectangle<float> fillArea(juce::Rectangle<float> groove) const;

    const Style style_;
};

} // namespace octet
