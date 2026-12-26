#include "ui/StepText.h"
#include "ui/KnobPageText.h"
#include <algorithm>

namespace octet {
namespace {

juce::String toText(std::string_view text) {
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

/// "1 note" or "2 notes".
juce::String countText(int count, const juce::String& word) {
    return juce::String(count) + " " + word + (count == 1 ? "" : "s");
}

/// "C3", "C3 and G3" or "C3, D#3 and G3".
juce::String joinNames(const juce::StringArray& names) {
    const int last = names.size() - 1;
    return last < 1 ? names[0] : names.joinIntoString(", ", 0, last) + " and " + names[last];
}

juce::String describeNotes(const std::vector<Note>& notes, bool pitched) {
    juce::StringArray names;
    for (const Note& note : notes)
        names.add(noteText(note.pitch, pitched));
    return joinNames(names);
}

/// With the knob pages of a new sound (F7).
void addValues(juce::StringArray& words, const StepSettings& settings, bool hasKnobPages) {
    int numValues = 0;
    juce::StringArray pages;
    for (std::size_t i = 0; i < settings.values.size(); ++i)
        if (settings.values[i]) {
            ++numValues;
            pages.addIfNotAlreadyThere(nameOf(pageOfKnob(static_cast<int>(i))));
        }
    if (numValues == 0)
        return;
    words.add(countText(numValues, "knob value"));
    if (hasKnobPages)
        words.add(joinNames(pages));
}

void addSettings(juce::StringArray& words, const StepSettings& settings, bool hasKnobPages) {
    addValues(words, settings, hasKnobPages);
    if (settings.retrig)
        words.add("retrig " + toText(name(settings.retrig->rate)));
    if (settings.condition)
        words.add(describeCondition(*settings.condition));
    if (settings.shift != 0.0)
        words.add("shift " + juce::String(juce::roundToInt(settings.shift * 100.0)) + " percent");
}

} // namespace

juce::String noteText(int pitch, bool pitched) {
    if (pitched)
        return toText(noteName(pitch)) + juce::String(pitch / 12 - 1);
    const auto drum =
        std::find_if(kDrums.begin(), kDrums.end(), [&](const Drum& d) { return d.pitch == pitch; });
    return drum != kDrums.end() ? juce::String(drum->name) : "Drum " + juce::String(pitch);
}

juce::String describeCondition(const StepCondition& condition) {
    const juce::String start = condition.inverted ? "condition not " : "condition ";
    switch (condition.kind) {
    case StepCondition::Kind::probability:
        return start + juce::String(condition.percent) + " percent";
    case StepCondition::Kind::ratio:
        return start + juce::String(condition.a) + " of " + juce::String(condition.b);
    case StepCondition::Kind::first:
        return start + "first cycle";
    }
    return {};
}

juce::String describeStep(const SequencerView& view, int step, bool isSelected) {
    juce::StringArray words{"step " + juce::String(step + 1),
                            "page " + juce::String(step / kStepsPerBar + 1)};
    if (step >= 0 && step < static_cast<int>(view.steps.size())) {
        const auto& content = view.steps[static_cast<std::size_t>(step)];
        if (content.notes.empty()) {
            words.add("no note");
        } else {
            words.add(countText(static_cast<int>(content.notes.size()), "note"));
            words.add(describeNotes(content.notes, view.pitched));
        }
        if (content.hasContent())
            words.add(content.muted ? "off" : "on");
        addSettings(words, content.settings, view.hasKnobPages);
    }
    if (step >= view.playedSteps)
        words.add("after the end of the track");
    if (isSelected)
        words.add("selected");
    return words.joinIntoString(", ");
}

} // namespace octet
