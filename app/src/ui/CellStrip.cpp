#include "ui/CellStrip.h"
#include "ui/KnobPageText.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"
#include <algorithm>

namespace octet {
namespace {

/// A screen reader reads the title. The title has the state of the cell that the keyboard selected.
class CursorHandler final : public juce::AccessibilityHandler {
public:
    CursorHandler(juce::Component& component, std::function<juce::String()> describe,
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

std::unique_ptr<juce::AccessibilityHandler> makeCursorHandler(juce::Component& component,
                                                              std::function<juce::String()> describe,
                                                              std::function<void()> press) {
    return std::make_unique<CursorHandler>(component, std::move(describe), std::move(press));
}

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

int CellStrip::cellAt(int x) const {
    return juce::jlimit(0, numCells_ - 1, x * numCells_ / std::max(1, getWidth()));
}

void CellStrip::announceCell() {
    if (auto* handler = getAccessibilityHandler(); handler != nullptr && hasKeyboardFocus(false))
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
}

void CellStrip::paint(juce::Graphics& g) {
    for (int cell = 0; cell < numCells_; ++cell)
        paintCell(g, cell, cellArea(cell).toFloat().reduced(1.0f, 0.0f));
    if (hasKeyboardFocus(false))
        drawFocusFrame(g, cellArea(cursor_).toFloat(), theme::radiusS, 1.5f,
                       isFilled(cursor_) ? FocusGround::lightFill : FocusGround::dark);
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
    moveCursor(cellAt(event.x));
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
    return makeCursorHandler(
        *this, [this] { return describeCell(cursor_); },
        [this] {
            if (onCell)
                onCell(cursor_);
        });
}

// --- steps ---

void drawAfterEnd(juce::Graphics& g, juce::Rectangle<float> area) {
    g.setColour(theme::dim.withAlpha(kAfterEndAlpha));
    g.drawLine({area.getBottomLeft(), area.getTopRight()}, 1.0f);
}

void drawEndLine(juce::Graphics& g, juce::Rectangle<float> area) {
    g.setColour(theme::dim);
    g.fillRect(area.withWidth(2.5f));
}

StepStrip::StepStrip() {
    setNumCells(kStepsPerBar);
    setTooltip("The steps of the shown page. Click a step with a note to switch it off or on.");
}

void StepStrip::setSteps(const std::vector<StepView>& allSteps, int playedSteps, int page,
                         int playingStep) {
    std::array<StepView, kStepsPerBar> steps{};
    const auto first = static_cast<std::size_t>(page * kStepsPerBar);
    for (std::size_t i = 0; i < steps.size() && first + i < allSteps.size(); ++i)
        steps[i] = allSteps[first + i];
    const bool samePattern = steps == steps_ && page == page_ && playedSteps == playedSteps_;
    if (samePattern && playingStep == playingStep_)
        return;

    const int oldStep = std::exchange(playingStep_, playingStep);
    steps_ = steps;
    playedSteps_ = playedSteps;
    page_ = page;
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
    const bool isAfterEnd = cell >= firstAfterEnd();
    const auto colour = accentColour().withMultipliedAlpha(isAfterEnd ? kAfterEndAlpha : 1.0f);
    const float full = area.getHeight();
    const float height = step.velocity > 0.0f ? full * (0.2f + 0.8f * step.velocity) : 3.0f;
    const auto bar = area.withTop(area.getBottom() - height);
    if (step.velocity <= 0.0f) {
        g.setColour(colour.withMultipliedAlpha(cell % kBeatsPerBar == 0 ? 0.4f : 0.22f));
        g.fillRoundedRectangle(bar, 1.0f);
    } else if (step.muted) {
        g.setColour(colour);
        g.drawRoundedRectangle(bar.reduced(0.5f), 1.5f, 1.0f);
    } else {
        g.setColour(colour);
        g.fillRoundedRectangle(bar, 1.5f);
    }
    if (isAfterEnd)
        drawAfterEnd(g, area);
    if (cell == firstAfterEnd())
        drawEndLine(g, area);
    if (cell == playingStep_) {
        g.setColour(theme::text);
        g.drawRoundedRectangle(area.reduced(0.5f), 2.0f, 1.0f);
    }
}

juce::String StepStrip::describeCell(int cell) const {
    const auto& step = steps_[static_cast<std::size_t>(cell)];
    auto text = "step " + juce::String(cell + 1) + " of page " + juce::String(page_ + 1);
    text << (step.velocity <= 0.0f ? ", no note" : step.muted ? ", note off" : ", note on");
    return text + (cell >= firstAfterEnd() ? ", after the end of the track" : "");
}

// --- pages ---

BarStrip::BarStrip() {
    setTooltip(
        "The pages of the track. Click a page to show it. Click it again to follow the playing page.");
}

void BarStrip::setPages(int count, int shownPage, int playingPage) {
    if (count == numCells() && shownPage == shownPage_ && playingPage == playingPage_)
        return;
    setNumCells(count);
    shownPage_ = shownPage;
    playingPage_ = playingPage;
    repaint();
}

void BarStrip::paintCell(juce::Graphics& g, int cell, juce::Rectangle<float> area) const {
    const auto bar = area.withSizeKeepingCentre(area.getWidth() - 2.0f, juce::jmin(6.0f, area.getHeight()));
    g.setColour(accentColour().withAlpha(isShown(cell) ? 1.0f : 0.25f));
    g.fillRoundedRectangle(bar, theme::radiusS);
    if (isPlaying(cell)) {
        g.setColour(theme::text);
        g.drawRoundedRectangle(bar.reduced(0.5f), theme::radiusS, 1.0f);
    }
}

juce::String BarStrip::describeCell(int cell) const {
    return "page " + juce::String(cell + 1) + " of " + juce::String(numCells()) +
           (isShown(cell) ? ", shown" : "") + (isPlaying(cell) ? ", plays" : "");
}

// --- knob pages ---

namespace {

constexpr float kSmallestNameScale = 0.9f;

juce::Font knobPageFont() {
    return theme::font(theme::typeTiny, true);
}

/// The place in the outline of a cell. The marks have the right side of it, and the name has the rest.
juce::Rectangle<float> insideOf(juce::Rectangle<float> cell) {
    return cell.reduced(1.0f);
}

} // namespace

KnobPageStrip::KnobPageStrip() {
    setNumCells(static_cast<int>(kKnobPages.size()));
}

void KnobPageStrip::setPages(KnobPage shown, const KnobPageViews& pages) {
    if (shown == shown_ && pages == pages_)
        return;
    const auto before = describeCell(cursor());
    const bool isNewPage = std::exchange(shown_, shown) != shown;
    pages_ = pages;
    repaint();
    if (isNewPage)
        moveCursor(static_cast<int>(shown));
    else if (describeCell(cursor()) != before)
        announceCell();
}

bool KnobPageStrip::hasFullNames() const {
    const auto inside = insideOf(cellArea(0).toFloat().reduced(1.0f, 0.0f));
    const float width = inside.getWidth() - static_cast<float>(kKnobPageMarkWidth);
    return std::all_of(kKnobPages.begin(), kKnobPages.end(), [width](KnobPage page) {
        return juce::GlyphArrangement::getStringWidth(knobPageFont(), nameOf(page)) * kSmallestNameScale <=
               width;
    });
}

juce::String KnobPageStrip::getTooltip() {
    return tooltipOf(cellAt(getMouseXYRelative().x));
}

juce::String KnobPageStrip::tooltipOf(int cell) const {
    const auto index = static_cast<std::size_t>(cell);
    return knobPageTooltip(kKnobPages[index], pages_[index]);
}

void KnobPageStrip::paintCell(juce::Graphics& g, int cell, juce::Rectangle<float> area) const {
    const auto index = static_cast<std::size_t>(cell);
    const auto page = kKnobPages[index];
    const bool isShown = page == shown_;
    if (isShown) {
        g.setColour(accentColour());
        g.fillRoundedRectangle(area, theme::radiusS);
    } else {
        g.setColour(theme::line.brighter(0.2f));
        g.drawRoundedRectangle(area.reduced(0.5f), theme::radiusS, 1.0f);
    }
    const auto colour = isShown ? theme::onLight : theme::text;
    auto name = insideOf(area);
    drawKnobPageMarks(g, name.removeFromRight(static_cast<float>(kKnobPageMarkWidth)), pages_[index], colour);
    g.setColour(colour);
    g.setFont(knobPageFont());
    g.drawFittedText(hasFullNames() ? nameOf(page) : shortNameOf(page), name.toNearestInt(),
                     juce::Justification::centred, 1, kSmallestNameScale);
}

juce::String KnobPageStrip::describeCell(int cell) const {
    const auto index = static_cast<std::size_t>(cell);
    const auto page = kKnobPages[index];
    return nameOf(page) + (page == shown_ ? ", shown" : "") + describeMarks(pages_[index]);
}

} // namespace octet
