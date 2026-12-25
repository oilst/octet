// The mark of the companion: eight dots in a circle, one for each colour of the first eight tracks.
#pragma once
#include <functional>
#include <juce_graphics/juce_graphics.h>

namespace octet {

/// `colour` gives the colour of each dot. The menu bar uses one colour, because macOS colours its icons.
inline void drawBrandMark(juce::Graphics& g, juce::Rectangle<float> area,
                          const std::function<juce::Colour(int dot)>& colour) {
    constexpr int dots = 8;
    const float size = juce::jmin(area.getWidth(), area.getHeight());
    const float dotSize = size * 0.2f;
    const float radius = (size - dotSize) * 0.5f;
    for (int i = 0; i < dots; ++i) {
        const float angle = juce::MathConstants<float>::twoPi * static_cast<float>(i) / dots;
        const auto centre = area.getCentre().getPointOnCircumference(radius, angle);
        g.setColour(colour(i));
        g.fillEllipse(juce::Rectangle<float>(dotSize, dotSize).withCentre(centre));
    }
}

} // namespace octet
