// The prompt field with the style, element and mood lists (requirement U4), and the choices for the harmony
// (F2) and for the change of the current sound (F4).
#pragma once
#include "ui/Theme.h"
#include "ui/TrackView.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class PromptSection final : public juce::Component {
public:
    PromptSection();

    /// Shows the prompt of the session, for example after the model replaced the names in it (G2). Text that
    /// the user typed stays until it is in the session, but it does not go to a different session.
    void setPrompt(std::uint64_t sessionNumber, std::uint64_t trackId, const juce::String&);
    void setTrackName(const juce::String&); // for the accessible names
    void setMatchHarmony(bool);
    std::function<void(bool)> onMatchHarmonyChange;
    /// The checkboxes for Adapt. "Keep composition" shows only while Adapt is on, so preferredHeight() can
    /// change.
    void setAdapt(const TrackView&);
    std::function<void(bool)> onAdaptChange;
    std::function<void(bool)> onKeepCompositionChange;
    std::function<void(const juce::String&)> onPromptChange;
    std::function<void()> onGenerate; // Command and Return
    /// Calls onPromptChange now if the field has text that the session does not have.
    void sendText();

    void resized() override;
    int preferredHeight() const;

private:
    class Field final : public juce::TextEditor {
    public:
        bool keyPressed(const juce::KeyPress&) override;
        void paintOverChildren(juce::Graphics&) override;
        std::function<void()> onGenerate;
    };

    void addCheckbox(juce::ToggleButton&, std::function<void(bool)>& onChange);
    void addPicker(juce::ComboBox&, const juce::String& name, const juce::StringArray& words);
    void appendWord(const juce::String&);

    juce::ComboBox style_;
    juce::ComboBox element_;
    juce::ComboBox mood_;
    Field editor_;
    juce::ToggleButton matchHarmony_{"Match harmony to existing tracks"};
    juce::ToggleButton adapt_{"Adapt current sound"};
    juce::ToggleButton keepComposition_{"Keep composition"};
    std::uint64_t sessionNumber_ = 0; // a different session can use the same ids
    std::uint64_t trackId_ = 0;
    juce::String sessionPrompt_;
    juce::String knownText_; // the text of the field when it was the same as in the session
};

} // namespace octet
