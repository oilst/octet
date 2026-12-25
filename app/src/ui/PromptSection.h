// The prompt field with the style, element and mood lists (requirement U4).
#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class PromptSection final : public juce::Component {
public:
    PromptSection();

    /// Shows the prompt of the session, for example after the model replaced the names in it (G2). Text that
    /// the user typed stays until it is in the session.
    void setPrompt(std::uint64_t trackId, const juce::String&);
    void setTrackName(const juce::String&); // for the accessible names
    std::function<void(const juce::String&)> onPromptChange;
    std::function<void()> onGenerate; // Command and Return
    /// Calls onPromptChange now if the field has text that the session does not have.
    void sendText();

    void resized() override;
    static constexpr int kMinimumHeight = 96;

private:
    class Field final : public juce::TextEditor {
    public:
        bool keyPressed(const juce::KeyPress&) override;
        std::function<void()> onGenerate;
    };

    void addPicker(juce::ComboBox&, const juce::String& name, const juce::StringArray& words);
    void appendWord(const juce::String&);

    juce::ComboBox style_;
    juce::ComboBox element_;
    juce::ComboBox mood_;
    Field editor_;
    std::uint64_t trackId_ = 0;
    juce::String sessionPrompt_;
    juce::String knownText_; // the text of the field when it was the same as in the session
};

} // namespace octet
