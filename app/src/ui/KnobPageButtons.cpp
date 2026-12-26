#include "ui/KnobPageButtons.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr int kPageButtons = 1; // the number of the radio group
constexpr float kMarkMargin = 3.0f;

} // namespace

// --- one button ---

KnobPageButtons::PageButton::PageButton(KnobPage ownPage)
    : Button(nameOf(ownPage)), page(ownPage), accent_(theme::accent) {
    setButtonText(nameOf(ownPage));
    setRadioGroupId(kPageButtons, juce::dontSendNotification); // the state "selected" for a screen reader
}

void KnobPageButtons::PageButton::setMarks(const KnobPageView& marks, const juce::String& trackName) {
    setTitle("Knob page " + nameOf(page) + ", " + trackName + describeMarks(marks));
    setTooltip(knobPageTooltip(page, marks));
    if (std::exchange(marks_, marks) != marks)
        repaint();
}

void KnobPageButtons::PageButton::setAccentColour(juce::Colour colour) {
    if (std::exchange(accent_, colour) != colour)
        repaint();
}

/// The marks have their own place at the right side, so they never touch the name in the middle.
void KnobPageButtons::PageButton::paintButton(juce::Graphics& g, bool isOver, bool isDown) {
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    const bool isShown = getToggleState();
    const float brighter = isDown ? 0.25f : isOver ? 0.12f : 0.0f;
    if (isShown || brighter > 0.0f) {
        g.setColour((isShown ? accent_ : theme::panel).brighter(brighter));
        g.fillRoundedRectangle(area, theme::radiusM);
    }
    g.setColour(isShown ? accent_ : theme::line.brighter(0.2f));
    g.drawRoundedRectangle(area, theme::radiusM, 1.0f);
    const auto colour = isShown ? theme::onLight : theme::text;
    g.setColour(colour);
    g.setFont(theme::font(theme::typeSmall, true));
    g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    auto marks = area.reduced(0.0f, kMarkMargin);
    marks.removeFromRight(kMarkMargin);
    drawKnobPageMarks(g, marks.removeFromRight(static_cast<float>(kKnobPageMarkWidth)), marks_, colour);
    drawFocus(g, *this, theme::radiusM, isShown ? FocusGround::lightFill : FocusGround::dark);
}

// --- the row ---

KnobPageButtons::KnobPageButtons() {
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        buttons_[i] = std::make_unique<PageButton>(kKnobPages[i]);
        buttons_[i]->onClick = [this, page = kKnobPages[i]] {
            if (onPage)
                onPage(page);
        };
        addChildComponent(*buttons_[i]);
    }
    makeSectionTitle(title_, "Sound");
    makeSectionTitle(count_, juce::String(kOldKnobCount) + " knobs");
    count_.setJustificationType(juce::Justification::centredRight);
    for (auto* label : {&title_, &count_}) {
        label->setInterceptsMouseClicks(false, false); // the tooltip is on the row
        addAndMakeVisible(label);
    }
    showNoPages(false);
}

void KnobPageButtons::setAccentColour(juce::Colour colour) {
    for (auto& button : buttons_)
        button->setAccentColour(colour);
}

void KnobPageButtons::showPages(KnobPage shown, const KnobPageViews& views, const juce::String& trackName) {
    setTooltip({});
    title_.setVisible(false);
    count_.setVisible(false);
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        buttons_[i]->setMarks(views[i], trackName);
        buttons_[i]->setToggleState(buttons_[i]->page == shown, juce::dontSendNotification);
        buttons_[i]->setVisible(true);
    }
}

void KnobPageButtons::showNoPages(bool hasSound) {
    setTooltip(hasSound ? "This sound has 4 knobs. A new or an adapted sound has 16." : "");
    title_.setVisible(true);
    count_.setVisible(hasSound);
    if (focusedPage() && onFocusLost)
        onFocusLost();
    for (auto& button : buttons_)
        button->setVisible(false);
}

std::optional<KnobPage> KnobPageButtons::focusedPage() const {
    for (const auto& button : buttons_)
        if (button->hasKeyboardFocus(false))
            return button->page;
    return std::nullopt;
}

void KnobPageButtons::focusPage(KnobPage page) {
    buttons_[static_cast<std::size_t>(page)]->grabKeyboardFocus();
}

void KnobPageButtons::resized() {
    auto area = getLocalBounds();
    const int numButtons = static_cast<int>(buttons_.size());
    const int width = (area.getWidth() - (numButtons - 1) * theme::spaceS) / numButtons;
    for (auto& button : buttons_) {
        button->setBounds(area.removeFromLeft(width));
        area.removeFromLeft(theme::spaceS);
    }
    title_.setBounds(getLocalBounds().removeFromLeft(getWidth() / 2));
    count_.setBounds(getLocalBounds().withTrimmedLeft(getWidth() / 2));
}

} // namespace octet
