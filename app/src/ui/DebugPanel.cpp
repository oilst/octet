#include "ui/DebugPanel.h"
#include "ui/Theme.h"
#include <algorithm>
#include <utility>

namespace octet {
namespace {

constexpr int kUpdatesPerSecond = 5;
constexpr int kRegisterButtons = 1; // the number of the radio group
constexpr int kRowHeight = 42;
constexpr int kMinimumListWidth = 220;
constexpr int kMaximumListWidth = 320;
constexpr int kCopyWidth = 56;
constexpr int kCopyAllWidth = 76;
constexpr int kMatchCountWidth = 64;
constexpr int kEmptyTextWidth = 420;
constexpr int kMaxShownCharacters = 300'000; // JUCE needs about one second for this text
const juce::KeyPress kFindKey('f', juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kPreviousKey(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier, 0);

juce::Colour colourOf(RequestState state) {
    switch (state) {
    case RequestState::working:
        return theme::busy;
    case RequestState::answer:
        return theme::good;
    case RequestState::error:
        return theme::bad;
    case RequestState::cancelled:
        return theme::warning;
    }
    return theme::text;
}

juce::String stateText(const LoggedRequest& request) {
    return readableText(name(request.state));
}

/// For example "Track 2, Write".
juce::String sourceText(const LoggedRequest& request) {
    return "Track " + juce::String(request.source.trackNumber) + ", " +
           readableText(name(request.source.step));
}

/// A usual text is much shorter. A hostile answer can have many megabytes, and must not stop the interface.
juce::String shownText(const juce::String& text) {
    if (text.length() <= kMaxShownCharacters)
        return text;
    return text.substring(0, kMaxShownCharacters) + "\n\n[The text continues. Copy gives the complete text.]";
}

} // namespace

/// JUCE gives a text that the user cannot change only the keys for Copy and Select all.
bool DebugPanel::TextView::keyPressed(const juce::KeyPress& key) {
    return juce::TextEditorKeyMapper<juce::TextEditor>::invokeKeyFunction(*this, key) ||
           TextEditor::keyPressed(key);
}

DebugPanel::DebugPanel(std::shared_ptr<RequestLog> log) : log_(std::move(log)) {
    setLookAndFeel(&lookAndFeel_);
    setOpaque(true);
    setTitle("Debug panel");
    setWantsKeyboardFocus(true);
    empty_.setText("GrooveLM shows the next requests to the model here. It keeps the last 50 requests until "
                   "you quit.");
    empty_.setColour(theme::dim);
    addChildComponent(empty_);
    addChildComponent(details_);
    list_.setTitle("Requests to the model");
    list_.setModel(this);
    list_.setRowHeight(kRowHeight);
    list_.setOutlineThickness(1);
    list_.setColour(juce::ListBox::backgroundColourId, theme::field);
    list_.setColour(juce::ListBox::outlineColourId, theme::line);
    list_.getViewport()->setScrollBarThickness(theme::scrollBarWidth);
    clear_.setTooltip("Removes all requests from this list. Requests that work stay.");
    clear_.onClick = [this] {
        log_->clear();
        refresh();
    };
    connectDetails();
    juce::Component* const parts[] = {&list_, &clear_,      &summary_, &text_,
                                      &find_, &matchCount_, &copy_,    &copyAll_};
    for (auto* part : parts)
        details_.addAndMakeVisible(part);
    for (auto& button : registers_)
        details_.addAndMakeVisible(button);
    setSize(kDefaultWidth, kDefaultHeight);
    refresh();
    startTimerHz(kUpdatesPerSecond);
}

DebugPanel::~DebugPanel() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void DebugPanel::connectDetails() {
    summary_.setColour(theme::dim);
    for (std::size_t i = 0; i < registers_.size(); ++i) {
        auto& button = registers_[i];
        button.setButtonText(nameOf(kDebugRegisters[i]));
        button.setRadioGroupId(kRegisterButtons, juce::dontSendNotification);
        button.onClick = [this, part = kDebugRegisters[i]] { openRegister(part); };
    }
    registers_.front().setToggleState(true, juce::dontSendNotification);

    text_.setMultiLine(true, true);
    text_.setReadOnly(true);
    text_.setTabKeyUsedAsCharacter(false);
    text_.setFont(theme::mono(theme::typeSmall));
    text_.setColour(juce::TextEditor::textColourId, theme::code);
    // JUCE draws it with half of this strength while the find field has the focus.
    text_.setColour(juce::TextEditor::highlightColourId, theme::accent.withAlpha(0.8f));
    text_.setScrollBarThickness(theme::scrollBarWidth);

    find_.setTitle("Find in the text");
    find_.setTooltip("Return goes to the next place, and Shift and Return go to the one before.");
    find_.setTextToShowWhenEmpty("Find", theme::dim);
    find_.setFont(theme::font(theme::typeBody));
    find_.setIndents(theme::spaceM, 0);
    find_.setJustification(juce::Justification::centredLeft);
    find_.onTextChange = [this] { find(); };
    find_.onReturnKey = [this] { moveMatch(1); };
    find_.onEscapeKey = [this] { text_.grabKeyboardFocus(); };
    matchCount_.setFont(theme::font(theme::typeSmall));
    matchCount_.setColour(juce::Label::textColourId, theme::dim);
    matchCount_.setBorderSize({});

    copy_.setTooltip("Copies the text of the open register.");
    copy_.onClick = [this] {
        if (const auto* request = selected())
            onCopy(textOf(*request, register_));
    };
    copyAll_.setTooltip("Copies the complete request and its answer as Markdown.");
    copyAll_.onClick = [this] { copyAll(); };
}

// --- the data ---

void DebugPanel::timerCallback() {
    if (isShowing())
        refresh();
}

/// If the newest request is selected, the selection follows the newest one.
void DebugPanel::refresh() {
    const auto revision = log_->revision();
    if (std::exchange(seenRevision_, revision) == revision) {
        const bool counts = std::any_of(entries_.begin(), entries_.end(), [](const auto& entry) {
            return entry->state == RequestState::working;
        });
        if (counts)
            list_.repaint();
        return;
    }
    const bool followsNewest = entries_.empty() || entries_.back()->number == selected_;
    entries_ = log_->entries();
    const auto before = selected_;
    if (!entries_.empty() && (followsNewest || selected() == nullptr))
        selected_ = entries_.back()->number;
    list_.updateContent();
    for (int row = 0; row < getNumRows(); ++row)
        if (requestAt(row).number == selected_)
            list_.selectRow(row, !followsNewest);
    list_.repaint();
    showParts();
    showRequest(selected_ != before);
}

const LoggedRequest* DebugPanel::selected() const {
    const auto place = std::find_if(entries_.begin(), entries_.end(),
                                    [&](const auto& entry) { return entry->number == selected_; });
    return place != entries_.end() ? place->get() : nullptr;
}

void DebugPanel::showParts() {
    const bool isEmpty = entries_.empty();
    empty_.setVisible(isEmpty);
    details_.setVisible(!isEmpty);
}

/// `isNew`: it is a different request, not only a new state of the same one.
void DebugPanel::showRequest(bool isNew) {
    const auto* request = selected();
    if (request == nullptr)
        return;
    summary_.setText(summaryText(*request));
    resized(); // a long name of a model needs a second line
    showText(isNew);
}

void DebugPanel::openRegister(DebugRegister part) {
    register_ = part;
    for (std::size_t i = 0; i < registers_.size(); ++i)
        registers_[i].setToggleState(kDebugRegisters[i] == part, juce::dontSendNotification);
    showText(true);
}

/// `isNew`: the text starts at its first line, or at the first place of the text in the find field.
void DebugPanel::showText(bool isNew) {
    const auto* request = selected();
    if (request == nullptr)
        return;
    const auto text = shownText(textOf(*request, register_));
    text_.setTitle(nameOf(register_) + " of the request, read-only");
    text_.setTextToShowWhenEmpty(request->state == RequestState::working
                                     ? "The model works. The answer is not here yet."
                                     : "There is no answer.",
                                 theme::dim);
    text_.repaint(); // JUCE does not draw the new text for the empty field by itself
    copy_.setEnabled(text.isNotEmpty());
    if (!isNew && text == text_.getText())
        return;
    text_.setText(text, juce::dontSendNotification);
    if (isNew)
        text_.setCaretPosition(0);
    matches_ = findText(text_.getText(), find_.getText());
    match_ = 0;
    showMatch();
}

void DebugPanel::copyAll() {
    if (const auto* request = selected())
        onCopy(markdownText(*request, log_->seconds(*request)));
}

// --- find ---

/// The first place at or after the start of the present selection. The selection thus stays at its place
/// while the user types more letters.
void DebugPanel::find() {
    matches_ = findText(text_.getText(), find_.getText());
    const int start = text_.getHighlightedRegion().getStart();
    const auto next = std::lower_bound(matches_.begin(), matches_.end(), start);
    match_ = next != matches_.end() ? static_cast<std::size_t>(next - matches_.begin()) : 0;
    showMatch();
}

void DebugPanel::moveMatch(int step) {
    if (matches_.empty())
        return;
    const auto count = static_cast<int>(matches_.size());
    match_ = static_cast<std::size_t>((static_cast<int>(match_) + step + count) % count);
    showMatch();
}

void DebugPanel::showMatch() {
    if (!matches_.empty())
        text_.setHighlightedRegion(
            juce::Range<int>::withStartAndLength(matches_[match_], find_.getText().length()));
    showMatchCount();
}

void DebugPanel::showMatchCount() {
    const auto count = matches_.empty() ? juce::String("Not found")
                                        : juce::String(match_ + 1) + " of " + juce::String(matches_.size());
    matchCount_.setText(find_.isEmpty() ? juce::String() : count, juce::dontSendNotification);
}

bool DebugPanel::keyPressed(const juce::KeyPress& key) {
    if (!details_.isVisible())
        return false;
    if (key == kFindKey) {
        find_.grabKeyboardFocus();
        find_.selectAll();
        return true;
    }
    if (key != kPreviousKey || !find_.hasKeyboardFocus(true))
        return false;
    moveMatch(-1);
    return true;
}

// --- the rows ---

void DebugPanel::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool isRowSelected) {
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto& request = requestAt(row);
    const juce::Rectangle<int> bounds(width, height);
    if (isRowSelected) {
        g.setColour(theme::line);
        g.fillRect(bounds);
    }
    auto area = bounds.reduced(theme::spaceM, theme::spaceS);
    auto top = area.removeFromTop(area.getHeight() / 2);
    g.setFont(theme::mono(theme::typeSmall));
    g.setColour(isRowSelected ? theme::code : theme::dim);
    g.drawText(timeText(request), top.removeFromLeft(62), juce::Justification::centredLeft, false);
    g.drawText(durationText(log_->seconds(request)), top.removeFromRight(56),
               juce::Justification::centredRight, false);
    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeSmall, true));
    g.drawText(sourceText(request), top, juce::Justification::centredLeft, true);
    g.setColour(colourOf(request.state));
    g.drawText(stateText(request), area.removeFromRight(62), juce::Justification::centredRight, false);
    g.setColour(isRowSelected ? theme::code : theme::dim);
    g.setFont(theme::font(theme::typeSmall));
    g.drawText(readableText(request.model), area, juce::Justification::centredLeft, true);
}

