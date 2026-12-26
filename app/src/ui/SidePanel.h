// Everything about the selected track (requirement U4), or about the selected step (F6). It scrolls if the
// window is low.
#pragma once
#include "ui/Fader.h"
#include "ui/KnobControl.h"
#include "ui/KnobPageButtons.h"
#include "ui/LevelMeter.h"
#include "ui/PromptSection.h"
#include "ui/StepPage.h"
#include "ui/TextBlock.h"
#include "ui/TrackActions.h"
#include "ui/VersionList.h"

namespace octet {

class SidePanel final : public juce::Component {
public:
    explicit SidePanel(TrackActions&);

    void setView(const SessionView&);
    /// The knob page of this track changed (F7).
    void showKnobPage(std::uint64_t trackId);
    void addPeak(float peak);

    void paint(juce::Graphics&) override;
    void resized() override;
    void focusOfChildComponentChanged(FocusChangeType) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    /// A coloured box with the reason of a failure, or with information (G7).
    class Banner final : public TextBlock {
    public:
        void setMessage(const juce::String&, bool isError);

    private:
        juce::String lead_;
    };

    /// The scrolling content: the page "Track" or, while a step is selected, the page "Step". The message and
    /// the places of the large knobs are the same on both.
    class Content final : public juce::Component, public juce::TooltipClient {
    public:
        explicit Content(TrackActions&);
        ~Content() override;
        void setView(const SessionView&);
        void showKnobPage(std::uint64_t trackId);
        /// Shows a knob page if a large knob or the button of a knob page has the keyboard focus. False: the
        /// key is not for the knob pages.
        bool useKnobPageKey(KnobPage);
        /// Sets the bounds of all parts. On the page "Track", the code view takes the height that remains.
        void layout(int width, int availableHeight);
        void addPeak(float peak);
        void paint(juce::Graphics&) override;
        juce::String getTooltip() override; // only at the title (F14)
        std::function<void()> onHeightChange; // without a new view

    private:
        void addSection(juce::Label&, const juce::String& text);
        void showPage(bool showsStep);
        void cancelInteraction();
        void connectPrompt();
        void connectButtons();
        void showGenerate();
        void generate();
        void connectKnob(int index);
        void showKnobs();
        void showKnobPages();
        KnobControl& knobOf(bool isStep, std::size_t index) {
            return isStep ? stepPage_.knob(index) : *knobs_[index];
        }
        KnobPageButtons& knobPagesOf(bool isStep) { return isStep ? stepPage_.knobPages() : knobPages_; }
        void connectMixFader(Fader&, SessionController::Param);

        TrackActions& actions_;
        TrackView view_;
        bool hasTrack_ = false;

        juce::Component trackPage_; // all parts that the page "Step" replaces
        StepPage stepPage_;
        juce::Rectangle<int> numberArea_;
        juce::Rectangle<int> titleArea_;
        juce::Rectangle<int> stateArea_;
        Banner banner_;
        PromptSection prompt_;
        juce::TextButton generate_;
        juce::TextButton cancel_{"Cancel"};
        juce::TextButton paste_{"Paste track"};
        juce::TextButton copy_{"Copy track"};
        juce::TextButton presets_{"Presets"}; // F3
        KnobPageButtons knobPages_; // F7
        std::array<std::unique_ptr<KnobControl>, kKnobsPerPage> knobs_;
        int firstKnob_ = 0; // of the part, on the knob page that shows
        juce::Label volumeLabel_;
        Fader volume_{Fader::Style::horizontal};
        juce::Label panLabel_;
        Fader pan_{Fader::Style::centred};
        juce::Label codeLabel_;
        juce::TextButton copyCode_{"Copy code"};
        juce::TextEditor code_;
        LevelMeter meter_{LevelMeter::Direction::vertical};
        juce::Label levelLabel_;
        juce::Label versionsLabel_;
        VersionList versions_;
    };

    juce::Viewport viewport_;
    Content content_;
};

} // namespace octet
