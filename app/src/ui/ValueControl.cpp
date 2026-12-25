#include "ui/ValueControl.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr double kDragPixels = 140.0; // the distance for the full range
constexpr double kFineFactor = 0.1;
constexpr double kWheelFactor = 0.25;

} // namespace

/// Gives a screen reader the value as the user sees it.
class ValueControl::AccessibleValue final : public juce::AccessibilityValueInterface {
public:
    explicit AccessibleValue(ValueControl& control) : control_(control) {}
    bool isReadOnly() const override { return false; }
    double getCurrentValue() const override { return control_.position(); }
    juce::String getCurrentValueAsString() const override { return control_.valueText(); }
    void setValue(double value) override { control_.changeInOneStep(value); }
    void setValueAsString(const juce::String& text) override {
        if (const auto position = control_.positionForText ? control_.positionForText(text) : std::nullopt)
            control_.changeInOneStep(*position);
    }
    AccessibleValueRange getRange() const override { return {{0.0, 1.0}, control_.keyStep_}; }

private:
    ValueControl& control_;
};

ValueControl::ValueControl() : accent_(theme::accent) {
    setWantsKeyboardFocus(true);
    setRepaintsOnMouseActivity(false);
}

ValueControl::~ValueControl() {
    endDrag(); // the host must get the end of each gesture
}

void ValueControl::setPosition(double position) {
    // While the user drags, the control leads. A rounded value from the session would stop slow movements.
    if (!dragging_)
        showPosition(position);
}

void ValueControl::showPosition(double position) {
    const double limited = juce::jlimit(0.0, 1.0, position);
    if (limited == position_)
        return;
    position_ = limited;
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void ValueControl::setAccentColour(juce::Colour colour) {
    if (std::exchange(accent_, colour) != colour)
        repaint();
}

juce::String ValueControl::valueText() const {
    return textForPosition ? textForPosition(position_)
                           : juce::String(juce::roundToInt(position_ * 100.0)) + " %";
}

void ValueControl::changeTo(double position) {
    showPosition(position);
    if (onChange)
        onChange(position_);
}

/// A key can change the value during a drag. The change is then a part of the gesture of the drag, because a
/// host does not accept a gesture in a gesture.
void ValueControl::doInGesture(const std::function<void()>& change) {
    const bool isOwnGesture = !dragging_;
    if (isOwnGesture && onGestureStart)
        onGestureStart();
    change();
    if (isOwnGesture && onGestureEnd)
        onGestureEnd();
}

void ValueControl::changeInOneStep(double position) {
    if (isEnabled())
        doInGesture([&] { changeTo(position); });
}

void ValueControl::reset() {
    if (onReset && isEnabled())
        doInGesture(onReset);
}

void ValueControl::mouseDown(const juce::MouseEvent& event) {
    dragCancelled_ = false;
    if (!isEnabled() || (event.mods.isPopupMenu() && handleContextClick(event)))
        return;
    clickOnValue_ = valueArea().contains(event.getPosition());
    lastDragPoint_ = event.position;
}

void ValueControl::mouseDrag(const juce::MouseEvent& event) {
    if (!isEnabled() || dragCancelled_ || event.mods.isPopupMenu())
        return;
    if (!dragging_) {
        if (!event.mouseWasDraggedSinceMouseDown())
            return;
        dragging_ = true;
        if (onGestureStart)
            onGestureStart();
    }
    // Each step adds to the current value, so the knob does not jump when the user presses or releases Shift.
    const auto moved = event.position - lastDragPoint_;
    lastDragPoint_ = event.position;
    const double pixels = dragsHorizontally_ ? moved.x - moved.y : -moved.y;
    changeTo(position_ + pixels / kDragPixels * (event.mods.isShiftDown() ? kFineFactor : 1.0));
}

void ValueControl::endDrag() {
    if (!std::exchange(dragging_, false))
        return;
    repaint();
    if (onGestureEnd)
        onGestureEnd();
}

void ValueControl::cancelInteraction() {
    endDrag();
    closeValueEditor(false);
    dragCancelled_ = true;
    clickOnValue_ = false;
}

void ValueControl::mouseUp(const juce::MouseEvent& event) {
    const bool wasDrag = dragging_;
    endDrag();
    if (!wasDrag && clickOnValue_ && event.getNumberOfClicks() == 1 && isEnabled())
        showValueEditor();
    clickOnValue_ = false;
}

void ValueControl::mouseDoubleClick(const juce::MouseEvent& event) {
    if (!valueArea().contains(event.getPosition()))
        reset();
}

void ValueControl::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) {
    if (!isEnabled() || (wheelNeedsFocus_ && !hasKeyboardFocus(true))) {
        Component::mouseWheelMove(event, wheel);
        return;
    }
    if (wheel.isInertial) // the user does not touch the trackpad any more
        return;
    const double amount = (wheel.isReversed ? -wheel.deltaY : wheel.deltaY) * kWheelFactor;
    if (amount != 0.0 && !dragging_)
        changeInOneStep(position_ + amount * (event.mods.isShiftDown() ? kFineFactor : 1.0));
}

