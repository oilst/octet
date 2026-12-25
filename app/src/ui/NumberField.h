// A number in a field: the user drags it, uses the arrow keys, or types it (requirement U7).
#pragma once
#include "ui/ValueControl.h"
#include <vector>

namespace octet {

class NumberField : public ValueControl {
public:
    NumberField();

    /// Each whole number from `minimum` to `maximum`, which must be larger.
    void setRange(int minimum, int maximum);
    /// The values at which a drag and the keys stop: two or more, ascending. A typed value can be between
    /// them.
    void setStops(std::vector<double> stops);
    /// Shows a value. It does not call onValue.
    void setValue(double);
    double value() const noexcept { return value_; }

    std::function<void(double value)> onValue;
    /// Without it, the text is only the number.
    std::function<juce::String(double value)> textForValue;

    void paint(juce::Graphics&) override;

private:
    juce::Rectangle<int> valueArea() const override { return getLocalBounds(); }
    void movementEnded() override;
    double limited(double value) const;
    double positionOf(double value) const;
    double stopAt(double position) const;

    std::vector<double> stops_{0.0, 1.0};
    double typedUnit_ = 1.0; // a typed value is a multiple of it
    double value_ = 0.0;
    std::optional<double> typed_; // until the value gets it
    std::optional<double> next_;  // from the view, after the last change of the movement
};

} // namespace octet
