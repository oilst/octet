#include "ui/Fader.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {

juce::Rectangle<int> Fader::valueArea() const {
    return style_ == Style::vertical ? juce::Rectangle<int>() : getLocalBounds().removeFromRight(kTextWidth);
}

juce::Rectangle<int> Fader::editorArea() const {
    if (style_ != Style::vertical)
        return valueArea();
    return getLocalBounds().withSizeKeepingCentre(getWidth(), theme::smallControlHeight);
}

juce::Rectangle<float> Fader::fillArea(juce::Rectangle<float> groove) const {
    const auto part = static_cast<float>(position());
    if (style_ == Style::vertical)
        return groove.removeFromBottom(groove.getHeight() * part);
    if (style_ == Style::horizontal)
        return groove.removeFromLeft(groove.getWidth() * part);
    const float middle = groove.getCentreX();
    const float end = groove.getX() + groove.getWidth() * part;
    const float width = juce::jmax(2.0f, std::abs(end - middle));
    return groove.withX(end < middle ? middle - width : middle).withWidth(width);
}

void Fader::paint(juce::Graphics& g) {
    auto groove = getLocalBounds().toFloat();
    if (style_ != Style::vertical) {
        groove.removeFromRight(static_cast<float>(kTextWidth + theme::spaceS));
        groove = groove.withSizeKeepingCentre(groove.getWidth(), 10.0f);
    }
    groove = groove.reduced(1.0f);
    const float radius = juce::jmin(groove.getWidth(), groove.getHeight()) * 0.5f;

    juce::Path shape;
    shape.addRoundedRectangle(groove, radius);
    g.setColour(theme::groove);
    g.fillPath(shape);
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(shape);
        const auto fill = fillArea(groove);
        g.setColour(accentColour().withMultipliedAlpha(isEnabled() ? 0.75f : 0.3f));
        g.fillRect(fill);
        g.setColour(theme::text.withMultipliedAlpha(isEnabled() ? 1.0f : 0.45f));
        if (style_ == Style::vertical)
            g.fillRect(fill.withHeight(2.0f));
        else
            g.fillRect(juce::Rectangle<float>(2.0f, groove.getHeight())
                           .withCentre({groove.getX() + groove.getWidth() * static_cast<float>(position()),
                                        groove.getCentreY()}));
    }
    g.setColour(theme::line);
    g.strokePath(shape, juce::PathStrokeType(1.0f));

    if (style_ != Style::vertical) {
        g.setColour(theme::text.withMultipliedAlpha(isEnabled() ? 1.0f : 0.45f));
        g.setFont(theme::mono(theme::typeSmall, true));
        g.drawText(valueText(), valueArea(), juce::Justification::centredLeft, true);
    }
    drawFocus(g, *this, theme::radiusM);
}

} // namespace octet
