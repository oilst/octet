#include "CompanionView.h"
#include "BrandMark.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr int kMargin = 24;
constexpr int kGap = 16; // between two sections
constexpr int kMarkSize = 34;
constexpr int kRowHeight = 30;
constexpr int kLabelWidth = 104;
constexpr int kPanelPadding = 14;
constexpr int kButtonHeight = 32;
constexpr int kCheckWidth = 124;
constexpr int kQuitWidth = 84;
constexpr float kDotSize = 8.0f;

juce::Colour colourOf(Tone tone) {
    switch (tone) {
    case Tone::good:
        return theme::good;
    case Tone::busy:
        return theme::busy;
    case Tone::warning:
        return theme::warning;
    case Tone::bad:
        return theme::bad;
    case Tone::neutral:
        return theme::dim;
    }
    return theme::dim;
}

std::unique_ptr<juce::AccessibilityHandler> makeTextHandler(juce::Component& component) {
    return std::make_unique<juce::AccessibilityHandler>(component, juce::AccessibilityRole::staticText);
}

void drawPanel(juce::Graphics& g, juce::Rectangle<int> area, juce::Colour fill, juce::Colour line) {
    const auto shape = area.toFloat().reduced(0.5f);
    g.setColour(fill);
    g.fillRoundedRectangle(shape, theme::radiusL);
    g.setColour(line);
    g.drawRoundedRectangle(shape, theme::radiusL, 1.0f);
}

} // namespace

// --- TextBlock ---

TextBlock::TextBlock(juce::Font font, juce::Colour colour) : font_(std::move(font)), colour_(colour) {
    setInterceptsMouseClicks(false, false);
}

void TextBlock::setText(const juce::String& text) {
    if (text == text_.getText())
        return;
    text_ = {};
    text_.append(text, font_, colour_);
    text_.setLineSpacing(2.0f);
    setTitle(text); // the name for a screen reader
    repaint();
}

juce::TextLayout TextBlock::layout(int width) const {
    juce::TextLayout result;
    result.createLayout(text_, static_cast<float>(width));
    return result;
}

int TextBlock::heightFor(int width) const {
    return juce::roundToInt(std::ceil(layout(width).getHeight()));
}

void TextBlock::paint(juce::Graphics& g) {
    layout(getWidth()).draw(g, getLocalBounds().toFloat());
}

std::unique_ptr<juce::AccessibilityHandler> TextBlock::createAccessibilityHandler() {
    return makeTextHandler(*this);
}

// --- StatusRow ---

void StatusRow::setLine(const StatusLine& line) {
    if (line == line_)
        return;
    line_ = line;
    setTitle(line.label + ": " + line.value);
    repaint();
}

void StatusRow::paint(juce::Graphics& g) {
    auto area = getLocalBounds();
    g.setFont(theme::font(theme::typeBody));
    g.setColour(theme::dim);
    g.drawText(line_.label, area.removeFromLeft(kLabelWidth), juce::Justification::centredLeft, true);
    const auto dot = area.removeFromLeft(18).toFloat();
    g.setColour(colourOf(line_.tone));
    g.fillEllipse(juce::Rectangle<float>(kDotSize, kDotSize)
                      .withCentre({dot.getX() + kDotSize * 0.5f, dot.getCentreY()}));
    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeBody, true));
    g.drawFittedText(line_.value, area, juce::Justification::centredLeft, 1, 0.85f);
}

std::unique_ptr<juce::AccessibilityHandler> StatusRow::createAccessibilityHandler() {
    return makeTextHandler(*this);
}

// --- CompanionView ---

CompanionView::CompanionView()
    : title_(theme::font(theme::typeBrand, true), theme::text),
      introduction_(theme::font(theme::typeBody), theme::text),
      noticeTitle_(theme::font(theme::typeTitle, true), theme::text),
      notice_(theme::font(theme::typeBody), theme::text),
      privacyTitle_(theme::font(theme::typeBody, true), theme::text),
      privacy_(theme::font(theme::typeSmall), theme::dim),
      closeNote_(theme::font(theme::typeSmall), theme::dim) {
    title_.setText("GrooveLM Companion");
    introduction_.setText(
        "GrooveLM Companion connects GrooveLM to the AI tool that is installed on this computer. When you "
        "generate a track, it starts the tool and gives the answer to GrooveLM.");
    privacyTitle_.setText("Your data");
    privacy_.setText("GrooveLM Companion sends the text that GrooveLM gives it to the installed tool. If you "
                     "add an audio file "
                     "in GrooveLM and permit the upload, it also sends this audio. The tool sends both to "
                     "its provider with "
                     "your account, and it can keep a copy on this computer. GrooveLM Companion accepts "
                     "requests only from "
                     "programs that run on this computer with your user name.");
    closeNote_.setText("If you close this window, GrooveLM Companion continues in the menu bar.");
    addAndMakeVisible(title_);
    addAndMakeVisible(introduction_);
    for (StatusRow& row : rows_)
        addAndMakeVisible(row);
    addChildComponent(noticeTitle_);
    addChildComponent(notice_);
    for (juce::Component* component :
         {static_cast<juce::Component*>(&checkButton_), static_cast<juce::Component*>(&quitButton_),
          static_cast<juce::Component*>(&privacyTitle_), static_cast<juce::Component*>(&privacy_),
          static_cast<juce::Component*>(&closeNote_)})
        addAndMakeVisible(component);
    checkButton_.setDescription(
        "Starts the server if it does not run, and looks for the tool and its sign-in");
    quitButton_.setDescription("Stops all requests and closes GrooveLM Companion");
    checkButton_.onClick = [this] { juce::NullCheckedInvocation::invoke(onCheck); };
    quitButton_.onClick = [this] { juce::NullCheckedInvocation::invoke(onQuit); };
    setSize(kWidth, preferredHeight());
}

