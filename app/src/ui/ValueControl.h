// The behaviour that knobs, faders and the tempo control share (requirements U6, U7):
// vertical drag, Shift for fine adjustment, double-click to reset, arrow keys, mouse wheel and typed values.
#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

namespace octet {

class ValueControl : public juce::Component, public juce::SettableTooltipClient {
public:
    ValueControl();
    ~ValueControl() override;

    /// Shows a value from 0 to 1. It does not call onChange.
    void setPosition(double);
    double position() const noexcept { return position_; }
    /// For controls in a view that scrolls: the wheel then changes the value only while the control has the
    /// focus.
    void setWheelNeedsFocus(bool needs) noexcept { wheelNeedsFocus_ = needs; }
    void setKeyStep(double step) noexcept;
    /// For a control that rounds its value to steps: each arrow key moves it by one full step, also with
    /// Shift, and one step of the wheel is never longer than on a control with 100 steps.
    void setFullSteps(double step) noexcept;
    void setAccentColour(juce::Colour);
    juce::Colour accentColour() const noexcept { return accent_; }

    /// Opens a field in which the user types the value.
    void showValueEditor();
    /// Ends the gesture and closes the value field without a change. The owner calls this before the control
    /// shows a different track. If the user still holds the mouse button, the rest of the movement does
    /// nothing.
    void cancelInteraction();

    /// A drag is one gesture, and also a movement of the wheel until a short pause. Each key and each typed
    /// value is a gesture.
    std::function<void()> onGestureStart;
    std::function<void()> onGestureEnd;
    std::function<void(double position)> onChange;
    std::function<void()> onReset;
    std::function<juce::String(double position)> textForPosition;
    std::function<std::optional<double>(const juce::String&)> positionForText;

    juce::String valueText() const;

    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void enablementChanged() override { repaint(); }
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override;
    void focusOfChildComponentChanged(FocusChangeType) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

protected:
    /// The control then also follows a drag to the right.
    void setDragsHorizontally(bool does) noexcept { dragsHorizontally_ = does; }
    /// True during a drag and a movement of the wheel. The control then leads, see setPosition().
    bool isMoving() const noexcept { return movement_ != Movement::none; }
    /// The control follows the view again. Called before onGestureEnd.
    virtual void movementEnded() {}
    /// The part of the control where a click opens the value editor. Empty: only the Return key opens it.
    virtual juce::Rectangle<int> valueArea() const { return {}; }
    virtual juce::Rectangle<int> editorArea() const { return getLocalBounds(); }
    /// The same as a double-click.
    void reset();
    /// Returns true if the subclass used the click, for example for a menu.
    virtual bool handleContextClick(const juce::MouseEvent&) { return false; }

private:
    class AccessibleValue;
    enum class Movement { none, drag, wheel };
    static constexpr double kFineFactor = 0.1;
    static constexpr double kWheelFactor = 0.25;

    void showPosition(double position);
    void changeTo(double position);
    void changeInOneStep(double position);
    void doInGesture(const std::function<void()>& change);
    void closeValueEditor(bool useText);
    void startMovement(Movement);
    void endMovement();
    void endWheel();

    double position_ = 0.0;
    double keyStep_ = 0.03;
    double fineKeyStep_ = keyStep_ * kFineFactor; // with Shift
    double wheelFactor_ = kWheelFactor;
    bool wheelNeedsFocus_ = false;
    Movement movement_ = Movement::none;
    std::optional<double> nextPosition_; // from the view, after the last change of the movement
    juce::TimedCallback wheelPause_{[this] { endMovement(); }};
    bool dragCancelled_ = false; // until the next click
    bool clickOnValue_ = false;
    bool dragsHorizontally_ = false;
    juce::Point<float> lastDragPoint_; // on the screen
    juce::Colour accent_;
    std::unique_ptr<juce::TextEditor> editor_;
    juce::String editorStartText_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValueControl)
};

} // namespace octet
