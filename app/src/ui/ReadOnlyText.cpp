#include "ui/ReadOnlyText.h"
#include "ui/Theme.h"
#include <algorithm>

namespace octet {

ReadOnlyText::ReadOnlyText() {
    setMultiLine(true, true);
    setReadOnly(true);
    setTabKeyUsedAsCharacter(false);
    setFont(theme::mono(theme::typeSmall));
    setColour(textColourId, theme::code);
    setScrollBarThickness(theme::scrollBarWidth);
}

/// JUCE gives a text that the user cannot change only the keys for Copy and Select all. The keys that change
/// a text stay for the parent components and for the host.
bool ReadOnlyText::keyPressed(const juce::KeyPress& key) {
    using Key = juce::KeyPress;
    const auto moves = {Key::leftKey, Key::rightKey, Key::upKey,     Key::downKey,
                        Key::homeKey, Key::endKey,   Key::pageUpKey, Key::pageDownKey};
    if (std::any_of(moves.begin(), moves.end(), [&](int code) { return key.isKeyCode(code); }))
        return juce::TextEditorKeyMapper<juce::TextEditor>::invokeKeyFunction(*this, key);
    return TextEditor::keyPressed(key);
}

} // namespace octet