juce::String DebugPanel::getNameForRow(int row) {
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto& request = requestAt(row);
    return juce::StringArray{timeText(request), sourceText(request), readableText(request.model),
                             durationText(log_->seconds(request)), stateText(request)}
        .joinIntoString(", ");
}

/// The title of the track and the complete name of the model, because a row can cut it.
juce::String DebugPanel::getTooltipForRow(int row) {
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto& request = requestAt(row);
    const auto title = readableText(request.source.trackTitle);
    return (title.isEmpty() ? juce::String() : title + "\n") + readableText(request.model);
}

void DebugPanel::selectedRowsChanged(int row) {
    if (!juce::isPositiveAndBelow(row, getNumRows()) || requestAt(row).number == selected_)
        return;
    selected_ = requestAt(row).number;
    showRequest(true);
}

// --- layout ---

void DebugPanel::paint(juce::Graphics& g) {
    g.fillAll(theme::background);
}

/// Each button gets the width of its text and the same part of the rest, so no text is cut.
void DebugPanel::placeRegisters(juce::Rectangle<int> area) {
    const auto textWidth = [](juce::TextButton& button) {
        const auto font = button.getLookAndFeel().getTextButtonFont(button, theme::controlHeight);
        return juce::GlyphArrangement::getStringWidthInt(font, button.getButtonText());
    };
    const int count = static_cast<int>(registers_.size());
    int rest = area.getWidth() - (count - 1) * theme::spaceS;
    for (auto& button : registers_)
        rest -= textWidth(button);
    for (auto& button : registers_) {
        const bool isLast = &button == &registers_.back();
        button.setBounds(area.removeFromLeft(isLast ? area.getWidth() : textWidth(button) + rest / count));
        area.removeFromLeft(theme::spaceS);
    }
}

