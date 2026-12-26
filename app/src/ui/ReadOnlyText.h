// A text of many lines that the user can read, select and copy with the mouse and the keys, but not change.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class ReadOnlyText final : public juce::TextEditor {
public:
    ReadOnlyText();

    bool keyPressed(const juce::KeyPress&) override;
};

} // namespace octet
