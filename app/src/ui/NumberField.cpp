#include "ui/NumberField.h"
#include "plugin/KnobText.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace octet {
namespace {

constexpr double kTypedUnit = 0.01; // between two stops

} // namespace

NumberField::NumberField() {
    setWheelNeedsFocus(true); // the side panel scrolls
    textForPosition = [this](double) {
        return textForValue ? textForValue(value_) : juce::String(juce::roundToInt(value_));
    };
    positionForText = [this](const juce::String& text) -> std::optional<double> {
        const auto number = parseNumber(text.toStdString());
        if (!number)
            return std::nullopt;
        typed_ = limited(std::round(*number / typedUnit_) * typedUnit_);
        return positionOf(*typed_);
    };
    onChange = [this](double position) {
        next_.reset(); // it is older
        value_ = std::exchange(typed_, std::nullopt).value_or(stopAt(position));
        if (onValue)
            onValue(value_);
    };
}

void NumberField::setRange(int minimum, int maximum) {
    jassert(maximum > minimum);
    std::vector<double> stops(static_cast<std::size_t>(maximum - minimum) + 1);
    std::iota(stops.begin(), stops.end(), minimum);
    setStops(std::move(stops));
    typedUnit_ = 1.0;
}

void NumberField::setStops(std::vector<double> stops) {
    jassert(stops.size() >= 2);
    typedUnit_ = kTypedUnit;
    if (std::exchange(stops_, stops) == stops)
        return;
    setFullSteps(1.0 / static_cast<double>(stops_.size() - 1));
    repaint();
}

void NumberField::setValue(double value) {
    if (isMoving()) { // the control leads, see setPosition()
        next_ = value;
        return;
    }
    if (std::exchange(value_, value) != value)
        repaint();
    setPosition(positionOf(value));
}

void NumberField::movementEnded() {
    if (const auto next = std::exchange(next_, std::nullopt))
        setValue(*next);
}

double NumberField::limited(double value) const {
    return std::clamp(value, stops_.front(), stops_.back());
}

/// Between two stops, the position is on the line between them.
double NumberField::positionOf(double value) const {
    const auto after = std::upper_bound(stops_.begin() + 1, stops_.end() - 1, limited(value));
    const double low = *(after - 1);
    const double place =
        static_cast<double>(after - 1 - stops_.begin()) + (limited(value) - low) / (*after - low);
    return place / static_cast<double>(stops_.size() - 1);
}

double NumberField::stopAt(double position) const {
    return stops_[static_cast<std::size_t>(std::lround(position * static_cast<double>(stops_.size() - 1)))];
}

void NumberField::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    const float radius = juce::jmin(theme::radiusM, area.getHeight() * 0.33f);
    g.setColour(theme::field);
    g.fillRoundedRectangle(area, radius);
    g.setColour(theme::line);
    g.drawRoundedRectangle(area, radius, 1.0f);
    g.setColour(theme::text.withMultipliedAlpha(isEnabled() ? 1.0f : 0.45f));
    g.setFont(theme::font(theme::typeBody));
    const auto textArea = getLocalBounds().reduced(theme::spaceXs, 0);
    g.drawFittedText(valueText(), textArea, juce::Justification::centred, 1, 0.8f);
    drawFocus(g, *this, radius);
}

} // namespace octet
