#include "ui/CellStrip.h"
#include "ui/Theme.h"
#include <algorithm>

namespace octet {
namespace {

/// A screen reader reads the title. The title has the state of the cell that the keyboard selected.
class StripHandler final : public juce::AccessibilityHandler {
public:
    StripHandler(juce::Component& component, std::function<juce::String()> describe,
                 std::function<void()> press)
        : AccessibilityHandler(
              component, juce::AccessibilityRole::button,
              juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press, std::move(press))),
          describe_(std::move(describe)) {}
    juce::String getTitle() const override { return getComponent().getTitle() + ", " + describe_(); }

private:
    std::function<juce::String()> describe_;
};

} // namespace

CellStrip::CellStrip() : accent_(theme::accent) {
    setWantsKeyboardFocus(true);
}

void CellStrip::setAccentColour(juce::Colour colour) {
    if (std::exchange(accent_, colour) != colour)
        repaint();
}

void CellStrip::setNumCells(int count) {
    if (std::exchange(numCells_, std::max(1, count)) == count)
        return;
    cursor_ = std::min(cursor_, numCells_ - 1);
    repaint();
}

juce::Rectangle<int> CellStrip::cellArea(int cell) const {
    const int left = cell * getWidth() / numCells_;
    const int right = (cell + 1) * getWidth() / numCells_;
    return {left, 0, right - left, getHeight()};
}

void CellStrip::announceCell() {
    if (auto* handler = getAccessibilityHandler(); handler != nullptr && hasKeyboardFocus(false))
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
}

void CellStrip::paint(juce::Graphics& g) {
    for (int cell = 0; cell < numCells_; ++cell)
        paintCell(g, cell, cellArea(cell).toFloat().reduced(1.0f, 0.0f));
    if (hasKeyboardFocus(false)) {
        g.setColour(theme::accent);
        g.drawRoundedRectangle(cellArea(cursor_).toFloat().reduced(0.75f), theme::radiusS, 1.5f);
    }
}

void CellStrip::moveCursor(int cell) {
    cursor_ = juce::jlimit(0, numCells_ - 1, cell);
    repaint();
    announceCell();
}

void CellStrip::focusGained(FocusChangeType) {
    repaint();
}

void CellStrip::mouseUp(const juce::MouseEvent& event) {
    if (!isEnabled() || event.mods.isPopupMenu() || !getLocalBounds().contains(event.getPosition()))
        return;
    moveCursor(event.x * numCells_ / std::max(1, getWidth()));
    if (onCell)
        onCell(cursor_);
}

bool CellStrip::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (key.isKeyCode(juce::KeyPress::leftKey))
        moveCursor(cursor_ - 1);
    else if (key.isKeyCode(juce::KeyPress::rightKey))
        moveCursor(cursor_ + 1);
    else if (key.isKeyCode(juce::KeyPress::returnKey) && onCell)
        onCell(cursor_);
    else
        return false;
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> CellStrip::createAccessibilityHandler() {
    return std::make_unique<StripHandler>(
        *this, [this] { return describeCell(cursor_); },
        [this] {
            if (onCell)
                onCell(cursor_);
        });
}

// --- steps ---

StepStrip::StepStrip() {
    setNumCells(kStepsPerBar);
    setTooltip("The steps of the shown bar. Click a step to switch it off or on.");
}

void StepStrip::setSteps(const std::vector<StepView>& loop, int bar, int playingStep) {
    std::array<StepView, kStepsPerBar> steps{};
    const auto first = static_cast<std::size_t>(bar * kStepsPerBar);
    for (std::size_t i = 0; i < steps.size() && first + i < loop.size(); ++i)
        steps[i] = loop[first + i];
    if (steps == steps_ && bar == bar_ && playingStep == playingStep_)
        return;

    const bool samePattern = steps == steps_ && bar == bar_;
    const int oldStep = std::exchange(playingStep_, playingStep);
    steps_ = steps;
    bar_ = bar;
    if (samePattern) {
        for (const int step : {oldStep, playingStep})
            if (step >= 0)
                repaint(cellArea(step));
        return;
    }
    repaint();
    announceCell();
}

void StepStrip::paintCell(juce::Graphics& g, int cell, juce::Rectangle<float> area) const {
    const auto& step = steps_[static_cast<std::size_t>(cell)];
    const float full = area.getHeight();
    const float height = step.velocity > 0.0f ? full * (0.2f + 0.8f * step.velocity) : 3.0f;
    const auto bar = area.withTop(area.getBottom() - height);
    if (step.velocity <= 0.0f) {
        g.setColour(accentColour().withAlpha(cell % kBeatsPerBar == 0 ? 0.4f : 0.22f));
        g.fillRoundedRectangle(bar, 1.0f);
    } else if (step.muted) {
        g.setColour(accentColour());
        g.drawRoundedRectangle(bar.reduced(0.5f), 1.5f, 1.0f);
    } else {
        g.setColour(accentColour());
        g.fillRoundedRectangle(bar, 1.5f);
    }
    if (cell == playingStep_) {
        g.setColour(theme::text);
        g.drawRoundedRectangle(area.reduced(0.5f), 2.0f, 1.0f);
    }
}

juce::String StepStrip::describeCell(int cell) const {
    const auto& step = steps_[static_cast<std::size_t>(cell)];
    const auto position = "step " + juce::String(cell + 1) + " of bar " + juce::String(bar_ + 1);
    if (step.velocity <= 0.0f)
        return position + ", no note";
    return position + (step.muted ? ", note off" : ", note on");
}

// --- bars ---

BarStrip::BarStrip() {
    setTooltip("The bars of the loop. Click a bar to show it. Click it again to follow the playing bar.");
}

void BarStrip::setBars(int count, int shownBar, int playingBar) {
    if (count == numCells() && shownBar == shownBar_ && playingBar == playingBar_)
        return;
    setNumCells(count);
    shownBar_ = shownBar;
    playingBar_ = playingBar;
    repaint();
}

void BarStrip::paintCell(juce::Graphics& g, int cell, juce::Rectangle<float> area) const {
    const auto bar = area.withSizeKeepingCentre(area.getWidth() - 2.0f, juce::jmin(6.0f, area.getHeight()));
    g.setColour(accentColour().withAlpha(cell == shownBar_ ? 1.0f : 0.25f));
    g.fillRoundedRectangle(bar, theme::radiusS);
    if (cell == playingBar_) {
        g.setColour(theme::text);
        g.drawRoundedRectangle(bar.reduced(0.5f), theme::radiusS, 1.0f);
    }
}

juce::String BarStrip::describeCell(int cell) const {
    return "bar " + juce::String(cell + 1) + " of " + juce::String(numCells()) +
           (cell == shownBar_ ? ", shown" : "") + (cell == playingBar_ ? ", plays" : "");
}

} // namespace octet
