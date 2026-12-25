#include "ui/KnobControl.h"
#include "plugin/KnobText.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr float kStartAngle = -0.75f * juce::MathConstants<float>::pi;
constexpr float kEndAngle = 0.75f * juce::MathConstants<float>::pi;
constexpr int kLargeDial = 54;
constexpr int kSideBySideWidth = 84; // from this width, the text of a small knob is beside the dial
constexpr int kThreeLineHeight = 54; // from this height, a small knob shows its value below the label
constexpr int kLockMarkWidth = 9;

float angleAt(double position) {
    return kStartAngle + static_cast<float>(position) * (kEndAngle - kStartAngle);
}

} // namespace

KnobControl::KnobControl(Size size) : size_(size) {
    setWheelNeedsFocus(true); // the pads and the side panel scroll
    textForPosition = [this](double position) {
        return juce::String::fromUTF8(knobTextAt(knob_, position).c_str());
    };
    positionForText = [this](const juce::String& text) {
        return parseKnobPosition(knob_, text.toStdString());
    };
    if (size == Size::large) {
        lockButton_.setHasFocusOutline(false);
        lockButton_.onClick = [this] { toggleLock(); };
        addAndMakeVisible(lockButton_);
    }
    setNoKnob();
}

void KnobControl::setKnob(const Knob& knob, const juce::String& context) {
    const bool sameText = knob.label == knob_.label && knob.locked == knob_.locked && knob.unit == knob_.unit;
    knob_ = knob;
    setEnabled(true);
    setPosition(knob.toNormalised(knob.value));
    setTitle(juce::String::fromUTF8(knob.label.c_str()) + ", " + context + (knob.locked ? ", locked" : ""));
    setTooltip(juce::String::fromUTF8(knob.label.c_str()) + ": " + valueText() +
               (knob.locked ? " (locked)" : "") +
               ". Drag up or down. Hold Shift for small steps. Double-click to reset.");
    updateLockButton();
    if (!sameText)
        repaint();
}

void KnobControl::setNoKnob() {
    knob_ = Knob{};
    knob_.label = "-";
    setPosition(0.0);
    setTitle("No knob");
    setTooltip({});
    setEnabled(false);
    updateLockButton();
    repaint();
}

void KnobControl::updateLockButton() {
    lockButton_.setButtonText(knob_.locked ? "Locked" : "Lock");
    lockButton_.setToggleState(knob_.locked, juce::dontSendNotification);
    lockButton_.setTitle((knob_.locked ? "Unlock " : "Lock ") + juce::String::fromUTF8(knob_.label.c_str()));
    lockButton_.setTooltip(
        "A locked knob keeps its meaning, range and value when the track gets a new version.");
}

void KnobControl::toggleLock() {
    if (onLockChange && isEnabled())
        onLockChange(!knob_.locked);
}

bool KnobControl::keyPressed(const juce::KeyPress& key) {
    if (isEnabled() && key == juce::KeyPress('l')) {
        toggleLock();
        return true;
    }
    return ValueControl::keyPressed(key);
}

bool KnobControl::handleContextClick(const juce::MouseEvent&) {
    const juce::Component::SafePointer<KnobControl> self(this);
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addItem("Type a value", [self] {
        if (self != nullptr)
            self->showValueEditor();
    });
    menu.addItem("Reset to the starting value", [self] {
        if (self != nullptr)
            self->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    });
    menu.addItem(knob_.locked ? "Unlock" : "Lock", [self] {
        if (self != nullptr)
            self->toggleLock();
    });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
    return true;
}

juce::Rectangle<int> KnobControl::editorArea() const {
    if (size_ == Size::large)
        return valueArea_.withSizeKeepingCentre(getWidth(), valueArea_.getHeight() + theme::spaceS);
    return getLocalBounds().withSizeKeepingCentre(getWidth(),
                                                  juce::jmin(getHeight(), theme::smallControlHeight));
}

void KnobControl::resized() {
    auto area = getLocalBounds();
    if (size_ == Size::large) {
        lockButton_.setBounds(area.removeFromBottom(theme::smallControlHeight).reduced(theme::spaceS, 0));
        area.removeFromBottom(theme::spaceXs);
        valueArea_ = area.removeFromBottom(theme::labelHeight);
        labelArea_ = area.removeFromBottom(theme::labelHeight);
        dialArea_ = area.withSizeKeepingCentre(juce::jmin(kLargeDial, area.getWidth(), area.getHeight()),
                                               juce::jmin(kLargeDial, area.getWidth(), area.getHeight()));
        return;
    }
    sideBySide_ = area.getWidth() >= kSideBySideWidth;
    if (sideBySide_) {
        const int dial = juce::jmin(area.getHeight(), area.getWidth() / 2);
        dialArea_ = area.removeFromLeft(dial).withSizeKeepingCentre(dial, dial).reduced(theme::spaceXs);
        area.removeFromLeft(theme::spaceXs);
        const auto text = area.withSizeKeepingCentre(area.getWidth(), theme::labelHeight * 2);
        labelArea_ = text.withHeight(theme::labelHeight);
        valueArea_ = text.withTrimmedTop(theme::labelHeight);
        return;
    }
    const int textHeight = theme::labelHeight - theme::spaceXs;
    valueArea_ =
        area.getHeight() >= kThreeLineHeight ? area.removeFromBottom(textHeight) : juce::Rectangle<int>();
    labelArea_ = area.removeFromBottom(textHeight);
    dialArea_ = area.withSizeKeepingCentre(area.getHeight(), area.getHeight());
}