bool ValueControl::keyPressed(const juce::KeyPress& key) {
    if (!isEnabled() || key.getModifiers().isCommandDown() || key.getModifiers().isAltDown())
        return false;
    const double step = keyStep_ * (key.getModifiers().isShiftDown() ? kFineFactor : 1.0);
    if (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::rightKey))
        changeInOneStep(position_ + step);
    else if (key.isKeyCode(juce::KeyPress::downKey) || key.isKeyCode(juce::KeyPress::leftKey))
        changeInOneStep(position_ - step);
    else if (key.isKeyCode(juce::KeyPress::returnKey))
        showValueEditor();
    else if (key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey))
        reset();
    else
        return false;
    return true;
}

void ValueControl::showValueEditor() {
    if (editor_ != nullptr || !positionForText || !isEnabled())
        return;
    editor_ = std::make_unique<juce::TextEditor>("Value");
    editor_->setTitle(getTitle() + " value");
    editor_->setFont(theme::font(theme::typeSmall));
    editor_->setJustification(juce::Justification::centred);
    editor_->setIndents(1, 1);
    editorStartText_ = valueText();
    editor_->setText(editorStartText_, juce::dontSendNotification);
    editor_->onReturnKey = [this] { closeValueEditor(true); };
    editor_->onEscapeKey = [this] { closeValueEditor(false); };
    editor_->onFocusLost = [this] { closeValueEditor(true); };
    addAndMakeVisible(*editor_);
    editor_->setBounds(editorArea());
    editor_->grabKeyboardFocus();
    editor_->selectAll();
}

void ValueControl::closeValueEditor(bool useText) {
    if (editor_ == nullptr)
        return;
    // The editor calls this function, so it must exist until the call is complete.
    std::shared_ptr<juce::TextEditor> old = std::move(editor_);
    old->onFocusLost = nullptr;
    const auto text = old->getText();
    const bool hadFocus = old->hasKeyboardFocus(true);
    old->setVisible(false);
    juce::MessageManager::callAsync([old] {});

    // Not a comparison with valueText(): automation can move the value while the field is open, and the old
    // text would then replace the new value.
    const bool isEdited = text != editorStartText_;
    const auto position = useText && positionForText && isEdited ? positionForText(text) : std::nullopt;
    if (hadFocus)
        grabKeyboardFocus();
    if (position)
        changeInOneStep(*position);
}

std::unique_ptr<juce::AccessibilityHandler> ValueControl::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::slider,
        juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press,
                                               [this] { showValueEditor(); }),
        juce::AccessibilityHandler::Interfaces{std::make_unique<AccessibleValue>(*this)});
}

} // namespace octet
