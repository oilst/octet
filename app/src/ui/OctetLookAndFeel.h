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

/// Draws the frame that shows the keyboard focus (U6).
void drawFocus(juce::Graphics&, const juce::Component&, float radius);

} // namespace octet
