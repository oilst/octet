// The window of GrooveLM: header, pads, step sequencer and side panel (requirements U1 to U8, F6).
#pragma once
#include "plugin/PluginProcessor.h"
#include "ui/HeaderBar.h"
#include "ui/ModelSetup.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/PadGrid.h"
#include "ui/PresetNameWindow.h"
#include "ui/SidePanel.h"
#include "ui/StepSequencer.h"
#include "ui/TextBlock.h"
#include "ui/UploadQuestion.h"

namespace octet {

class PluginEditor final : public juce::AudioProcessorEditor,
                           public juce::DragAndDropContainer,
                           private juce::Timer {
public:
    explicit PluginEditor(PluginProcessor&);
    ~PluginEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

    /// For the tests and the pictures.
    TrackActions& actions() noexcept { return actions_; }

private:
    /// A message for the whole session, with a Close button.
    class NoticeBar final : public juce::Component {
    public:
        NoticeBar();
        void setText(const juce::String& text) { text_.setText(text); }
        const juce::String& text() const noexcept { return text_.text(); }
        /// A narrow window needs more lines for the same text.
        int heightFor(int width) const;
        void paint(juce::Graphics&) override;
        void resized() override;
        std::function<void()> onClose;

    private:
        TextBlock text_;
        juce::TextButton close_{"Close"};
    };

    void timerCallback() override;
    void refreshView();
    void refreshModel();
    void openModelSetup(bool takesFocus);
    void openPresetName(Preset, const juce::String& proposal, const juce::String& description);
    /// The model screen, the window for a preset or the question about the upload, if one covers the content.
    juce::Component* cover();
    void setContentAccessible(bool);
    void showKnobPage(std::uint64_t trackId);
    void showNotice();
    static bool hasTextFieldFocus();
    bool useHistory(const juce::KeyPress&);
    bool useStepCopy(const juce::KeyPress&);

    PluginProcessor& processor_;
    const ModelConnection::Watcher watcher_; // while the editor is open, the state of the model is new (M8)
    OctetLookAndFeel lookAndFeel_;           // before all components that use it
    TrackActions actions_;
    HeaderBar header_;
    NoticeBar notice_;
    PadGrid pads_;
    StepSequencer sequencer_;
    SidePanel side_;
    ModelSetup setup_;
    PresetNameWindow presetName_;
    UploadQuestion uploadQuestion_; // F5
    juce::TooltipWindow tooltips_{this};

    std::uint64_t seenRevision_ = ~std::uint64_t{0};
    bool seenBusy_ = false;
    ModelConnection::View model_;
    bool modelChanged_ = false; // since the last view of the session
    int waitingForModel_ = 0;
    bool selectionChanged_ = true;
    bool stepChanged_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace octet
