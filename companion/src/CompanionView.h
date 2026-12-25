// The content of the companion window. It has no thread and no timer: its owner gives it each new state.
#pragma once
#include "CompanionText.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

/// Text with more than one line. A screen reader reads it as one text.
class TextBlock final : public juce::Component {
public:
    TextBlock(juce::Font, juce::Colour);
    void setText(const juce::String&);
    int heightFor(int width) const;
    void paint(juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::TextLayout layout(int width) const;
    juce::AttributedString text_;
    juce::Font font_;
    juce::Colour colour_;
};

/// A label, a mark and a value.
class StatusRow final : public juce::Component {
public:
    void setLine(const StatusLine&);
    void paint(juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    StatusLine line_;
};

class CompanionView final : public juce::Component {
public:
    static constexpr int kWidth = 460;

    CompanionView();
    void setState(const CompanionState&);
    /// The height that shows all texts. It changes with the state.
    int preferredHeight() const;

    std::function<void()> onCheck;
    std::function<void()> onQuit;
    std::function<void()> onHeightChanged;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    /// Places all components and returns the height.
    int place(bool apply);

    CompanionText shown_;
    TextBlock title_;
    TextBlock introduction_;
    std::array<StatusRow, 4> rows_;
    TextBlock noticeTitle_;
    TextBlock notice_;
    TextBlock privacyTitle_;
    TextBlock privacy_;
    TextBlock closeNote_;
    juce::TextButton checkButton_{"Check again"};
    juce::TextButton quitButton_{"Quit"};
    juce::Rectangle<int> markArea_;
    juce::Rectangle<int> statusArea_;
    juce::Rectangle<int> noticeArea_;
};

} // namespace octet
