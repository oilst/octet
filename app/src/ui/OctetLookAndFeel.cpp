#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {
namespace {

juce::LookAndFeel_V4::ColourScheme makeScheme() {
    return {theme::background, theme::field, theme::panel, theme::line, theme::text,
            theme::line,       theme::text,  theme::line,  theme::text};
}

float buttonRadius(int height) {
    return juce::jmin(theme::radiusM, static_cast<float>(height) * 0.33f);
}

constexpr int kArrowWidth = 18;
constexpr int kTickBoxSize = 14;
constexpr int kTickTextStart = theme::spaceS + kTickBoxSize + theme::spaceM; // of a checkbox

juce::Font toggleFont() {
    return theme::font(theme::typeSmall);
}

void drawDropdown(juce::Graphics& g, const juce::Component& component, juce::Colour fill) {
    const auto area = component.getLocalBounds().toFloat();
    const float radius = buttonRadius(component.getHeight());
    g.setColour(fill);
    g.fillRoundedRectangle(area.reduced(0.5f), radius);
    g.setColour(theme::line);
    g.drawRoundedRectangle(area.reduced(0.5f), radius, 1.0f);

    const juce::Point<float> centre(area.getRight() - 11.0f, area.getCentreY());
    juce::Path arrow;
    arrow.addTriangle(centre.translated(-4.0f, -2.0f), centre.translated(4.0f, -2.0f),
                      centre.translated(0.0f, 3.0f));
    g.setColour(theme::dim);
    g.fillPath(arrow);
    drawFocus(g, component, radius);
}

} // namespace

void drawFocus(juce::Graphics& g, const juce::Component& component, float radius, FocusGround ground) {
    if (component.hasKeyboardFocus(false))
        drawFocusFrame(g, component.getLocalBounds().toFloat(), radius, theme::strokeFocus, ground);
}

void drawFocusFrame(juce::Graphics& g, juce::Rectangle<float> area, float radius, float stroke,
                    FocusGround ground) {
    const bool isOnFill = ground == FocusGround::lightFill;
    if (isOnFill) {
        g.setColour(theme::background);
        g.drawRoundedRectangle(area.reduced(stroke + 0.5f), radius, 1.0f);
    }
    g.setColour(isOnFill ? theme::text : theme::accent);
    g.drawRoundedRectangle(area.reduced(stroke * 0.5f), radius, stroke);
}

/// The other shapes can be behind the diamond, so it has an edge in the colour of the background.
void drawDiamond(juce::Graphics& g, juce::Rectangle<float> area, bool isOutline) {
    juce::Path diamond;
    diamond.addPolygon(area.getCentre(), 4, area.getWidth() * 0.5f);
    g.setColour(theme::panel);
    g.strokePath(diamond, juce::PathStrokeType(3.0f));
    if (isOutline)
        g.fillPath(diamond);
    g.setColour(theme::text);
    if (isOutline)
        g.strokePath(diamond, juce::PathStrokeType(1.0f));
    else
        g.fillPath(diamond);
}

void drawLock(juce::Graphics& g, juce::Point<float> centre, float width) {
    const float scale = width / 6.0f;
    const auto body =
        juce::Rectangle<float>(width, 4.5f * scale).withCentre(centre.translated(0.0f, 1.5f * scale));
    juce::Path shackle;
    shackle.addCentredArc(body.getCentreX(), body.getY(), 2.0f * scale, 2.8f * scale, 0.0f,
                          -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    g.fillRect(body);
    g.strokePath(shackle, juce::PathStrokeType(1.0f));
}

void makeSectionTitle(juce::Label& label, const juce::String& text) {
    label.setText(text, juce::dontSendNotification);
    label.setFont(theme::font(theme::typeSmall, true));
    label.setColour(juce::Label::textColourId, theme::dim);
    label.setBorderSize({});
}

void scrollToFocus() {
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused == nullptr)
        return;
    for (auto* viewport = focused->findParentComponentOfClass<juce::Viewport>(); viewport != nullptr;
         viewport = viewport->findParentComponentOfClass<juce::Viewport>()) {
        const auto* content = viewport->getViewedComponent();
        if (content == nullptr || !content->isParentOf(focused))
            continue; // a scroll bar has the focus
        const auto wanted = content->getLocalArea(focused, focused->getLocalBounds());
        const auto shown = viewport->getViewArea();
        const int top =
            juce::jmax(juce::jmin(shown.getY(), wanted.getY()), wanted.getBottom() - shown.getHeight());
        viewport->setViewPosition(shown.getX(), top);
    }
}

OctetLookAndFeel::OctetLookAndFeel() : LookAndFeel_V4(makeScheme()) {
    setColour(juce::TextButton::buttonColourId, theme::button);
    setColour(juce::TextButton::buttonOnColourId, theme::text);
    setColour(juce::TextButton::textColourOffId, theme::text);
    setColour(juce::TextButton::textColourOnId, theme::onLight);
    setColour(juce::ComboBox::backgroundColourId, theme::field);
    setColour(juce::ComboBox::outlineColourId, theme::line);
    setColour(juce::ComboBox::arrowColourId, theme::dim);
    setColour(juce::TextEditor::backgroundColourId, theme::field);
    setColour(juce::TextEditor::outlineColourId, theme::line);
    setColour(juce::TextEditor::focusedOutlineColourId, theme::accent);
    setColour(juce::TextEditor::highlightColourId, theme::accent.withAlpha(0.35f));
    setColour(juce::CaretComponent::caretColourId, theme::accent);
    setColour(juce::Label::textColourId, theme::text);
    setColour(juce::ScrollBar::thumbColourId, theme::dim.withAlpha(0.6f));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, theme::line);
    setColour(juce::PopupMenu::headerTextColourId, theme::dim);
    setColour(juce::TooltipWindow::backgroundColourId, theme::panel);
    setColour(juce::TooltipWindow::outlineColourId, theme::line);
    setColour(juce::TooltipWindow::textColourId, theme::text);
}