void CompanionView::setState(const CompanionState& state) {
    // The button stays on, because a button that is off loses the keyboard focus.
    checkButton_.setButtonText(state.isChecking ? "Checks..." : "Check again");
    const CompanionText text = describe(state);
    if (text == shown_)
        return;
    if (text.summary != shown_.summary && !shown_.summary.empty())
        juce::AccessibilityHandler::postAnnouncement(
            text.summary, juce::AccessibilityHandler::AnnouncementPriority::medium);
    shown_ = text;
    jassert(text.lines.size() == rows_.size());
    for (std::size_t i = 0; i < rows_.size() && i < text.lines.size(); ++i)
        rows_[i].setLine(text.lines[i]);
    noticeTitle_.setText(text.noticeTitle);
    notice_.setText(text.notice);
    noticeTitle_.setVisible(!text.notice.empty());
    notice_.setVisible(!text.notice.empty());
    if (preferredHeight() != getHeight())
        juce::NullCheckedInvocation::invoke(onHeightChanged);
    resized(); // also with the same height, the areas can change
    repaint();
}

int CompanionView::preferredHeight() const {
    return const_cast<CompanionView*>(this)->place(false);
}

int CompanionView::place(bool apply) {
    const int width = kWidth - 2 * kMargin;
    int y = kMargin;
    const auto put = [&](juce::Component& component, int x, int w, int h) {
        if (apply)
            component.setBounds(x, y, w, h);
    };
    const auto putText = [&](TextBlock& text, int x, int w) {
        const int height = text.heightFor(w);
        put(text, x, w, height);
        y += height;
    };

    const int titleX = kMargin + kMarkSize + theme::spaceL;
    const int titleHeight = title_.heightFor(width);
    if (apply) {
        markArea_ = {kMargin, y, kMarkSize, kMarkSize};
        title_.setBounds(titleX, y + (kMarkSize - titleHeight) / 2, kWidth - kMargin - titleX, titleHeight);
    }
    y += kMarkSize + kGap;
    putText(introduction_, kMargin, width);
    y += kGap;

    const int statusTop = y;
    y += theme::spaceS;
    for (StatusRow& row : rows_) {
        put(row, kMargin + kPanelPadding, width - 2 * kPanelPadding, kRowHeight);
        y += kRowHeight;
    }
    y += theme::spaceS;
    if (apply)
        statusArea_ = {kMargin, statusTop, width, y - statusTop};

    if (!shown_.notice.empty()) {
        y += theme::spaceL;
        const int noticeTop = y;
        y += kPanelPadding - 2;
        putText(noticeTitle_, kMargin + kPanelPadding, width - 2 * kPanelPadding);
        y += theme::spaceS;
        putText(notice_, kMargin + kPanelPadding, width - 2 * kPanelPadding);
        y += kPanelPadding - 2;
        if (apply)
            noticeArea_ = {kMargin, noticeTop, width, y - noticeTop};
    }
    y += kGap;

    put(checkButton_, kMargin, kCheckWidth, kButtonHeight);
    put(quitButton_, kMargin + kCheckWidth + theme::spaceM, kQuitWidth, kButtonHeight);
    y += kButtonHeight + kGap + theme::spaceS;

    putText(privacyTitle_, kMargin, width);
    y += theme::spaceS;
    putText(privacy_, kMargin, width);
    y += theme::spaceL;
    putText(closeNote_, kMargin, width);
    return y + kMargin - theme::spaceS;
}

void CompanionView::resized() {
    place(true);
}

void CompanionView::paint(juce::Graphics& g) {
    g.fillAll(theme::background);
    drawBrandMark(g, markArea_.toFloat(), [](int dot) { return theme::slotColour(dot); });
    drawPanel(g, statusArea_, theme::panel, theme::line);
    g.setColour(theme::line.withAlpha(0.6f));
    for (std::size_t i = 1; i < rows_.size(); ++i)
        g.fillRect(rows_[i].getBounds().withHeight(1));
    if (!shown_.notice.empty()) {
        const bool isError = shown_.tone == Tone::bad;
        drawPanel(g, noticeArea_, isError ? theme::errorFill : theme::infoFill,
                  isError ? theme::errorLine : theme::infoLine);
    }
}

} // namespace octet
