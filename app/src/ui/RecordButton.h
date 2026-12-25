// The record button of the header (requirements A4, U6). A shape and a text show the state, and not only the
// colour. A narrow button has only the shape, and the number of the bar.
#pragma once
#include "plugin/StandaloneShell.h"

namespace octet {

class RecordButton final : public juce::Button {
public:
    static constexpr int kWidth = 84;
    static constexpr int kNarrowWidth = 44;

    RecordButton();
    void setView(const RecordingView&);
    void paintButton(juce::Graphics&, bool isOver, bool isDown) override;

private:
    void showState();

    RecordingView view_;
};

} // namespace octet
