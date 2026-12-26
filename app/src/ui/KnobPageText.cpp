#include "ui/KnobPageText.h"
#include "ui/OctetLookAndFeel.h"

namespace octet {
namespace {

constexpr auto kMarkSize = static_cast<float>(kKnobPageMarkWidth);
constexpr float kLockHeight = 6.0f;

/// "1 knob is locked." or "2 knobs are locked."
juce::String sentence(int count, const char* one, const char* more) {
    return count == 1 ? juce::String(one) : juce::String(count) + more;
}

} // namespace

juce::String nameOf(KnobPage page) {
    const auto text = name(page);
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

juce::String shortNameOf(KnobPage page) {
    switch (page) {
    case KnobPage::texture:
        return "Tx";
    case KnobPage::shape:
        return "Sh";
    case KnobPage::effects:
        return "Fx";
    case KnobPage::filter:
        return "Fi";
    }
    return {};
}

juce::String describeMarks(const KnobPageView& view) {
    juce::String text;
    if (view.lockedKnobs > 0)
        text << ", " << sentence(view.lockedKnobs, "1 locked knob", " locked knobs");
    if (view.stepsWithValue > 0)
        text << ", " << sentence(view.stepsWithValue, "1 step with values", " steps with values");
    if (view.valuesOfStep > 0)
        text << ", " << sentence(view.valuesOfStep, "1 knob with a value for this step",
                                 " knobs with a value for this step");
    return text;
}

juce::String knobPageTooltip(KnobPage page, const KnobPageView& view) {
    juce::String text = "Shows the " + nameOf(page).toLowerCase() + " knobs of this track. Keys 1 to 4.";
    if (view.lockedKnobs > 0)
        text << " " << sentence(view.lockedKnobs, "1 knob is locked.", " knobs are locked.");
    if (view.stepsWithValue > 0)
        text << " " << stepsWithValueText(view.stepsWithValue);
    if (view.valuesOfStep > 0)
        text << " " << sentence(view.valuesOfStep, "1 knob has a value for this step.",
                                " knobs have a value for this step.");
    return text;
}

juce::String stepsWithValueText(int steps) {
    if (steps <= 0)
        return {};
    return sentence(steps, "1 step has its own value.", " steps have their own value.");
}

std::optional<KnobPage> knobPageOfKey(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown() ||
        dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return std::nullopt;
    for (const KnobPage page : kKnobPages)
        if (key.isKeyCode('1' + static_cast<int>(page)))
            return page;
    return std::nullopt;
}

void drawKnobPageMarks(juce::Graphics& g, juce::Rectangle<float> area, const KnobPageView& view,
                       juce::Colour colour) {
    g.setColour(colour);
    if (view.hasValue()) {
        juce::Path diamond;
        diamond.addPolygon(area.withHeight(kMarkSize).getCentre(), 4, kMarkSize * 0.5f);
        g.fillPath(diamond);
    }
    if (view.lockedKnobs > 0)
        drawLock(g, area.removeFromBottom(kLockHeight).getCentre(), kMarkSize);
}

} // namespace octet
