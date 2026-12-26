#include "ui/AudioText.h"
#include "octet/core/AudioReference.h"
#include "ui/ModelState.h"
#include <algorithm>

namespace octet {
namespace {

using Route = ModelConnection::Route;

juce::String routeName(Route route) {
    switch (route) {
    case Route::claudeApi:
        return "the Claude API";
    case Route::openRouter:
        return "OpenRouter";
    case Route::agent:
        return "Antigravity";
    case Route::none:
        break;
    }
    return "a provider";
}

/// The name of the selected model. Without a server for the agent tool, GrooveLM does not know a name.
juce::String knownName(const ModelConnection::View& view) {
    const auto name = modelName(view);
    return name.isEmpty() ? juce::String("the selected model") : name;
}

/// For example "3:25.0".
juce::String timeText(double seconds) {
    const int tenths = juce::roundToInt(seconds * 10.0);
    return juce::String(tenths / 600) + ":" + juce::String(tenths % 600 / 10).paddedLeft('0', 2) + "." +
           juce::String(tenths % 10);
}

} // namespace

juce::String audioDestination(const ModelConnection::View& view, bool isUploadRefused) {
    if (!hasModel(view))
        return "Connect a model to use this file.";
    const auto onlyValues = "Only measured values go to " + routeName(view.route) + ". ";
    if (isUploadRefused)
        return onlyValues + "You selected this for this file.";
    const auto input = view.audioInput();
    if (!input)
        return onlyValues + "GrooveLM does not know if " + knownName(view) + " accepts audio.";
    if (view.route == Route::claudeApi)
        return onlyValues + "Its models accept no audio.";
    switch (*input) {
    case AudioInput::none:
        break;
    case AudioInput::unknown:
        return "Measured values go to " + routeName(view.route) +
               ". The audio also goes, if the default model accepts audio.";
    case AudioInput::supported:
        return view.route == Route::openRouter
                   ? "The audio and measured values go to OpenRouter and to a company that offers " +
                         knownName(view) + "."
                   : juce::String("The audio and measured values go to Google through Antigravity.");
    }
    return onlyValues + knownName(view) + " accepts no audio.";
}

juce::String uploadQuestionText(const ModelConnection::View& view) {
    const auto destination = view.route == Route::openRouter
                                 ? "OpenRouter and a company that offers " + knownName(view)
                                 : juce::String("Google through Antigravity");
    return "GrooveLM can send the selected part of the file (30 seconds at most) to " + destination +
           ". The model can then hear it. GrooveLM does not send the name of the file. Use only audio that "
           "you "
           "made or that you have the right to use. The terms and the costs of the provider apply. If you "
           "select 'Send audio', GrooveLM does not ask again. A line at the file always shows where the "
           "audio "
           "goes.";
}

juce::String clipText(double start, double duration) {
    return timeText(start) + " to " + timeText(std::min(start + kMaxClipSeconds, duration)) + " of " +
           timeText(duration);
}

} // namespace octet
