// The prompt field with the style, element and mood lists (requirement U4).
#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class PromptSection final : public juce::Component {
public:
    PromptSection();

    /// Shows the prompt of the session. Text that the user typed stays until the session has a different
    /// prompt.
    void setPrompt(std::uint64_t trackId, const juce::String&);
    void setTrackName(const juce::String&); // for the accessible names
    std::function<void(const juce::String&)> onPromptChange;

    void resized() override;
    static constexpr int kMinimumHeight = 96;

private:
    void addPicker(juce::ComboBox&, const juce::String& name, const juce::StringArray& words);
    void appendWord(const juce::String&);

    juce::ComboBox style_;
    juce::ComboBox element_;
    juce::ComboBox mood_;
    juce::TextEditor editor_;
    std::uint64_t trackId_ = 0;
    juce::String sessionPrompt_;
};

} // namespace octet
