#include "ui/LevelMeter.h"
#include "ui/Theme.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace octet {
namespace {

constexpr float kFloorDb = -60.0f;
constexpr float kReleasePerUpdate = 0.86f;
constexpr float kFullScale = 0.999f;

class LevelText final : public juce::AccessibilityTextValueInterface {
public:
    explicit LevelText(const LevelMeter& meter) : meter_(meter) {}
    bool isReadOnly() const override { return true; }
    juce::String getCurrentValueAsString() const override { return meter_.levelText(); }
    void setValueAsString(const juce::String&) override {}

private:
    const LevelMeter& meter_;
};

} // namespace

LevelMeter::LevelMeter(Direction direction) : direction_(direction), accent_(theme::accent) {
    setTitle("Level");
}

void LevelMeter::setAccentColour(juce::Colour colour) {
    if (std::exchange(accent_, colour) != colour)
        repaint();
}

int LevelMeter::barLength() const {
    const float db = juce::Decibels::gainToDecibels(level_, kFloorDb);
    const float part = juce::jlimit(0.0f, 1.0f, 1.0f - db / kFloorDb);
    return juce::roundToInt(
        part * static_cast<float>(direction_ == Direction::horizontal ? getWidth() : getHeight()));
}

void LevelMeter::addPeak(float peak) {
    level_ = juce::jmax(peak, level_ * kReleasePerUpdate);
    if (std::exchange(shownLength_, barLength()) != barLength())
        repaint();
}

juce::String LevelMeter::levelText() const {
    const float db = juce::Decibels::gainToDecibels(level_, kFloorDb);
    return db <= kFloorDb ? juce::String("silent") : juce::String(db, 1) + " dB";
}

void LevelMeter::paint(juce::Graphics& g) {
    auto area = getLocalBounds().toFloat().reduced(0.5f);
    const float radius = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;
    juce::Path shape;
    shape.addRoundedRectangle(area, radius);
    g.setColour(theme::groove);
    g.fillPath(shape);
    g.reduceClipRegion(shape);
    g.setColour(level_ >= kFullScale ? theme::bad : accent_);
    const auto length = static_cast<float>(shownLength_);
    g.fillRect(direction_ == Direction::horizontal ? area.removeFromLeft(length)
                                                   : area.removeFromBottom(length));
    g.setColour(theme::line);
    g.strokePath(shape, juce::PathStrokeType(1.0f));
}

std::unique_ptr<juce::AccessibilityHandler> LevelMeter::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::label, juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces{std::make_unique<LevelText>(*this)});
}

} // namespace octet
