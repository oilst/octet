#include "ui/StepSequencer.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/StepText.h"
#include "ui/Theme.h"
#include <algorithm>

namespace octet {
namespace {

// The heights of the forms. Each depends on the height of the area for the pads and the sequencer.
constexpr int kHiddenHeight = 20;
constexpr int kCompactHeight = 76;
constexpr int kNormalHeight = 112;
constexpr int kLargeHeight = 146;
constexpr int kNormalArea = 510;
constexpr int kLargeArea = 900;

// The widths of the head. They are the same in all forms.
constexpr int kNumberWidth = 20;
constexpr int kPagesWidth = 112;
constexpr int kUsualPages = kBarChoices.back(); // more pages, from an old session, are narrower
constexpr int kFollowWidth = 52;
constexpr int kPlayedStepsWidth = 38;
constexpr int kSlashWidth = 8;
constexpr int kAllStepsWidth = 58;
constexpr int kResetWidth = 84;
constexpr int kHideWidth = 44;
constexpr int kShowWidth = 120;

constexpr float kFrameWidth = 2.0f;
constexpr float kTriangleHeight = 7.0f; // of the selected step, with the frame
constexpr float kFlatHeight = 3.0f; // of an empty step
constexpr float kMarkRowHeight = 10.0f;
constexpr float kDiamondSize = 7.0f;
constexpr float kDraggedAlpha = 0.4f;

/// Gives the area of the number.
juce::Rectangle<float> drawNoteCount(juce::Graphics& g, juce::Point<float> topLeft, int count) {
    const auto text = juce::String(count);
    const auto font = theme::font(theme::typeTiny, true);
    const auto area = juce::Rectangle<float>(juce::GlyphArrangement::getStringWidth(font, text) + 3.0f, 11.0f)
                          .withPosition(topLeft);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(area, 2.0f);
    g.setColour(theme::text);
    g.setFont(font);
    g.drawText(text, area, juce::Justification::centred, false);
    return area;
}

void drawShiftArrow(juce::Graphics& g, juce::Rectangle<float> area, bool isRight) {
    const auto middle = area.withSizeKeepingCentre(6.0f, 6.0f);
    const auto tip = isRight ? middle.getRight() : middle.getX();
    const auto end = isRight ? middle.getX() : middle.getRight();
    juce::Path arrow;
    arrow.addArrow({end, middle.getCentreY(), tip, middle.getCentreY()}, 1.4f, 5.0f, 3.5f);
    g.fillPath(arrow);
}

/// R: retrig. ?: condition. An arrow: shift.
void drawMarks(juce::Graphics& g, juce::Rectangle<float> area, const StepSettings& settings) {
    const float width = area.getWidth() / 3.0f;
    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeTiny, true));
    const auto left = area.removeFromLeft(width);
    const auto middle = area.removeFromLeft(width);
    if (settings.retrig)
        g.drawText("R", left, juce::Justification::centred, false);
    if (settings.condition)
        g.drawText("?", middle, juce::Justification::centred, false);
    if (settings.shift != 0.0)
        drawShiftArrow(g, area, settings.shift > 0.0);
}

void drawSelection(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) {
    g.setColour(colour);
    g.drawRoundedRectangle(area.reduced(kFrameWidth * 0.5f), theme::radiusS, kFrameWidth);
    juce::Path triangle;
    const juce::Point<float> bottom(area.getCentreX(), area.getBottom());
    triangle.addTriangle(bottom.translated(-kTriangleHeight, 0.0f), bottom.translated(kTriangleHeight, 0.0f),
                         bottom.translated(0.0f, -kTriangleHeight));
    g.fillPath(triangle);
}

float largestVelocity(const std::vector<Note>& notes) {
    double largest = 0.0;
    for (const Note& note : notes)
        largest = std::max(largest, note.velocity);
    return static_cast<float>(largest);
}

} // namespace

// --- pages ---

PageStrip::PageStrip() {
    setTooltip("The pages of the track. Click a page to show it. This turns Follow off.");
}