juce::Font OctetLookAndFeel::getTextButtonFont(juce::TextButton&, int height) {
    return theme::font(height <= theme::smallControlHeight ? theme::typeSmall : theme::typeBody, true);
}

void OctetLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                            const juce::Colour& colour, bool isOver, bool isDown) {
    const auto area = button.getLocalBounds().toFloat().reduced(0.5f);
    const float radius = buttonRadius(button.getHeight());
    const bool enabled = button.isEnabled();
    const auto fill = isDown ? colour.brighter(0.25f) : isOver ? colour.brighter(0.12f) : colour;
    g.setColour(enabled ? fill : fill.withMultipliedAlpha(0.45f));
    g.fillRoundedRectangle(area, radius);
    g.setColour(theme::line.withMultipliedAlpha(enabled ? 1.0f : 0.6f));
    g.drawRoundedRectangle(area, radius, 1.0f);
    drawFocus(g, button, radius,
              colour.getPerceivedBrightness() > 0.5f ? FocusGround::lightFill : FocusGround::dark);
}

void OctetLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) {
    const auto id =
        button.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId;
    g.setColour(button.findColour(id).withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.6f));
    g.setFont(getTextButtonFont(button, button.getHeight()));
    const int margin = juce::jmin(theme::spaceM, button.getWidth() / 10);
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(margin, 0),
                     juce::Justification::centred, 1, 0.8f);
}

/// The tick shows the state, not only a colour (U6).
void OctetLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool isOver,
                                        bool isDown) {
    const float alpha = button.isEnabled() ? 1.0f : 0.45f;
    const auto box = button.getLocalBounds()
                         .withTrimmedLeft(theme::spaceS)
                         .removeFromLeft(kTickBoxSize)
                         .withSizeKeepingCentre(kTickBoxSize, kTickBoxSize)
                         .toFloat()
                         .reduced(0.5f);
    g.setColour((isOver || isDown ? theme::field.brighter(0.12f) : theme::field).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(box, theme::radiusS);
    g.setColour(theme::dim.withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(box, theme::radiusS, 1.0f);
    g.setColour(theme::text.withMultipliedAlpha(alpha));
    if (button.getToggleState()) {
        juce::Path tick;
        tick.startNewSubPath(box.getRelativePoint(0.22f, 0.52f));
        tick.lineTo(box.getRelativePoint(0.42f, 0.73f));
        tick.lineTo(box.getRelativePoint(0.79f, 0.28f));
        g.strokePath(tick, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    }
    g.setFont(toggleFont());
    g.drawText(button.getButtonText(), button.getLocalBounds().withTrimmedLeft(kTickTextStart),
               juce::Justification::centredLeft, true);
    drawFocus(g, button, buttonRadius(button.getHeight()));
}

void OctetLookAndFeel::changeToggleButtonWidthToFitText(juce::ToggleButton& button) {
    const int textWidth = juce::GlyphArrangement::getStringWidthInt(toggleFont(), button.getButtonText());
    button.setSize(kTickTextStart + textWidth + theme::spaceM, button.getHeight());
}

void OctetLookAndFeel::drawComboBox(juce::Graphics& g, int, int, bool, int, int, int, int,
                                    juce::ComboBox& box) {
    drawDropdown(g, box, box.findColour(juce::ComboBox::backgroundColourId));
}

void MenuButton::paintButton(juce::Graphics& g, bool isOver, bool isDown) {
    drawDropdown(g, *this, isOver || isDown ? theme::field.brighter(0.12f) : theme::field);
    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeBody));
    g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(theme::spaceM).withTrimmedRight(kArrowWidth),
               juce::Justification::centredLeft, true);
}

juce::Font OctetLookAndFeel::getComboBoxFont(juce::ComboBox&) {
    return theme::font(theme::typeBody);
}

void OctetLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBounds(1, 1, box.getWidth() - kArrowWidth, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

juce::Font OctetLookAndFeel::getPopupMenuFont() {
    return theme::font(theme::typeBody);
}

void OctetLookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height,
                                                juce::TextEditor& editor) {
    g.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle(juce::Rectangle<int>(width, height).toFloat(), theme::radiusM);
}

void OctetLookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height,
                                             juce::TextEditor& editor) {
    const bool focused = editor.hasKeyboardFocus(true);
    g.setColour(editor.findColour(focused ? juce::TextEditor::focusedOutlineColourId
                                          : juce::TextEditor::outlineColourId));
    const float stroke = focused ? theme::strokeFocus : 1.0f;
    g.drawRoundedRectangle(juce::Rectangle<int>(width, height).toFloat().reduced(stroke * 0.5f),
                           theme::radiusM, stroke);
}

void OctetLookAndFeel::drawCornerResizer(juce::Graphics& g, int width, int height, bool isOver, bool) {
    const auto corner =
        juce::Rectangle<int>(width, height).toFloat().getBottomRight().translated(-2.0f, -2.0f);
    g.setColour(isOver ? theme::text : theme::dim.withAlpha(0.6f));
    for (const float length : {4.0f, 8.0f, 12.0f})
        g.drawLine(corner.x - length, corner.y, corner.x, corner.y - length, 1.2f);
}

} // namespace octet
