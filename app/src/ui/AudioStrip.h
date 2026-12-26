// The waveform of the audio file in the prompt, with the selected clip in a frame (F5). It is a slider for
// the start of the clip.
#pragma once
#include "ui/TrackView.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace octet {

class AudioStrip final : public juce::Component, public juce::TooltipClient {
public:
    AudioStrip();

    /// Shows the file and the start of the clip. While the user moves the start, the strip leads. A different
    /// file ends the movement.
    void setAudio(const AudioView&);
    /// Called 300 ms after the last movement, because each new start needs a new measurement.
    std::function<void(double seconds)> onStart;
    /// Calls onStart now if a movement waits for it.
    void sendStart();
    /// Ends the drag. The rest of its movement does nothing. A start that waits for onStart still goes out.
    void endInteraction();

    double start() const noexcept { return start_; }
    juce::String valueText() const;
    juce::String getTooltip() override;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class AccessibleStart;

    double latestStart() const;
    void moveTo(double seconds); // by the user
    void moveToMouse(const juce::MouseEvent&);
    void showStart(double seconds);
    void showStartOfView();
    float peakOf(int column, int numColumns) const;

    juce::String name_;
    double duration_ = 0.0; // of the file. 0: not known yet, or GrooveLM cannot read the file
    std::vector<float> overview_;
    float loudest_ = 1.0f;
    double start_ = 0.0;
    double startOfView_ = 0.0;
    bool isDragged_ = false;
    juce::TimedCallback wait_{[this] { sendStart(); }};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioStrip)
};

} // namespace octet