void PageStrip::paintCell(juce::Graphics& g, int cell, juce::Rectangle<float> area) const {
    const auto shape = area.reduced(0.5f);
    const float alpha = isEnabled() ? 1.0f : 0.45f;
    g.setColour((isShown(cell) ? accentColour() : theme::button).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(shape, theme::radiusS);
    g.setColour((isPlaying(cell) ? theme::text : theme::line).withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(shape, theme::radiusS, isPlaying(cell) ? 2.0f : 1.0f);
    g.setColour((isShown(cell) ? theme::onLight : theme::text).withMultipliedAlpha(alpha));
    g.setFont(theme::font(theme::typeSmall, true));
    g.drawText(juce::String(cell + 1), area, juce::Justification::centred, false);
}

// --- steps ---

bool isCopyKey(const juce::KeyPress& key) {
    return key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0); // ignores the case
}

bool isPasteKey(const juce::KeyPress& key) {
    return key == juce::KeyPress('v', juce::ModifierKeys::commandModifier, 0);
}

SequencerStrip::SequencerStrip() {
    setNumCells(kStepsPerBar);
    setTooltip("The steps of the shown page. Click a step to select it. A click on an empty step also adds a "
               "note. Click the selected step to switch it off or on. Drag a step to move it.");
    onCell = [this](int cell) {
        if (onStep)
            onStep(stepAt(cell));
    };
}

void SequencerStrip::setView(const SequencerView& view) {
    if (view == view_)
        return;
    if (!view.isSameVersion(view_) || pressedStep_ >= static_cast<int>(view.steps.size()))
        cancelDrag();
    view_ = view;
    repaint();
    announceCell();
}

void SequencerStrip::setPage(int page, int playingStep) {
    const int oldStep = std::exchange(playingStep_, playingStep);
    if (std::exchange(page_, page) != page) {
        repaint();
        announceCell();
        return;
    }
    if (oldStep == playingStep)
        return;
    for (const int step : {oldStep, playingStep})
        if (step >= 0 && step / kStepsPerBar == page_)
            repaint(cellArea(step % kStepsPerBar));
}

void SequencerStrip::setSelectedStep(int step) {
    if (std::exchange(selectedStep_, step) == step)
        return;
    repaint();
    if (step >= 0 && step / kStepsPerBar == page_)
        moveCursor(step % kStepsPerBar);
    else
        announceCell();
}

void SequencerStrip::cancelDrag() {
    pressedStep_ = targetStep_ = -1;
    repaint();
}

void SequencerStrip::mouseDown(const juce::MouseEvent& event) {
    cancelDrag();
    if (!isEnabled() || event.mods.isPopupMenu())
        return;
    moveCursor(cellAt(event.x));
    pressedStep_ = stepAt(cursor());
    isDragged_ = false;
}

void SequencerStrip::mouseDrag(const juce::MouseEvent& event) {
    if (!isPressed() || !(isDragged_ || event.mouseWasDraggedSinceMouseDown()))
        return;
    const bool isInside = getLocalBounds().contains(event.getPosition());
    const int step = isInside ? stepAt(cellAt(event.x)) : -1;
    if (step != pressedStep_)
        isDragged_ = true;
    const auto& source = view_.steps[static_cast<std::size_t>(pressedStep_)];
    const bool isTarget = step != pressedStep_ && step < view_.playedSteps && source.hasContent();
    const int target = isTarget ? step : -1;
    if (std::exchange(targetStep_, target) != target)
        repaint();
}

void SequencerStrip::mouseUp(const juce::MouseEvent&) {
    const int from = pressedStep_;
    const int to = targetStep_;
    cancelDrag();
    if (from < 0)
        return;
    if (!isDragged_ && onStep)
        onStep(from);
    else if (to >= 0 && onMove)
        onMove(from, to);
}

void SequencerStrip::moveTo(int step) {
    if (step >= 0 && step < static_cast<int>(view_.steps.size()) && onSelect)
        onSelect(step);
}

/// A key of the sequencer never goes to the host, also if it has no effect at this step: Delete would remove
/// something in the project of the host.
bool SequencerStrip::keyPressed(const juce::KeyPress& key) {
    const bool isLeft = key.isKeyCode(juce::KeyPress::leftKey);
    const int step = stepAt(cursor());
    const int next = step + (isLeft ? -1 : 1);
    if (key.getModifiers() == juce::ModifierKeys(juce::ModifierKeys::commandModifier) &&
        (isLeft || key.isKeyCode(juce::KeyPress::rightKey))) {
        if (onMove)
            onMove(step, next);
        return true;
    }
    if (const bool isCopy = isCopyKey(key); isCopy || isPasteKey(key)) {
        if (const auto& act = isCopy ? onCopy : onPaste)
            act(step);
        return true;
    }
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (isLeft || key.isKeyCode(juce::KeyPress::rightKey)) {
        moveTo(next);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey)) {
        if (onRemoveNotes)
            onRemoveNotes(step);
        return true;
    }
    return CellStrip::keyPressed(key); // Return
}