void DebugPanel::resized() {
    details_.setBounds(getLocalBounds());
    auto area = getLocalBounds().reduced(theme::spaceL);
    const int emptyWidth = juce::jmin(kEmptyTextWidth, area.getWidth());
    empty_.setBounds(area.withSizeKeepingCentre(emptyWidth, empty_.heightFor(emptyWidth)));

    const int listWidth = juce::jlimit(kMinimumListWidth, kMaximumListWidth, getWidth() * 36 / 100);
    auto left = area.removeFromLeft(listWidth);
    area.removeFromLeft(theme::spaceL);
    clear_.setBounds(left.removeFromBottom(theme::controlHeight));
    left.removeFromBottom(theme::spaceM);
    list_.setBounds(left);

    summary_.setBounds(area.removeFromTop(summary_.heightFor(area.getWidth())));
    area.removeFromTop(theme::spaceM);
    placeRegisters(area.removeFromTop(theme::controlHeight));
    area.removeFromTop(theme::spaceM);
    auto bottom = area.removeFromBottom(theme::controlHeight);
    area.removeFromBottom(theme::spaceM);
    text_.setBounds(area);
    copyAll_.setBounds(bottom.removeFromRight(kCopyAllWidth));
    bottom.removeFromRight(theme::spaceS);
    copy_.setBounds(bottom.removeFromRight(kCopyWidth));
    bottom.removeFromRight(theme::spaceM);
    matchCount_.setBounds(bottom.removeFromRight(kMatchCountWidth));
    bottom.removeFromRight(theme::spaceS);
    find_.setBounds(bottom);
}

} // namespace octet
