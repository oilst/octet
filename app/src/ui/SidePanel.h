// Everything about the selected track (requirement U4). It scrolls if the window is low.
#pragma once
#include "ui/Fader.h"
#include "ui/KnobControl.h"
#include "ui/LevelMeter.h"
#include "ui/PromptSection.h"
#include "ui/TrackActions.h"
#include "ui/VersionList.h"

namespace octet {

class SidePanel final : public juce::Component {
public:
    explicit SidePanel(TrackActions&);

    void setView(const SessionView&);
    void addPeak(float peak);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    /// A coloured box with the reason of a failure, or with information (G7).
    class Banner final : public juce::Component {
    public:
        void setMessage(const juce::String&, bool isError);
        int heightFor(int width) const;
        void paint(juce::Graphics&) override;

    private:
        juce::TextLayout makeLayout(float width) const;
        juce::String message_;
        bool isError_ = false;
    };

    /// The scrolling content.
    class Content final : public juce::Component {
    public:
        explicit Content(TrackActions&);
        void setView(const TrackView*, const std::vector<VersionView>&, const juce::String& code);
        /// Sets the bounds of all parts. The code view takes the height that remains.
        void layout(int width, int availableHeight);
        void addPeak(float peak);
        void paint(juce::Graphics&) override;

    private:
        void addSection(juce::Label&, const juce::String& text);
        void connectButtons();
        void connectKnob(int index);
        void connectMixFader(Fader&, SessionController::Param);

        TrackActions& actions_;
        TrackView view_;
        bool hasTrack_ = false;

        juce::Rectangle<int> numberArea_;
        juce::Rectangle<int> titleArea_;
        juce::Rectangle<int> stateArea_;
        Banner banner_;
        PromptSection prompt_;
        juce::TextButton generate_{"Connect a model to generate"};
        juce::TextButton cancel_{"Cancel"};
        juce::TextButton paste_{"Paste track"};
        juce::TextButton copy_{"Copy track"};
        juce::TextButton examples_{"Examples"};
        juce::Label soundLabel_;
        std::array<std::unique_ptr<KnobControl>, kKnobCount> knobs_;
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

    TrackActions& actions_;
    juce::Viewport viewport_;
    Content content_;
};

} // namespace octet