juce::String SequencerStrip::describeCell(int cell) const {
    const int step = stepAt(cell);
    return describeStep(view_, step, step == selectedStep_);
}

void SequencerStrip::paintCell(juce::Graphics& g, int cell, juce::Rectangle<float> cellBounds) const {
    const int step = stepAt(cell);
    if (step >= static_cast<int>(view_.steps.size()))
        return;
    const auto area = cellBounds.reduced(1.0f, 2.0f); // the frame of the focus is outside
    const bool isAfterEnd = step >= view_.playedSteps;
    const bool isMoving = isDragged_ && step == pressedStep_;
    const float alpha = isAfterEnd ? kAfterEndAlpha : isMoving ? kDraggedAlpha : 1.0f;
    if (alpha < 1.0f)
        g.beginTransparencyLayer(alpha);
    const auto inside = area.reduced(3.0f, 0.0f).withTrimmedTop(3.0f);
    paintContent(g, step, inside.withTrimmedBottom(kTriangleHeight - 1.0f));
    if (alpha < 1.0f)
        g.endTransparencyLayer();

    if (isAfterEnd)
        drawAfterEnd(g, area);
    if (step == selectedStep_)
        drawSelection(g, area, accentColour());
    if (step == view_.playedSteps)
        drawEndLine(g, area.translated(-2.0f, 0.0f));
    if (step == targetStep_) {
        g.setColour(theme::text);
        g.drawRoundedRectangle(area.reduced(kFrameWidth * 0.5f), theme::radiusS, kFrameWidth);
    }
    if (step == playingStep_) {
        g.setColour(theme::text);
        g.fillRect(area.withHeight(3.0f));
    }
}

void SequencerStrip::paintContent(juce::Graphics& g, int step, juce::Rectangle<float> area) const {
    const auto& content = view_.steps[static_cast<std::size_t>(step)];
    drawMarks(g, area.removeFromBottom(kMarkRowHeight), content.settings);
    area.removeFromBottom(1.0f);
    if (content.notes.empty()) {
        g.setColour(accentColour().withAlpha(step % kBeatsPerBar == 0 ? 0.4f : 0.22f));
        g.fillRoundedRectangle(area.removeFromBottom(kFlatHeight), 1.0f);
    } else {
        const float height = area.getHeight() * (0.2f + 0.8f * largestVelocity(content.notes));
        const auto bar = area.withTop(area.getBottom() - height);
        g.setColour(accentColour());
        if (content.muted)
            g.drawRoundedRectangle(bar.reduced(0.5f), 2.0f, 1.0f);
        else
            g.fillRoundedRectangle(bar, 2.0f);
    }
    auto diamond = area.withHeight(kDiamondSize).removeFromRight(kDiamondSize);
    if (content.notes.size() > 1) {
        const auto number = drawNoteCount(g, area.getTopLeft(), static_cast<int>(content.notes.size()));
        if (number.getRight() > diamond.getX() - 1.0f) // a narrow step has no place for both in one row
            diamond.setY(number.getBottom() + 2.0f);
    }
    if (content.settings.hasValue())
        drawDiamond(g, diamond, content.muted);
}

