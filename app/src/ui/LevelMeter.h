// A peak meter with a scale from -60 dB to 0 dB (requirement T10).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class LevelMeter final : public juce::Component, public juce::SettableTooltipClient {
public:
    enum class Direction { horizontal, vertical };

    explicit LevelMeter(Direction);

    void setAccentColour(juce::Colour);
    /// Call it at a constant rate with the peak since the last call. It repaints only if the bar moved.
    void addPeak(float peak);
    /// The shown level, for example "-12.4 dB" or "silent".
    juce::String levelText() const;

    juce::String getTooltip() override { return getTitle() + ": " + levelText(); }
    void paint(juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    int barLength() const;

    const Direction direction_;
    juce::Colour accent_;
    float level_ = 0.0f;
    int shownLength_ = 0;
};

} // namespace octet
