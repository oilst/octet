// The prompt field with the style, element and mood lists (requirement U4), the choices for the harmony (F2)
// and for the change of the current sound (F4), and the audio file (F5).
#pragma once
#include "ui/AudioSection.h"
#include "ui/Theme.h"
#include "ui/TrackView.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class PromptSection final : public juce::Component {
public:
    PromptSection();

    /// Shows the prompt of the session, for example after the model replaced the names in it (G2). Text that
    /// the user typed stays until it is in the session, but it does not go to a different session.
    void setPrompt(std::uint64_t sessionNumber, std::uint64_t trackId, const juce::String&);
    void setTrackName(const juce::String&); // for the accessible names
    void setMatchHarmony(bool);
    std::function<void(bool)> onMatchHarmonyChange;
    /// The checkboxes for Adapt. "Keep composition" shows only while Adapt is on, so preferredHeight() can
    /// change.
    void setAdapt(const TrackView&);
    std::function<void(bool)> onAdaptChange;
    std::function<void(bool)> onKeepCompositionChange;
    /// The rows of the audio file. They show only while the track has a file, so preferredHeight() can
    /// change. Call it after setPrompt() and setTrackName().
    void setAudio(const TrackView&);
    std::function<void()> onLoadAudio;
    std::function<void(AudioMode)> onAudioModeChange;
    std::function<void(double seconds)> onAudioStartChange;
    std::function<void()> onRemoveAudio;
    /// The preferred height changed without a new view.
    std::function<void()> onHeightChange;
    std::function<void(const juce::String&)> onPromptChange;
    std::function<void()> onGenerate; // Command and Return
    void focusField() { editor_.grabKeyboardFocus(); }
    /// Calls onPromptChange now if the field has text that the session does not have.
    void sendText();
    /// Calls onAudioStartChange now if a movement of the start waits for it.
    void sendAudioStart() { audio_.sendStart(); }
    /// Ends the drag of the start, and does the same as sendAudioStart().
    void endInteraction() { audio_.endInteraction(); }

    void resized() override;
    /// `isLow`: the window is low, so the field is a little smaller while "Keep composition" shows (F7).
    int preferredHeight(int width, bool isLow = false) const;

private:
    class Field final : public juce::TextEditor {
    public:
        bool keyPressed(const juce::KeyPress&) override;
        void paintOverChildren(juce::Graphics&) override;
        std::function<void()> onGenerate;
    };

    /// With a closed list, an arrow key of JUCE selects a word at once, and the prompt would get a word that the
    /// user did not see. Here it opens the list, as Return does.
    class WordList final : public juce::ComboBox {
    public:
        bool keyPressed(const juce::KeyPress&) override;
    };

    void addCheckbox(juce::ToggleButton&, std::function<void(bool)>& onChange);
    void addPicker(juce::ComboBox&, const juce::String& name, const juce::StringArray& words);
    void appendWord(const juce::String&);
    void connectAudio();
    void hideAudio();
    int audioHeight(int width) const; // with the gap above it. 0: no rows

    WordList style_;
    WordList element_;
    WordList mood_;
    Field editor_;
    juce::ToggleButton matchHarmony_{"Match harmony to existing tracks"};
    juce::ToggleButton adapt_{"Adapt current sound"};
    juce::ToggleButton keepComposition_{"Keep composition"};
    juce::TextButton addAudio_;
    AudioSection audio_;
    juce::String trackName_;
    std::uint64_t audioSession_ = 0; // of the last view of the audio file
    std::uint64_t audioTrack_ = 0;
    /// After a click on Remove, the rows keep their place for this time. If not, the second click of a
    /// double-click goes to the control that moves below the mouse, for example Generate.
    juce::TimedCallback keepPlace_{[this] {
        keepPlace_.stopTimer();
        if (onHeightChange)
            onHeightChange();
    }};
    int placeHeight_ = 0; // of the rows during this time
    std::uint64_t sessionNumber_ = 0; // a different session can use the same ids
    std::uint64_t trackId_ = 0;
    juce::String sessionPrompt_;
    juce::String knownText_; // the text of the field when it was the same as in the session
};

} // namespace octet
