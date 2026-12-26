#include "ui/TrackPad.h"
#include "plugin/KnobText.h"
#include "ui/KnobPageText.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {
namespace {

using Param = SessionController::Param;

constexpr int kFaderWidth = 14;
constexpr int kPagesHeight = 10;
constexpr int kStateHeight = 13;
constexpr int kRoomyHeight = 230; // from this height, the pad has larger distances
constexpr int kKnobPagesHeight = 13;
constexpr int kRoomyKnobPagesHeight = 16;
constexpr int kSmallGap = 3;
constexpr int kDragDistance = 6;
constexpr int kMinimumMeterWidth = 14;
constexpr float kIconRadius = 4.5f;
constexpr float kIconStroke = 1.6f;

/// An arrow in a circle: "again".
void drawAgainIcon(juce::Graphics& g, juce::Point<float> centre) {
    constexpr float end = juce::MathConstants<float>::twoPi - 0.2f;
    juce::Path arc;
    arc.addCentredArc(centre.x, centre.y, kIconRadius, kIconRadius, 0.0f, 0.9f, end, true);
    g.strokePath(arc, juce::PathStrokeType(kIconStroke));
    const auto tip = centre.getPointOnCircumference(kIconRadius, end);
    juce::Path head;
    head.addTriangle(tip.translated(-0.5f, -3.0f), tip.translated(-0.5f, 3.0f), tip.translated(4.0f, 0.0f));
    g.fillPath(head);
}

/// A pencil: "change this sound" (F4).
void drawAdaptIcon(juce::Graphics& g, juce::Point<float> centre) {
    constexpr float kHalfWidth = 1.7f, kTop = -6.0f, kEndOfCap = -4.0f, kStartOfBody = -3.0f;
    constexpr float kEndOfBody = 2.6f, kPoint = 6.0f;
    juce::Path pencil; // it points down
    pencil.addRectangle(-kHalfWidth, kTop, 2.0f * kHalfWidth, kEndOfCap - kTop);
    pencil.addRectangle(-kHalfWidth, kStartOfBody, 2.0f * kHalfWidth, kEndOfBody - kStartOfBody);
    pencil.addTriangle(-kHalfWidth, kEndOfBody, kHalfWidth, kEndOfBody, 0.0f, kPoint);
    g.fillPath(pencil, juce::AffineTransform::rotation(juce::MathConstants<float>::pi * 0.25f)
                           .translated(centre));
}

/// A bookmark: "presets" (F3).
void drawPresetIcon(juce::Graphics& g, juce::Point<float> centre) {
    constexpr float kHalfWidth = 3.4f, kHalfHeight = 5.0f, kNotch = 3.2f;
    juce::Path bookmark;
    bookmark.startNewSubPath(-kHalfWidth, -kHalfHeight);
    bookmark.lineTo(kHalfWidth, -kHalfHeight);
    bookmark.lineTo(kHalfWidth, kHalfHeight);
    bookmark.lineTo(0.0f, kHalfHeight - kNotch);
    bookmark.lineTo(-kHalfWidth, kHalfHeight);
    bookmark.closeSubPath();
    g.strokePath(bookmark, juce::PathStrokeType(kIconStroke), juce::AffineTransform::translation(centre));
}

void drawCancelIcon(juce::Graphics& g, juce::Point<float> centre) {
    const auto area = juce::Rectangle<float>(7.0f, 7.0f).withCentre(centre);
    g.drawLine({area.getTopLeft(), area.getBottomRight()}, kIconStroke);
    g.drawLine({area.getTopRight(), area.getBottomLeft()}, kIconStroke);
}

/// True if paint() of the pad itself draws the same picture. The controls repaint themselves.
bool looksEqual(const TrackView& a, const TrackView& b) {
    return a.slot == b.slot && a.hasPart == b.hasPart && a.title == b.title && a.prompt == b.prompt &&
           a.state == b.state && a.failed == b.failed && a.working == b.working &&
           a.hasKnobPages() == b.hasKnobPages();
}

juce::Font stateFont() {
    return theme::mono(theme::typeTiny, true);
}

} // namespace

void TrackPad::GenerateButton::setAction(bool working, bool adapts) {
    const bool hadWorking = std::exchange(working_, working);
    const bool hadAdapts = std::exchange(adapts_, adapts);
    if (hadWorking != working || hadAdapts != adapts)
        repaint();
}

