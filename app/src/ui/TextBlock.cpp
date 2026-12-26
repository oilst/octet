#include "ui/TextBlock.h"
#include <cmath>

namespace octet {

TextBlock::TextBlock(float fontSize, Box box) : fontSize_(fontSize), box_(box) {
    onAnnounce = [this](const juce::String& text) {
        if (getAccessibilityHandler() != nullptr)
            juce::AccessibilityHandler::postAnnouncement(
                text, juce::AccessibilityHandler::AnnouncementPriority::medium);
    };
    setInterceptsMouseClicks(false, false);
}

void TextBlock::setText(const juce::String& text, const juce::String& lead) {
    if (text == text_ && lead == lead_)
        return;
    text_ = text;
    lead_ = lead;
    setTitle(lead + text);
    repaint();
}

void TextBlock::setColour(juce::Colour colour) {
    if (std::exchange(colour_, colour) != colour)
        repaint();
}

void TextBlock::setBox(Box box) {
    if (std::exchange(box_, box) != box)
        repaint();
}

juce::Point<int> TextBlock::margin() const {
    return box_ == Box::none ? juce::Point<int>() : juce::Point<int>(theme::spaceM, theme::spaceS + 1);
}

juce::TextLayout TextBlock::makeLayout(float width) const {
    juce::AttributedString text;
    text.setWordWrap(juce::AttributedString::byWord);
    text.append(lead_, theme::font(fontSize_, true), colour_);
    text.append(text_, theme::font(fontSize_), colour_);
    juce::TextLayout layout;
    layout.createLayout(text, width);
    return layout;
}

int TextBlock::heightFor(int width) const {
    if (text_.isEmpty() && lead_.isEmpty())
        return 0;
    const auto layout = makeLayout(static_cast<float>(width - 2 * margin().x));
    return juce::roundToInt(std::ceil(layout.getHeight())) + 2 * margin().y;
}

void TextBlock::announce() {
    if (text_.isNotEmpty())
        onAnnounce(text_);
}

void TextBlock::paint(juce::Graphics& g) {
    if (box_ != Box::none) {
        const auto area = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(box_ == Box::error ? theme::errorFill : theme::infoFill);
        g.fillRoundedRectangle(area, theme::radiusM);
        g.setColour(box_ == Box::error ? theme::errorLine : theme::infoLine);
        g.drawRoundedRectangle(area, theme::radiusM, 1.0f);
    }
    const auto area = getLocalBounds().reduced(margin().x, margin().y).toFloat();
    makeLayout(area.getWidth()).draw(g, area);
}

std::unique_ptr<juce::AccessibilityHandler> TextBlock::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}

} // namespace octet