// --- length ---

StepCountControl::StepCountControl() {
    setTitle("Steps that play");
    setTooltip("The steps that play before the track repeats. Drag, use the arrow keys, or click and type.");
}

void StepCountControl::setSteps(int steps, int maximum) {
    setRange(1, maximum);
    setValue(steps);
}

// --- sequencer ---

StepSequencer::StepSequencer(TrackActions& actions) : actions_(actions) {
    setTitle("Step sequencer");
    setFocusContainerType(FocusContainerType::focusContainer);
    slash_.setText("/", juce::dontSendNotification);
    slash_.setJustificationType(juce::Justification::centred);
    slash_.setBorderSize({});
    slash_.setColour(juce::Label::textColourId, theme::dim);
    juce::Component* const parts[] = {&pages_, &follow_, &playedSteps_, &slash_,
                                      &allSteps_, &reset_, &hide_, &steps_};
    for (auto* part : parts)
        addAndMakeVisible(part);
    addChildComponent(show_);
    addChildComponent(emptyText_);
    emptyText_.setColour(theme::dim);

    follow_.setClickingTogglesState(true);
    follow_.setToggleState(true, juce::dontSendNotification);
    follow_.setTitle("Follow the playing page");
    follow_.setTooltip("Shows the page that plays, while no step is selected.");
    allSteps_.setTitle("Steps of all pages");
    allSteps_.setTooltip("The length of all pages. A new page gets a copy of the pages before it.");
    reset_.setTooltip("Brings back the notes and the length from before your first change of a note.");
    hide_.setTitle("Hide sequencer");
    hide_.setTooltip("Hides the sequencer. The pads get its place.");
    connectControls();
    showControls();
}

void StepSequencer::connectControls() {
    pages_.onCell = [this](int page) { choosePage(page); };
    follow_.onClick = [this] { showPage(); };
    playedSteps_.onGestureStart = [this] { lengthGesture_ = TrackActions::newGesture(); };
    playedSteps_.onValue = [this](double steps) {
        isLengthOld_ |= actions_.setSteps(view_, juce::roundToInt(steps), lengthGesture_);
    };
    allSteps_.onChoice = [this](int steps) {
        actions_.setPages(view_, steps / kStepsPerBar);
        showLength(); // if the edit was not possible
    };
    reset_.onClick = [this] { actions_.resetNotes(view_); };
    hide_.onClick = [this] {
        if (onHiddenChange)
            onHiddenChange(true);
    };
    show_.onClick = [this] {
        if (onHiddenChange)
            onHiddenChange(false);
    };

    // A key can change a step while the user holds the mouse button on it. The release is then not a click,
    // because a click would change the step again.
    steps_.onStep = [this](int step) {
        steps_.cancelDrag();
        actions_.clickStep(view_, step);
        showSelection();
    };
    steps_.onSelect = [this](int step) {
        actions_.selectStep(step);
        showSelection();
    };
    steps_.onRemoveNotes = [this](int step) {
        steps_.cancelDrag();
        actions_.removeNotes(view_, step);
    };
    steps_.onMove = [this](int from, int to) {
        steps_.cancelDrag();
        actions_.moveStep(view_, from, to);
        showSelection();
    };
    steps_.onCopy = [this](int step) { actions_.copyStep(view_, step); };
    steps_.onPaste = [this](int step) { pasteOn(step); };
}

bool StepSequencer::copySelectedStep() {
    const int step = actions_.selectedStep();
    if (step >= 0)
        actions_.copyStep(view_, step);
    return step >= 0;
}

bool StepSequencer::pasteOnSelectedStep() {
    const int step = actions_.selectedStep();
    if (step >= 0)
        pasteOn(step);
    return step >= 0;
}