void TrackPad::GenerateButton::paintButton(juce::Graphics& g, bool isOver, bool isDown) {
    getLookAndFeel().drawButtonBackground(g, *this, theme::button, isOver, isDown);
    g.setColour(theme::text);
    const auto centre = getLocalBounds().toFloat().getCentre();
    if (working_)
        drawCancelIcon(g, centre);
    else if (adapts_)
        drawAdaptIcon(g, centre);
    else
        drawAgainIcon(g, centre);
}

void TrackPad::PresetButton::paintButton(juce::Graphics& g, bool isOver, bool isDown) {
    getLookAndFeel().drawButtonBackground(g, *this, theme::button, isOver, isDown);
    g.setColour(theme::text);
    drawPresetIcon(g, getLocalBounds().toFloat().getCentre());
}

TrackPad::TrackPad(TrackActions& actions, const TrackView& view) : actions_(actions), view_(view) {
    setWantsKeyboardFocus(true);
    setFocusContainerType(FocusContainerType::focusContainer);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    juce::Component* const buttons[] = {&solo_, &mute_, &generate_, &presets_, &menu_};
    for (auto* button : buttons)
        addAndMakeVisible(button);
    addChildComponent(knobPages_);
    for (auto& knob : knobs_) {
        knob = std::make_unique<KnobControl>(KnobControl::Size::small);
        addAndMakeVisible(*knob);
    }
    addAndMakeVisible(volume_);
    addAndMakeVisible(steps_);
    addAndMakeVisible(pages_);
    addAndMakeVisible(meter_);
    solo_.setColour(juce::TextButton::buttonOnColourId, theme::solo);
    volume_.setWheelNeedsFocus(true);
    meter_.setInterceptsMouseClicks(false, false);
    connectControls();
    showView();
}

void TrackPad::connectControls() {
    solo_.onClick = [this] { actions_.toggleSolo(view_); };
    mute_.onClick = [this] { actions_.toggleMute(view_); };
    generate_.onClick = [this] {
        actions_.select(view_.id); // the side panel shows the messages
        if (generate_.isWorking())
            actions_.cancel(view_.id);
        else
            actions_.generate(view_.id);
    };
    presets_.onClick = [this] {
        actions_.select(view_.id); // the side panel shows the messages
        actions_.showPresetMenu(view_.id, presets_);
    };
    menu_.onClick = [this] { actions_.showTrackMenu(view_.id, menu_); };
    for (int i = 0; i < kKnobsPerPage; ++i)
        connectKnob(i);

    connectGesture(volume_, [] { return Param::volume; });
    volume_.onChange = [this](double value) { actions_.setVolume(view_.id, value); };
    volume_.onReset = [this] { actions_.setVolume(view_.id, Track{}.volume); };
    volume_.positionForText = [](const juce::String& text) -> std::optional<double> {
        const auto number = parseNumber(text.toStdString());
        return number ? std::optional(*number / 100.0) : std::nullopt;
    };

    steps_.onCell = [this](int step) {
        actions_.select(view_.id);
        actions_.toggleStep(view_, shownPage_ * kStepsPerBar + step);
    };
    pages_.onCell = [this](int page) { choosePage(page); };
    knobPages_.onCell = [this](int page) {
        actions_.select(view_.id);
        actions_.selectKnobPage(view_.id, kKnobPages[static_cast<std::size_t>(page)]);
    };
}

void TrackPad::connectGesture(ValueControl& control, std::function<Param()> kind) {
    actions_.connectGesture(control, view_, std::move(kind));
    control.onGestureStart = [this, start = std::move(control.onGestureStart)] {
        actions_.select(view_.id);
        start();
    };
}

void TrackPad::connectKnob(int index) {
    auto& knob = *knobs_[static_cast<std::size_t>(index)];
    connectGesture(knob, [this, index] { return TrackActions::knobParam(firstKnob_ + index); });
    knob.onChange = [this, index](double position) {
        actions_.setKnob(view_, firstKnob_ + index, position);
    };
    knob.onReset = [this, index] { actions_.resetKnob(view_, firstKnob_ + index); };
    knob.onLockChange = [this, index](bool locked) {
        actions_.setKnobLocked(view_, firstKnob_ + index, locked);
    };
}

int TrackPad::playStep() const {
    return playingStep(playBeat_, view_.playedSteps);
}

void TrackPad::choosePage(int page) {
    actions_.select(view_.id);
    pinnedPage_ = pinnedPage_ == page ? -1 : page;
    showSteps();
}

