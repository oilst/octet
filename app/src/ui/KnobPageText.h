// The names, the texts, the keys and the marks of the knob pages (F7).
#pragma once
#include "ui/TrackView.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace octet {

juce::String nameOf(KnobPage);      // "Filter"
juce::String shortNameOf(KnobPage); // "Fi"
/// For a screen reader, for example ", 2 locked knobs, 3 steps with values". Empty without a mark.
juce::String describeMarks(const KnobPageView&);
/// The tooltip of the button and of the cell.
juce::String knobPageTooltip(KnobPage, const KnobPageView&);
/// "1 step has its own value." or "3 steps have their own value." Empty for 0.
juce::String stepsWithValueText(int steps);

/// The knob page of the keys 1 to 4. The keys of the number pad stay for the host. No page if a text field
/// has the focus, because the key is then a digit.
std::optional<KnobPage> knobPageOfKey(const juce::KeyPress&);

/// The width at the right side of a button and of a cell that only the marks use.
inline constexpr int kKnobPageMarkWidth = 5;
/// A diamond at the top: a step has a value. A lock at the bottom: a knob is locked.
void drawKnobPageMarks(juce::Graphics&, juce::Rectangle<float> area, const KnobPageView&, juce::Colour);

} // namespace octet
