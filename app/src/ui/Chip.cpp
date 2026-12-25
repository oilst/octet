#include "ui/Chip.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr int kDotSize = 7;
constexpr int kTextStart = theme::spaceM + kDotSize + theme::spaceS + 1;

juce::Font chipFont() {
    return theme::font(theme::typeSmall, true);
}

void drawChip(juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& text, juce::Colour dot,
              juce::Colour fill) {
    const auto area = bounds.toFloat().reduced(0.5f);
    const float radius = area.getHeight() * 0.5f;
    g.setColour(fill);
    g.fillRoundedRectangle(area, radius);
    g.setColour(theme::line);
    g.drawRoundedRectangle(area, radius, 1.0f);
    g.setColour(dot);
    g.fillEllipse(area.withTrimmedLeft(static_cast<float>(theme::spaceM))
                      .withWidth(static_cast<float>(kDotSize))
                      .withSizeKeepingCentre(static_cast<float>(kDotSize), static_cast<float>(kDotSize)));
    g.setColour(theme::text);
    g.setFont(chipFont());
    g.drawText(text, bounds.withTrimmedLeft(kTextStart), juce::Justification::centredLeft, true);
}

} // namespace

int chipWidth(const juce::String& text) {
    return kTextStart + juce::GlyphArrangement::getStringWidthInt(chipFont(), text) + theme::spaceL;
}

void Chip::setState(const juce::String& text, juce::Colour colour) {
    if (text == text_ && colour == colour_)
        return;
    text_ = text;
    colour_ = colour;
    setTitle(text);
    repaint();
}

void Chip::paint(juce::Graphics& g) {
    drawChip(g, getLocalBounds(), text_, colour_, theme::panel);
}

void ChipButton::setState(const juce::String& text, juce::Colour colour) {
    setButtonText(text);
    setTitle(text);
    if (std::exchange(colour_, colour) != colour)
        repaint();
}

void ChipButton::paintButton(juce::Graphics& g, bool isOver, bool isDown) {
    const auto fill = isOver || isDown ? theme::panel.brighter(0.12f) : theme::panel;
    drawChip(g, getLocalBounds(), getButtonText(), colour_, fill);
    drawFocus(g, *this, static_cast<float>(getHeight()) * 0.5f);
}

} // namespace octet