void TrackPad::setView(const TrackView& view, bool isSelected) {
    if (view == view_ && isSelected == selected_)
        return;
    if (!view.isSameTrack(view_))
        volume_.cancelInteraction();
    if (!view.isSameVersion(view_))
        for (auto& knob : knobs_)
            knob->cancelInteraction();
    // The host can move a knob many times each second. The rest of the pad does not need a new picture then.
    if (!looksEqual(view, view_) || isSelected != selected_)
        repaint();
    view_ = view;
    selected_ = isSelected;
    showView();
}

void TrackPad::showKnobPage() {
    for (auto& knob : knobs_)
        knob->cancelInteraction(); // with the old knob
    showKnobs();
    showKnobPages();
    showTitle();
}

void TrackPad::setPlayBeat(double beat) {
    const int oldStep = playStep();
    playBeat_ = beat;
    if (playStep() != oldStep)
        showSteps();
}

void TrackPad::showView() {
    const auto colour = theme::slotColour(view_.slot);
    const auto context = "track " + juce::String(view_.number());
    showTitle();
    setTooltip(view_.message); // the side panel has it also, but only for the selected track
    setDescription("Return selects the track. Command and an arrow key move it. Delete removes it.");
    solo_.setToggleState(view_.solo, juce::dontSendNotification);
    mute_.setToggleState(view_.mute, juce::dontSendNotification);
    solo_.setTitle("Solo " + context);
    mute_.setTitle("Mute " + context);
    presets_.setTitle("Presets of " + context);
    menu_.setTitle("Menu of " + context);
    solo_.setTooltip("Solo");
    mute_.setTooltip("Mute");
    presets_.setTooltip("Save or load a preset");
    menu_.setTooltip("Duplicate, remove, move, copy or paste this track, or use its presets");
    showGenerate(context);
    showKnobs();
    showKnobPages();
    volume_.setAccentColour(colour);
    volume_.setPosition(view_.volume);
    volume_.setTitle("Volume, " + context);
    volume_.setTooltip("Volume " + volume_.valueText());
    steps_.setAccentColour(colour);
    steps_.setTitle("Steps, " + context);
    pages_.setAccentColour(colour);
    pages_.setTitle("Pages, " + context);
    meter_.setAccentColour(colour);
    meter_.setTitle("Level, " + context);
    showSteps();
    layoutState();
}

void TrackPad::showTitle() {
    juce::StringArray words{"Track " + juce::String(view_.number()), view_.title, view_.state};
    if (view_.hasKnobPages())
        words.add(nameOf(actions_.knobPage(view_.id)) + " knobs");
    if (selected_)
        words.add("selected");
    setTitle(words.joinIntoString(", "));
}

void TrackPad::showKnobs() {
    const auto page = actions_.knobPage(view_.id);
    const auto trackName = "track " + juce::String(view_.number());
    const auto context = view_.hasKnobPages() ? nameOf(page) + ", " + trackName : trackName;
    firstKnob_ = firstKnobOf(view_.knobs, page);
    for (std::size_t i = 0; i < knobs_.size(); ++i) {
        const auto knob = static_cast<std::size_t>(firstKnob_) + i;
        knobs_[i]->setAccentColour(theme::slotColour(view_.slot));
        if (view_.hasPart)
            knobs_[i]->setKnob(view_.knobs[knob], context, view_.stepsWithValue[knob]);
        else
            knobs_[i]->setNoKnob();
    }
}

/// The strip can go away while it has the keyboard focus, for example after a paste (U6).
void TrackPad::showKnobPages() {
    knobPages_.setAccentColour(theme::slotColour(view_.slot));
    knobPages_.setTitle("Knob pages, track " + juce::String(view_.number()));
    knobPages_.setPages(actions_.knobPage(view_.id), view_.knobPages);
    const bool isVisible = view_.hasKnobPages();
    if (isVisible == knobPages_.isVisible())
        return;
    if (!isVisible && knobPages_.hasKeyboardFocus(false))
        (view_.hasPart ? static_cast<juce::Component&>(*knobs_.front()) : *this).grabKeyboardFocus();
    knobPages_.setVisible(isVisible);
    layoutPrompt();
}

void TrackPad::showGenerate(const juce::String& trackName) {
    generate_.setAction(view_.working, view_.isAdaptOn);
    if (view_.working) {
        generate_.setTitle("Cancel the work on " + trackName);
        generate_.setTooltip("Cancel. The version that plays does not change.");
        return;
    }
    generate_.setTitle("Generate " + trackName + (view_.hasPart ? " again" : ""));
    switch (view_.generateAction) {
    case GenerateAction::connectModel:
        generate_.setTooltip("Connect a model to generate this track");
        break;
    case GenerateAction::generate:
        generate_.setTooltip("Generate this track from its prompt");
        break;
    case GenerateAction::generateAgain:
        generate_.setTooltip("Generate this track again with the same prompt");
        break;
    case GenerateAction::adapt:
        generate_.setTitle("Adapt " + trackName);
        generate_.setTooltip("Adapt the sound of this track with its prompt");
        break;
    case GenerateAction::adaptAgain:
        generate_.setTitle("Adapt " + trackName + " again");
        generate_.setTooltip("Adapt this track again with the same prompt");
        break;
    }
}

