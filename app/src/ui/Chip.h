// A framed text with a coloured dot, for a state. The text has the full meaning (U6).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class Chip final : public juce::Component, public juce::SettableTooltipClient {
public:
    void setState(const juce::String& text, juce::Colour colour);
    void paint(juce::Graphics&) override;

private:
    juce::String text_;
    juce::Colour colour_;
};

/// The same look, for a state that opens a screen.
class ChipButton final : public juce::Button {
public:
    ChipButton() : Button("chip") {}
    void setState(const juce::String& text, juce::Colour colour);
    void paintButton(juce::Graphics&, bool isOver, bool isDown) override;

private:
    juce::Colour colour_;
};

/// The width that a chip needs for the text.
int chipWidth(const juce::String& text);

} // namespace octet
