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
    void setKeyStep(double step) noexcept { keyStep_ = step; }
    void setAccentColour(juce::Colour);
    juce::Colour accentColour() const noexcept { return accent_; }

    /// Opens a field in which the user types the value.
    void showValueEditor();
    /// Ends the drag and closes the value field without a change. The owner calls this before the control
    /// shows a different track. If the user still holds the mouse button, the rest of the movement does
    /// nothing.
    void cancelInteraction();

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
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

protected:
    /// The control then also follows a drag to the right.
    void setDragsHorizontally(bool does) noexcept { dragsHorizontally_ = does; }
    bool isDragging() const noexcept { return dragging_; }
    /// The part of the control where a click opens the value editor. Empty: only the Return key opens it.
    virtual juce::Rectangle<int> valueArea() const { return {}; }
    virtual juce::Rectangle<int> editorArea() const { return getLocalBounds(); }
    /// Returns true if the subclass used the click, for example for a menu.
    virtual bool handleContextClick(const juce::MouseEvent&) { return false; }

private:
    class AccessibleValue;

    void showPosition(double position);
    void changeTo(double position);
    void changeInOneStep(double position);
    void doInGesture(const std::function<void()>& change);
    void reset();
    void closeValueEditor(bool useText);
    void endDrag();

    double position_ = 0.0;
    double keyStep_ = 0.03;
    bool wheelNeedsFocus_ = false;
    bool dragging_ = false;
    bool dragCancelled_ = false; // until the next click
    bool clickOnValue_ = false;
    bool dragsHorizontally_ = false;
    juce::Point<float> lastDragPoint_;
    juce::Colour accent_;
    std::unique_ptr<juce::TextEditor> editor_;
    juce::String editorStartText_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValueControl)
};

} // namespace octet