void StepSequencer::pasteOn(int step) {
    if (actions_.pasteStep(view_, step))
        steps_.cancelDrag();
    showSelection();
}

void StepSequencer::setView(const SequencerView& view) {
    // After a change of the length and its undo, the view can be equal, but the control has the other length.
    if (view == view_ && !isLengthOld_)
        return showSelection();
    isLengthOld_ = false;
    if (view.trackId != view_.trackId || view.sessionNumber != view_.sessionNumber)
        shownSelection_ = -1;
    if (!view.isSameVersion(view_)) {
        playedSteps_.cancelInteraction();
        allSteps_.cancelChoice();
    }
    view_ = view;
    showControls();
    showSelection();
}

void StepSequencer::showControls() {
    const auto trackName = "track " + juce::String(view_.trackNumber());
    const auto colour = theme::slotColour(view_.slot);
    const bool isUsable = !view_.isEmpty();
    // A disabled component gives the focus to no component, and then no key goes to the editor (U6).
    if (!isUsable && !isHidden_ && hasKeyboardFocus(true))
        hide_.grabKeyboardFocus();
    juce::Component* const controls[] = {&pages_, &follow_, &playedSteps_, &slash_, &allSteps_, &steps_};
    for (auto* control : controls)
        control->setEnabled(isUsable);
    if (!view_.canResetNotes && reset_.hasKeyboardFocus(false))
        steps_.grabKeyboardFocus();
    reset_.setEnabled(view_.canResetNotes);

    pages_.setAccentColour(colour);
    pages_.setTitle("Pages of " + trackName);
    steps_.setAccentColour(colour);
    steps_.setTitle("Steps of " + trackName);
    steps_.setView(view_);
    showLength();
    emptyText_.setText(view_.trackId == 0
                           ? "There is no track. Add a track first."
                           : "This track is empty. Generate a sound, paste a track, or load a preset or an "
                             "example.");
    steps_.setVisible(isUsable && !isHidden_);
    emptyText_.setVisible(!isUsable && !isHidden_);
    resized(); // the number of pages can be different
    repaint();
}

/// The list has the 8 pages of an old session only until the user selects a different value.
void StepSequencer::showLength() {
    const int all = view_.pages * kStepsPerBar;
    playedSteps_.setSteps(view_.playedSteps, all);
    if (allSteps_.hasNewChoice())
        return;
    juce::Array<int> choices;
    for (const int pages : kBarChoices)
        if (pages <= view_.sessionBars)
            choices.add(pages * kStepsPerBar);
    choices.addIfNotAlreadyThere(all);
    bool isSameList = choices.size() == allSteps_.getNumItems();
    for (int i = 0; isSameList && i < choices.size(); ++i)
        isSameList = allSteps_.getItemId(i) == choices[i];
    if (!isSameList) {
        allSteps_.clear(juce::dontSendNotification);
        for (const int choice : choices)
            allSteps_.addItem(juce::String(choice), choice);
    }
    allSteps_.showId(all);
}

/// A new selection shows its page. A key can select a step while the user holds the mouse button. The release
/// must not act on a page that the user did not click.
void StepSequencer::showSelection() {
    const int step = actions_.selectedStep();
    const bool isNew = std::exchange(shownSelection_, step) != step;
    if (isNew && step >= 0 && std::exchange(shownPage_, step / kStepsPerBar) != step / kStepsPerBar)
        steps_.cancelDrag();
    showPage();
    steps_.setSelectedStep(step);
}

void StepSequencer::showPage() {
    const int step = playingStep(playBeat_, view_.playedSteps);
    const int playingPage = step >= 0 ? step / kStepsPerBar : -1;
    const bool follows = follow_.getToggleState() && actions_.selectedStep() < 0 && !steps_.isPressed();
    if (follows && playingPage >= 0)
        shownPage_ = playingPage;
    shownPage_ = juce::jlimit(0, view_.pages - 1, shownPage_);
    pages_.setPages(view_.pages, shownPage_, playingPage);
    steps_.setPage(shownPage_, step);
}

