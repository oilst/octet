// The names of the notes, and the text of a step for a screen reader (F6, U6).
#pragma once
#include "ui/TrackView.h"
#include <array>

namespace octet {

struct Drum {
    int pitch;
    const char* name;
};
/// The drums that each part without pitches offers.
inline constexpr std::array<Drum, 12> kDrums{{{36, "Kick"},
                                              {38, "Snare"},
                                              {39, "Clap"},
                                              {42, "Closed"},
                                              {46, "Open"},
                                              {49, "Crash"},
                                              {51, "Ride"},
                                              {45, "Tom low"},
                                              {47, "Tom mid"},
                                              {50, "Tom high"},
                                              {54, "Tambourine"},
                                              {70, "Shaker"}}};

/// "D#3" for a pitched part: 60 is C4. If not, the name of the drum, or for example "Drum 56".
juce::String noteText(int pitch, bool pitched);
/// For example "condition 50 percent" or "condition not 1 of 4".
juce::String describeCondition(const StepCondition&);
/// For example "step 5, page 1, 2 notes, D#3 and G3, on, retrig 1/32, selected".
juce::String describeStep(const SequencerView&, int step, bool isSelected);

} // namespace octet
