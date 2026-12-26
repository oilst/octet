// The three rows of the audio file in the prompt (F5): the name with the mode and Remove, the strip for the
// start, and the text with the state, the error or the destination.
#pragma once
#include "ui/AudioStrip.h"
#include "ui/TextBlock.h"
#include "ui/TrackView.h"
#include <functional>

namespace octet {

class AudioSection final : public juce::Component {
public:
    AudioSection();

    /// `isSameTrack` is false if the last view was of a different track.
    void setView(const AudioView&, const juce::String& trackName, bool isSameTrack);
    std::function<void(AudioMode)> onModeChange;
    std::function<void(double seconds)> onStartChange;
    std::function<void()> onRemove;
    /// Calls onStartChange now if a movement of the start waits for it.
    void sendStart() { strip_.sendStart(); }
    /// Ends a drag, and does the same as sendStart().
    void endInteraction() { strip_.endInteraction(); }

    void resized() override;
    void visibilityChanged() override;
    /// The height stays the same during a measurement, so that the controls below do not move.
    int heightFor(int width) const;

private:
    /// One half of the switch. The Tab key stops only at the selected half, and Return selects the other one.
    class ModeButton final : public juce::TextButton {
    public:
        using juce::TextButton::TextButton;
        bool keyPressed(const juce::KeyPress&) override;
        std::function<void()> onReturn;
    };

    void connectMode(ModeButton&, AudioMode own, AudioMode other);
    void changeMode(AudioMode);
    void showMode(AudioMode);
    void showText(const AudioView&);
    int textHeightFor(int width) const;
    void announceNews(const AudioView&, bool isSameTrack);

    juce::Label name_;
    ModeButton match_{"Match"};
    ModeButton imitate_{"Imitate"};
    juce::TextButton remove_{"Remove"};
    AudioStrip strip_;
    TextBlock state_; // or the error
    TextBlock destination_;
    juce::String lastNews_; // that a screen reader told
    bool isLastNewsProblem_ = false;
    bool isMeasuring_ = false;
    int heldHeight_ = 0; // of the texts before the measurement
    int heldWidth_ = 0;  // for which this height is correct
};

} // namespace octet
