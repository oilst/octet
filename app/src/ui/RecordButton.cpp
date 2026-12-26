#include "ui/RecordButton.h"
#include "ui/Theme.h"

namespace octet {
namespace {

using State = RecordingView::State;

constexpr float kShapeSize = 10.0f;
constexpr float kShapeStroke = 1.5f;
constexpr int kMargin = 6;

struct Look {
    bool isSquare = false;
    bool isFilled = false;
    juce::String text;
    juce::String title;
};

Look lookOf(const RecordingView& view) {
    switch (view.state) {
    case State::ready:
        break;
    case State::waiting:
        return {false, false, "Waits", "The recording starts at the next bar. Press to cancel."};
    case State::recording:
        return {true, true, "Bar " + juce::String(view.bar),
                "GrooveLM records. Press to end at the next bar."};
    case State::ending:
        return {true, false, "Ends", "The recording ends at the next bar."};
    case State::saving:
        return {true, false, "Saves", "GrooveLM completes the file."};
    }
    return {false, true, "Record", "Record full bars to a WAV file"};
}

void drawShape(juce::Graphics& g, juce::Rectangle<float> area, const Look& look) {
    juce::Path shape;
    if (look.isSquare)
        shape.addRectangle(area);
    else
        shape.addEllipse(area);
    if (look.isFilled)
        g.fillPath(shape);
    else
        g.strokePath(shape, juce::PathStrokeType(kShapeStroke));
}

} // namespace

RecordButton::RecordButton() : Button("record") {
    showState();
}

void RecordButton::setView(const RecordingView& view) {
    if (std::exchange(view_, view) != view)
        showState();
}

void RecordButton::showState() {
    const auto look = lookOf(view_);
    setButtonText(look.text);
    setTitle(look.title);
    setTooltip(look.title);
    repaint();
}

void RecordButton::paintButton(juce::Graphics& g, bool isOver, bool isDown) {
    getLookAndFeel().drawButtonBackground(g, *this, theme::button, isOver, isDown);
    const auto look = lookOf(view_);
    const bool isNarrow = getWidth() < kWidth;
    const auto text = !isNarrow                           ? look.text
                      : view_.state == State::recording ? juce::String(view_.bar)
                                                          : juce::String();
    const auto font = theme::font(theme::typeBody, true);
    const int space = text.isEmpty() ? 0 : theme::spaceS + (isNarrow ? 0 : theme::spaceXs);
    const int shapeWidth = juce::roundToInt(kShapeSize);
    const int textWidth = juce::jmin(juce::GlyphArrangement::getStringWidthInt(font, text) + 1,
                                     getWidth() - 2 * kMargin - shapeWidth - space);

    auto area = getLocalBounds().withSizeKeepingCentre(shapeWidth + space + textWidth, getHeight());
    g.setColour(theme::bad);
    const auto shapeArea = area.removeFromLeft(shapeWidth).toFloat();
    drawShape(g, shapeArea.withSizeKeepingCentre(kShapeSize, kShapeSize), look);
    area.removeFromLeft(space);
    g.setColour(theme::text);
    g.setFont(font);
    g.drawFittedText(text, area, juce::Justification::centredLeft, 1, 0.7f);
}

} // namespace octet
