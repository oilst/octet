// The texts about the connection to the model, for the header and the model screen (requirement M8).
#pragma once
#include "model/ModelConnection.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace octet {

struct ModelState {
    juce::String text; // for example "rate limited"
    juce::Colour colour;
};
/// `waiting` is the number of tracks that wait for an answer of the model.
ModelState modelState(const ModelConnection::View&, int waiting);

/// The provider, the model and what is wrong.
juce::String modelDetails(const ModelConnection::View&, int waiting);

/// False if the user must first select a provider on the model screen.
bool hasModel(const ModelConnection::View&);
bool isActive(const ModelConnection::View&, ModelConnection::Route);

/// The model of the next generation with its name, or empty if the provider does not offer it now.
std::optional<ModelChoice> offeredModel(const ModelConnection::View&);
/// Its name, or its id if the provider does not offer it now.
juce::String modelName(const ModelConnection::View&);

/// Marks a model without a measurement (M6).
inline constexpr const char* kNotTestedText = "Not tested with GrooveLM";

} // namespace octet
