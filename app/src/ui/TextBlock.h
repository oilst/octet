// Text with as many lines as it needs, for example in a coloured box. It tells its height, so that the owner
// does not cut it.
#pragma once
#include "ui/Theme.h"
#include <functional>

namespace octet {

class TextBlock : public juce::Component {
public:
    enum class Box { none, info, error };

    explicit TextBlock(float fontSize = theme::typeSmall, Box = Box::none);

    /// `lead` is a strong text before the text.
    void setText(const juce::String& text, const juce::String& lead = {});
    const juce::String& text() const noexcept { return text_; }
    void setColour(juce::Colour);
    void setBox(Box);
    /// 0 without a text.
    int heightFor(int width) const;
    /// A screen reader reads the text now, for example because it is a result of the last action.
    void announce();
    /// Tells the text to the screen reader. The tests replace it, because it needs a running screen reader.
    std::function<void(const juce::String&)> onAnnounce;

    void paint(juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::Point<int> margin() const;
    juce::TextLayout makeLayout(float width) const;

    const float fontSize_;
    juce::String text_;
    juce::String lead_;
    juce::Colour colour_ = theme::text;
    Box box_;
};

} // namespace octet
