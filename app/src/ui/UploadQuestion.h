// The question before the first audio goes to a provider (F5). It covers the editor, as the window for a
// preset, because a system window of a plugin can go behind the window of the host.
#pragma once
#include "ui/EarlyPress.h"
#include "ui/TextBlock.h"
#include <functional>

namespace octet {

enum class UploadAnswer { cancel, sendAudio, onlyValues };

class UploadQuestion final : public juce::Component {
public:
    UploadQuestion();

    /// Calls `onAnswer` one time, after this window closed. Without an answer, for example because the editor
    /// closes, `onAnswer` gets no call.
    void open(const juce::String& text, std::function<void(UploadAnswer)> onAnswer);
    std::function<void()> onClose;
    /// The same as the button "Cancel".
    void cancel() { close(UploadAnswer::cancel); }
    /// Is the Return key down now? For the tests, because only a real key event changes it.
    std::function<bool()> isReturnDown;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;

private:
    void connect(juce::TextButton&, UploadAnswer);
    void press(UploadAnswer);
    void close(UploadAnswer);

    std::function<void(UploadAnswer)> onAnswer_;
    EarlyPress earlyPress_;
    juce::Component::SafePointer<juce::Component> focusBefore_;

    juce::Rectangle<int> panelArea_;
    TextBlock title_{theme::typeHeading};
    TextBlock text_{theme::typeBody};
    juce::TextButton cancel_{"Cancel"};
    juce::TextButton onlyValues_{"Only measured values"};
    juce::TextButton sendAudio_{"Send audio"};
};

} // namespace octet