/// A long text gets the place of the meter.
void TrackPad::layoutState() {
    auto area = bottomArea_;
    const int textWidth = juce::GlyphArrangement::getStringWidthInt(stateFont(), view_.state) + theme::spaceM;
    stateArea_ = area.removeFromLeft(juce::jmax(area.getWidth() * 3 / 5, textWidth));
    meter_.setBounds(area.withSizeKeepingCentre(area.getWidth(), 5));
    meter_.setVisible(area.getWidth() >= kMinimumMeterWidth);
}

void TrackPad::showSteps() {
    if (pinnedPage_ >= view_.pages)
        pinnedPage_ = -1;
    const int step = playStep();
    const int playingPage = step >= 0 ? step / kStepsPerBar : -1;
    if (pinnedPage_ >= 0)
        shownPage_ = pinnedPage_;
    else if (playingPage >= 0)
        shownPage_ = playingPage;
    shownPage_ = juce::jmin(shownPage_, view_.pages - 1);
    pages_.setPages(view_.pages, shownPage_, playingPage);
    steps_.setSteps(view_.steps, view_.playedSteps, shownPage_,
                    playingPage == shownPage_ ? step % kStepsPerBar : -1);
}

void TrackPad::resized() {
    const bool roomy = getHeight() >= kRoomyHeight;
    const int gap = roomy ? theme::spaceM : kSmallGap;
    auto area = getLocalBounds().reduced(roomy ? theme::spaceM + 2 : 6);

    bottomArea_ = area.removeFromBottom(kStateHeight);
    layoutState();
    area.removeFromBottom(gap / 2);
    pages_.setBounds(area.removeFromBottom(kPagesHeight));
    area.removeFromBottom(gap / 2);
    steps_.setBounds(area.removeFromBottom(roomy ? juce::jmin(72, getHeight() / 6) : 28));
    area.removeFromBottom(gap);

    auto top = area.removeFromTop(theme::smallControlHeight);
    const int cell = juce::jmin(24, (top.getWidth() - 5 * theme::spaceXs) / 6);
    numberArea_ = top.removeFromLeft(cell);
    top.removeFromLeft(theme::spaceXs);
    solo_.setBounds(top.removeFromLeft(cell));
    top.removeFromLeft(theme::spaceXs);
    mute_.setBounds(top.removeFromLeft(cell));
    menu_.setBounds(top.removeFromRight(cell));
    top.removeFromRight(theme::spaceXs);
    presets_.setBounds(top.removeFromRight(cell));
    top.removeFromRight(theme::spaceXs);
    generate_.setBounds(top.removeFromRight(cell));

    area.removeFromTop(gap);
    volume_.setBounds(area.removeFromRight(kFaderWidth));
    area.removeFromRight(theme::spaceS);
    titleArea_ = area.removeFromTop(roomy ? 20 : 15);
    const int knobRow = juce::jlimit(32, 72, (getHeight() - 160) / 3);
    auto knobArea = area.removeFromBottom(juce::jmin(2 * knobRow + theme::spaceXs, area.getHeight() - 12));
    textArea_ = area;
    layoutPrompt();

    const int width = (knobArea.getWidth() - theme::spaceS) / 2;
    const int height = (knobArea.getHeight() - theme::spaceXs) / 2;
    for (int i = 0; i < kKnobsPerPage; ++i)
        knobs_[static_cast<std::size_t>(i)]->setBounds(knobArea.getX() + (i % 2) * (width + theme::spaceS),
                                                       knobArea.getY() + (i / 2) * (height + theme::spaceXs),
                                                       width, height);
}

/// The strip takes its height from the prompt, so the knobs have the same place on all pads (F7).
void TrackPad::layoutPrompt() {
    const bool roomy = getHeight() >= kRoomyHeight;
    auto area = textArea_;
    if (knobPages_.isVisible()) {
        area.removeFromBottom(theme::spaceXs);
        knobPages_.setBounds(area.removeFromBottom(roomy ? kRoomyKnobPagesHeight : kKnobPagesHeight));
    }
    promptArea_ = area.withTrimmedBottom((roomy ? theme::spaceM : kSmallGap) / 2);
}

