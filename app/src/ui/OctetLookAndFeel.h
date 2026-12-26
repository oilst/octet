// The violet night look for all standard JUCE controls.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class OctetLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    OctetLookAndFeel();

    juce::Font getTextButtonFont(juce::TextButton&, int height) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool isOver,
                              bool isDown) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool isOver, bool isDown) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool isOver, bool isDown) override;
    void changeToggleButtonWidthToFitText(juce::ToggleButton&) override;
    void drawComboBox(juce::Graphics&, int width, int height, bool isDown, int buttonX, int buttonY,
                      int buttonWidth, int buttonHeight, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void fillTextEditorBackground(juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline(juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawCornerResizer(juce::Graphics&, int width, int height, bool isOver, bool isDragging) override;
};

/// A button that opens a menu. It looks like a combo box, so the user sees that there is a choice.
class MenuButton final : public juce::TextButton {
public:
    using juce::TextButton::TextButton;
    void paintButton(juce::Graphics&, bool isOver, bool isDown) override;
};

/// What is behind the frame of the keyboard focus. A light fill can have the usual colour of the frame, for
/// example the colour of track 6. The frame is then white, with a dark line at its inner side.
enum class FocusGround { dark, lightFill };
/// Draws the frame that shows the keyboard focus (U6), if the component has it.
void drawFocus(juce::Graphics&, const juce::Component&, float radius, FocusGround = FocusGround::dark);
void drawFocusFrame(juce::Graphics&, juce::Rectangle<float> area, float radius, float stroke, FocusGround);
/// The sign of a step value (F6). An outline: the step is muted.
void drawDiamond(juce::Graphics&, juce::Rectangle<float> area, bool isOutline);
/// The sign of a locked knob, `width` pixels wide, in the present colour (K4).
void drawLock(juce::Graphics&, juce::Point<float> centre, float width);
/// The small, dim title of a section or a row in the side panel.
void makeSectionTitle(juce::Label&, const juce::String& text);
/// Moves the viewports around the component with the keyboard focus, so that the user can see it.
void scrollToFocus();

} // namespace octet
