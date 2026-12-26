// The row above the large knobs: the buttons of the four knob pages, or a text for a sound without them (F7).
// The pages "Track" and "Step" of the side panel each have one, at the same place.
#pragma once
#include "ui/KnobPageText.h"
#include <functional>
#include <memory>

namespace octet {

/// It has the tooltip of the text. Each button has its own.
class KnobPageButtons final : public juce::Component, public juce::SettableTooltipClient {
public:
    KnobPageButtons();

    /// The user clicked a button, or pressed Return on it.
    std::function<void(KnobPage)> onPage;
    /// The buttons go away while one of them has the keyboard focus. The owner moves the focus (U6).
    std::function<void()> onFocusLost;

    void setAccentColour(juce::Colour);
    /// `trackName` is for the accessible names, for example "track 3".
    void showPages(KnobPage shown, const KnobPageViews&, const juce::String& trackName);
    /// The text for an old sound, or for a track without a sound.
    void showNoPages(bool hasSound);

    /// The knob page of the button with the keyboard focus.
    std::optional<KnobPage> focusedPage() const;
    void focusPage(KnobPage);

    void resized() override;

private:
    class PageButton final : public juce::Button {
    public:
        explicit PageButton(KnobPage);
        void setMarks(const KnobPageView&, const juce::String& trackName);
        void setAccentColour(juce::Colour);
        void paintButton(juce::Graphics&, bool isOver, bool isDown) override;
        const KnobPage page;

    private:
        KnobPageView marks_;
        juce::Colour accent_;
    };

    std::array<std::unique_ptr<PageButton>, kKnobPages.size()> buttons_;
    juce::Label title_;
    juce::Label count_;
};

} // namespace octet
