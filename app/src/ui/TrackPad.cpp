#include "ui/TrackPad.h"
#include "plugin/KnobText.h"
#include "ui/Theme.h"

namespace octet {
namespace {

using Param = SessionController::Param;

constexpr int kFaderWidth = 14;
constexpr int kBarHeight = 10;
constexpr int kStateHeight = 13;
constexpr int kRoomyHeight = 230; // from this height, the pad has larger distances
constexpr int kDragDistance = 6;

} // namespace

TrackPad::TrackPad(TrackActions& actions, const TrackView& view) : actions_(actions), view_(view) {
    setWantsKeyboardFocus(true);
    setFocusContainerType(FocusContainerType::focusContainer);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    for (auto* button : {&solo_, &mute_, &menu_})
        addAndMakeVisible(button);
    for (auto& knob : knobs_) {
        knob = std::make_unique<KnobControl>(KnobControl::Size::small);
        addAndMakeVisible(*knob);
    }
    addAndMakeVisible(volume_);
    addAndMakeVisible(steps_);
    addAndMakeVisible(bars_);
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
    menu_.onClick = [this] { actions_.showTrackMenu(view_.id, menu_); };
    for (int i = 0; i < kKnobCount; ++i)
        connectKnob(i);

    connectGesture(volume_, Param::volume);
    volume_.onChange = [this](double value) { actions_.setVolume(view_.id, value); };
    volume_.onReset = [this] { actions_.setVolume(view_.id, Track{}.volume); };
    volume_.positionForText = [](const juce::String& text) -> std::optional<double> {
        const auto number = parseNumber(text.toStdString());
        return number ? std::optional(*number / 100.0) : std::nullopt;
    };

    steps_.onCell = [this](int step) {
        actions_.select(view_.id);
        actions_.toggleStep(view_, shownBar_ * kStepsPerBar + step);
    };
    bars_.onCell = [this](int bar) { chooseBar(bar); };
}

void TrackPad::connectGesture(ValueControl& control, Param kind) {
    actions_.connectGesture(control, view_, kind);
    control.onGestureStart = [this, start = std::move(control.onGestureStart)] {
        actions_.select(view_.id);
        start();
    };
}

void TrackPad::connectKnob(int index) {
    auto& knob = *knobs_[static_cast<std::size_t>(index)];
    connectGesture(knob, TrackActions::knobParam(index));
    knob.onChange = [this, index](double position) { actions_.setKnob(view_.id, index, position); };
    knob.onReset = [this, index] { actions_.resetKnob(view_.id, index); };
    knob.onLockChange = [this, index](bool locked) { actions_.setKnobLocked(view_.id, index, locked); };
}

int TrackPad::loopBars() const {
    return juce::jmax(1, static_cast<int>(view_.steps.size()) / kStepsPerBar);
}

void TrackPad::chooseBar(int bar) {
    actions_.select(view_.id);
    pinnedBar_ = pinnedBar_ == bar ? -1 : bar;
    showSteps();
}

void TrackPad::setView(const TrackView& view, bool isSelected) {
    if (view == view_ && isSelected == selected_)
        return;
    if (!view.isSameTrack(view_)) {
        volume_.cancelInteraction();
        for (auto& knob : knobs_)
            knob->cancelInteraction();
    }
    view_ = view;
    selected_ = isSelected;
    showView();
}

void TrackPad::setPlayStep(int loopStep) {
    if (std::exchange(playStep_, loopStep) != loopStep)
        showSteps();
}

void TrackPad::showView() {
    const auto colour = theme::slotColour(view_.slot);
    const auto context = "track " + juce::String(view_.number());
    setTitle("Track " + juce::String(view_.number()) + ", " + view_.title + ", " + view_.state +
             (selected_ ? ", selected" : ""));
    setDescription("Return selects the track. Command and an arrow key move it. Delete removes it.");
    solo_.setToggleState(view_.solo, juce::dontSendNotification);
    mute_.setToggleState(view_.mute, juce::dontSendNotification);
    solo_.setTitle("Solo " + context);
    mute_.setTitle("Mute " + context);
    menu_.setTitle("Menu of " + context);
    solo_.setTooltip("Solo");
    mute_.setTooltip("Mute");
    menu_.setTooltip("Duplicate, remove, move, copy or paste this track");
    for (std::size_t i = 0; i < knobs_.size(); ++i) {
        knobs_[i]->setAccentColour(colour);
        if (view_.hasPart)
            knobs_[i]->setKnob(view_.knobs[i], context);
        else
            knobs_[i]->setNoKnob();
    }
    volume_.setAccentColour(colour);
    volume_.setPosition(view_.volume);
    volume_.setTitle("Volume, " + context);
    volume_.setTooltip("Volume " + volume_.valueText());
    steps_.setAccentColour(colour);
    steps_.setTitle("Steps, " + context);
    bars_.setAccentColour(colour);
    bars_.setTitle("Bars, " + context);
    meter_.setAccentColour(colour);
    meter_.setTitle("Level, " + context);
    showSteps();
    repaint();
}

void TrackPad::showSteps() {
    const int bars = loopBars();
    if (pinnedBar_ >= bars)
        pinnedBar_ = -1;
    const int playingBar = playStep_ >= 0 ? playStep_ / kStepsPerBar : -1;
    if (pinnedBar_ >= 0)
        shownBar_ = pinnedBar_;
    else if (playingBar >= 0)
        shownBar_ = playingBar;
    shownBar_ = juce::jmin(shownBar_, bars - 1);
    bars_.setBars(bars, shownBar_, playingBar);
    steps_.setSteps(view_.steps, shownBar_, playingBar == shownBar_ ? playStep_ % kStepsPerBar : -1);
}

void TrackPad::resized() {
    const bool roomy = getHeight() >= kRoomyHeight;
    const int gap = roomy ? theme::spaceM : 3;
    auto area = getLocalBounds().reduced(roomy ? theme::spaceM + 2 : 6);

    auto bottom = area.removeFromBottom(kStateHeight);
    stateArea_ = bottom.removeFromLeft(bottom.getWidth() * 3 / 5);
    meter_.setBounds(bottom.withSizeKeepingCentre(bottom.getWidth(), 5));
    area.removeFromBottom(gap / 2);
    bars_.setBounds(area.removeFromBottom(kBarHeight));
    area.removeFromBottom(gap / 2);
    steps_.setBounds(area.removeFromBottom(roomy ? juce::jmin(72, getHeight() / 6) : 28));
    area.removeFromBottom(gap);

    volume_.setBounds(area.removeFromRight(kFaderWidth));
    area.removeFromRight(theme::spaceS);

    auto top = area.removeFromTop(theme::smallControlHeight);
    const int cell = juce::jmin(24, (top.getWidth() - 3 * theme::spaceXs) / 4);
    numberArea_ = top.removeFromLeft(cell);
    top.removeFromLeft(theme::spaceXs);
    solo_.setBounds(top.removeFromLeft(cell));
    top.removeFromLeft(theme::spaceXs);
    mute_.setBounds(top.removeFromLeft(cell));
    menu_.setBounds(top.removeFromRight(cell));

    area.removeFromTop(gap);
    titleArea_ = area.removeFromTop(roomy ? 20 : 15);
    const int knobRow = juce::jlimit(32, 72, (getHeight() - 160) / 3);
    auto knobArea = area.removeFromBottom(juce::jmin(2 * knobRow + theme::spaceXs, area.getHeight() - 12));
    promptArea_ = area.withTrimmedBottom(gap / 2);

    const int width = (knobArea.getWidth() - theme::spaceS) / 2;
    const int height = (knobArea.getHeight() - theme::spaceXs) / 2;
    for (int i = 0; i < kKnobCount; ++i)
        knobs_[static_cast<std::size_t>(i)]->setBounds(knobArea.getX() + (i % 2) * (width + theme::spaceS),
                                                       knobArea.getY() + (i / 2) * (height + theme::spaceXs),
                                                       width, height);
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

    const auto circle = numberArea_.toFloat().withSizeKeepingCentre(19.0f, 19.0f);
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
    const int lines =
        juce::jmax(1, static_cast<int>(static_cast<float>(promptArea_.getHeight()) / promptFont.getHeight()));
    g.drawFittedText(view_.prompt.isEmpty() ? juce::String("No prompt") : view_.prompt, promptArea_,
                     juce::Justification::topLeft, lines, 1.0f);

    g.setColour(view_.failed ? theme::bad : view_.working ? theme::busy : theme::dim);
    g.setFont(theme::mono(theme::typeTiny, true));
    g.drawText(view_.state, stateArea_, juce::Justification::centredLeft, true);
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
