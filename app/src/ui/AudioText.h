// The texts about the audio file in the prompt of a track (F5): where it goes, and which part of it
// GrooveLM uses.
#pragma once
#include "model/ModelConnection.h"

namespace octet {

/// Tells what goes to whom at the next generation. `isUploadRefused`: the user selected "Only measured
/// values" for this file.
juce::String audioDestination(const ModelConnection::View&, bool isUploadRefused);

/// The text of the question before the first upload. The model of the view can accept audio.
juce::String uploadQuestionText(const ModelConnection::View&);

/// For example "0:12.5 to 0:42.5 of 3:25.0". Both numbers are seconds, and `duration` is of the file.
juce::String clipText(double start, double duration);

} // namespace octet