void TrackPad::paint(juce::Graphics& g) {
    const auto colour = theme::slotColour(view_.slot);
    const auto area = getLocalBounds().toFloat();
    g.setColour(selected_ ? theme::pad.interpolatedWith(colour, 0.09f) : theme::pad);
    g.fillRoundedRectangle(area, theme::radiusL);
    g.setColour(selected_ ? colour : theme::line);
    g.drawRoundedRectangle(area.reduced(selected_ ? 1.0f : 0.5f), theme::radiusL, selected_ ? 2.0f : 1.0f);
    if (hasKeyboardFocus(false)) {
        g.setColour(theme::accent);
        g.drawRoundedRectangle(area.reduced(3.5f), theme::radiusL - 3.0f, theme::strokeFocus);
    }

    const float diameter = juce::jmin(19.0f, static_cast<float>(numberArea_.getWidth()) + 2.0f);
    const auto circle = numberArea_.toFloat().withSizeKeepingCentre(diameter, diameter);
    g.setColour(colour);
    g.fillEllipse(circle);
    g.setColour(theme::onLight);
    g.setFont(theme::font(theme::typeSmall, true));
    g.drawText(juce::String(view_.number()), circle, juce::Justification::centred, false);

    g.setColour(view_.hasPart ? theme::text : theme::dim);
    g.setFont(theme::font(titleArea_.getHeight() >= 18 ? theme::typeTitle : theme::typeBody, true));
    g.drawText(view_.title, titleArea_, juce::Justification::centredLeft, true);

    g.setColour(theme::dim);
    const auto promptFont = theme::font(getHeight() >= kRoomyHeight ? theme::typeSmall : theme::typeTiny);
    g.setFont(promptFont);
    // With the strip of the knob pages, a small pad has no line for the prompt. The side panel shows it.
    const int lines = static_cast<int>(static_cast<float>(promptArea_.getHeight()) / promptFont.getHeight());
    if (lines > 0)
        g.drawFittedText(view_.prompt.isEmpty() ? juce::String("No prompt") : view_.prompt, promptArea_,
                         juce::Justification::topLeft, lines, 1.0f);

    g.setColour(view_.failed ? theme::bad : view_.working ? theme::busy : theme::dim);
    g.setFont(stateFont());
    g.drawFittedText(view_.state, stateArea_, juce::Justification::centredLeft, 1, 0.85f);
}

void TrackPad::mouseDown(const juce::MouseEvent& event) {
    actions_.select(view_.id);
    if (event.mods.isPopupMenu())
        actions_.showTrackMenu(view_.id, *this);
}

void TrackPad::mouseDrag(const juce::MouseEvent& event) {
    auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this);
    if (container != nullptr && !container->isDragAndDropActive() && !event.mods.isPopupMenu() &&
        event.getDistanceFromDragStart() > kDragDistance)
        container->startDragging(juce::String(view_.id), this);
}

bool TrackPad::keyPressed(const juce::KeyPress& key) {
    return handleKey(key, hasKeyboardFocus(false));
}

bool TrackPad::handleKey(const juce::KeyPress& key, bool padHasFocus) {
    const auto id = view_.id;
    if (const auto page = knobPageOfKey(key)) {
        if (view_.hasKnobPages())
            actions_.selectKnobPage(id, *page);
        return true; // also without knob pages, so that the key never goes to the host
    }
    const bool command = key.getModifiers().isCommandDown();
    if (key.isKeyCode(juce::KeyPress::returnKey))
        actions_.select(id);
    else if (command && (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::upKey)))
        actions_.moveBy(id, -1);
    else if (command && (key.isKeyCode(juce::KeyPress::rightKey) || key.isKeyCode(juce::KeyPress::downKey)))
        actions_.moveBy(id, 1);
    else if (padHasFocus && key == juce::KeyPress('d', juce::ModifierKeys::commandModifier,
                                                  0)) // ignores the case of the letter
        actions_.duplicate(id);
    else if (padHasFocus &&
             (key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey)))
        actions_.remove(id);
    else
        return false;
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> TrackPad::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::group,
        juce::AccessibilityActions()
            .addAction(juce::AccessibilityActionType::press, [this] { actions_.select(view_.id); })
            .addAction(juce::AccessibilityActionType::showMenu,
                       [this] { actions_.showTrackMenu(view_.id, menu_); }));
}

} // namespace octet
