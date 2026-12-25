// The small window that asks for the name of a new preset (F3). It covers the editor, as the model screen,
// because a system window of a plugin can go behind the window of the host.
#pragma once
#include "plugin/PresetStore.h"
#include "ui/TextBlock.h"
#include <functional>

namespace octet {

class PresetNameWindow final : public juce::Component {
public:
    explicit PresetNameWindow(const PresetStore&);

    /// `proposal` is a name that is free. `description` tells what the preset contains.
    void open(Preset, const juce::String& proposal, const juce::String& description);
    /// Without a save.
    void close();
    std::function<void()> onClose;
    /// Is the Return key down now? For the tests, because only a real key event changes it.
    std::function<bool()> isReturnDown;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    juce::String name() const; // that the file gets, or empty
    void nameChanged();
    /// Writes the file. If the name exists, the first call only asks, and the second one replaces the file.
    void save();
    /// Also restarts the time in which a press does not count.
    bool isPressTooEarly();
    void showButton();
    void showMessage(const juce::String&, juce::Colour = theme::text);

    const PresetStore& store_;
    Preset preset_;
    juce::String nameToReplace_; // the user knows that this file exists. Empty if there is none
    juce::uint32 lastPress_ = 0;    // since the message about nameToReplace_, in milliseconds
    bool isReturnHeld_ = false;     // since the press that showed this message
    juce::Component::SafePointer<juce::Component> focusBefore_;

    juce::Rectangle<int> panelArea_;
    TextBlock title_{theme::typeHeading};
    TextBlock description_{theme::typeBody};
    juce::Label nameLabel_;
    juce::TextEditor field_;
    TextBlock message_{theme::typeSmall};
    juce::TextButton cancel_{"Cancel"};
    juce::TextButton save_;
};

} // namespace octet