void StepSequencer::choosePage(int page) {
    follow_.setToggleState(false, juce::dontSendNotification);
    steps_.cancelDrag();
    shownPage_ = page;
    showPage();
}

void StepSequencer::showPlayback(double beat) {
    playBeat_ = beat;
    showPage();
}

void StepSequencer::setHidden(bool isHidden) {
    if (isHidden == isHidden_)
        return;
    const bool hadFocus = hasKeyboardFocus(true);
    isHidden_ = isHidden;
    show_.setVisible(isHidden);
    if (hadFocus && isHidden)
        show_.grabKeyboardFocus();
    juce::Component* const head[] = {&pages_, &follow_, &playedSteps_, &slash_, &allSteps_, &reset_, &hide_};
    for (auto* part : head)
        part->setVisible(!isHidden);
    if (hadFocus && !isHidden)
        hide_.grabKeyboardFocus();
    showControls();
}

int StepSequencer::heightFor(int areaHeight) const {
    if (isHidden_)
        return kHiddenHeight;
    return areaHeight < kNormalArea ? kCompactHeight : areaHeight < kLargeArea ? kNormalHeight : kLargeHeight;
}

void StepSequencer::resized() {
    if (isHidden_) {
        show_.setBounds(getLocalBounds().removeFromRight(kShowWidth));
        return;
    }
    const bool isCompact = getHeight() < kNormalHeight;
    auto area = getLocalBounds().reduced(theme::spaceM, isCompact ? theme::spaceS : theme::spaceM);
    auto head = area.removeFromTop(isCompact ? theme::smallControlHeight : theme::controlHeight);
    area.removeFromTop(theme::spaceS);
    steps_.setBounds(area);
    emptyText_.setBounds(
        area.withSizeKeepingCentre(area.getWidth(), emptyText_.heightFor(area.getWidth())));

    hide_.setBounds(head.removeFromRight(kHideWidth));
    numberArea_ = head.removeFromLeft(kNumberWidth);
    const auto place = [&](juce::Component& part, int width, int gap) {
        head.removeFromLeft(gap);
        part.setBounds(head.removeFromLeft(width));
    };
    place(pages_, kPagesWidth, theme::spaceM);
    pages_.setSize(kPagesWidth * std::min(view_.pages, kUsualPages) / kUsualPages, head.getHeight());
    place(follow_, kFollowWidth, theme::spaceM);
    place(playedSteps_, kPlayedStepsWidth, theme::spaceM);
    place(slash_, kSlashWidth, 0);
    place(allSteps_, kAllStepsWidth, 0);
    place(reset_, kResetWidth, theme::spaceM);
}

void StepSequencer::paint(juce::Graphics& g) {
    if (isHidden_)
        return;
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(area, theme::radiusM);
    g.setColour(theme::line);
    g.drawRoundedRectangle(area, theme::radiusM, 1.0f);
    if (view_.trackId == 0)
        return;
    const auto circle = numberArea_.toFloat().withSizeKeepingCentre(19.0f, 19.0f);
    g.setColour(theme::slotColour(view_.slot));
    g.fillEllipse(circle);
    g.setColour(theme::onLight);
    g.setFont(theme::font(theme::typeSmall, true));
    g.drawText(juce::String(view_.trackNumber()), circle, juce::Justification::centred, false);
}

/// The keys that work in each part of the sequencer. The strip of the steps has the others.
bool StepSequencer::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (key.isKeyCode(juce::KeyPress::escapeKey) && actions_.selectedStep() >= 0) {
        actions_.selectStep(-1);
        showSelection();
        return true;
    }
    const bool isBefore = key.isKeyCode(juce::KeyPress::pageUpKey);
    if (isHidden_ || view_.isEmpty() || !(isBefore || key.isKeyCode(juce::KeyPress::pageDownKey)))
        return false;
    choosePage(juce::jlimit(0, view_.pages - 1, shownPage_ + (isBefore ? -1 : 1)));
    return true;
}

} // namespace octet