void KnobControl::paintDial(juce::Graphics& g) const {
    const auto area = dialArea_.toFloat();
    const float stroke = juce::jmax(2.5f, area.getWidth() * 0.1f);
    const float radius = area.getWidth() * 0.5f - stroke * 0.5f - 1.0f;
    const auto centre = area.getCentre();
    const float angle = angleAt(position());
    const juce::PathStrokeType strokeType(stroke, juce::PathStrokeType::curved,
                                          juce::PathStrokeType::rounded);

    juce::Path track;
    track.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, kStartAngle, kEndAngle, true);
    g.setColour(theme::line);
    g.strokePath(track, strokeType);

    juce::Path value;
    value.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, kStartAngle,
                        juce::jmax(angle, kStartAngle + 0.01f), true);
    g.setColour(accentColour());
    g.strokePath(value, strokeType);

    const auto tip = centre.getPointOnCircumference(radius - stroke, angle);
    g.setColour(theme::text);
    g.drawLine({centre.getPointOnCircumference(radius * 0.35f, angle), tip}, 1.5f);

    const auto start =
        centre.getPointOnCircumference(radius + stroke * 0.5f, angleAt(knob_.toNormalised(knob_.def)));
    g.setColour(theme::dim);
    g.fillEllipse(juce::Rectangle<float>(2.5f, 2.5f).withCentre(start));
}

void KnobControl::paintLockMark(juce::Graphics& g, juce::Rectangle<float> area) const {
    const auto body = area.withSizeKeepingCentre(6.0f, 4.5f).translated(0.0f, 1.5f);
    juce::Path shackle;
    shackle.addCentredArc(body.getCentreX(), body.getY(), 2.0f, 2.8f, 0.0f,
                          -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    g.setColour(accentColour());
    g.fillRect(body);
    g.strokePath(shackle, juce::PathStrokeType(1.0f));
}

void KnobControl::paint(juce::Graphics& g) {
    if (!isEnabled())
        g.beginTransparencyLayer(0.35f);
    paintDial(g);

    const bool large = size_ == Size::large;
    const auto justification = sideBySide_ ? juce::Justification::centredLeft : juce::Justification::centred;
    const auto labelFont = theme::font(large ? theme::typeSmall : theme::typeTiny, true);
    auto label = labelArea_;
    if (!large && knob_.locked) {
        const auto text = juce::String::fromUTF8(knob_.label.c_str());
        const int textWidth = juce::GlyphArrangement::getStringWidthInt(labelFont, text) + 2;
        const int width = textWidth + kLockMarkWidth;
        if (width <= label.getWidth()) {
            label =
                sideBySide_ ? label.withWidth(width) : label.withSizeKeepingCentre(width, label.getHeight());
            paintLockMark(g, label.removeFromRight(kLockMarkWidth).toFloat());
        } else {
            // A long name needs the full width, so the mark goes into the gap at the bottom of the dial.
            paintLockMark(g, dialArea_.toFloat().removeFromBottom(static_cast<float>(kLockMarkWidth)));
        }
    }
    g.setColour(theme::text);
    g.setFont(labelFont);
    // A narrow pad has no room for the value, so the value replaces the label while the user holds the knob.
    const bool showValue = valueArea_.isEmpty() && isDragging();
    g.drawFittedText(showValue ? valueText() : juce::String::fromUTF8(knob_.label.c_str()), label,
                     justification, 1, 0.8f);
    if (!valueArea_.isEmpty()) {
        g.setColour(theme::dim);
        g.setFont(theme::mono(large ? theme::typeSmall : theme::typeTiny));
        g.drawText(isEnabled() ? valueText() : juce::String(), valueArea_, justification, true);
    }
    if (!isEnabled())
        g.endTransparencyLayer();
    if (hasKeyboardFocus(false)) {
        g.setColour(theme::accent);
        g.drawRoundedRectangle(
            dialArea_.toFloat().expanded(1.0f).getIntersection(getLocalBounds().toFloat()).reduced(1.0f),
            theme::radiusM, theme::strokeFocus);
    }
}

} // namespace octet
