#include "ui/ModelState.h"
#include "ui/Theme.h"
#include <algorithm>

namespace octet {
namespace {

juce::String toText(const std::string& text) {
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

} // namespace

ModelState modelState(const ModelConnection::View& view, int waiting) {
    if (waiting > 0)
        return {"working", theme::busy};
    if (!hasModel(view))
        return {"not connected", theme::warning};
    switch (view.status.state) {
    case ConnectionState::notConnected:
        break;
    case ConnectionState::notSignedIn:
        return {"sign-in needed", theme::warning};
    case ConnectionState::connected:
        return {"connected", theme::good};
    case ConnectionState::rateLimited:
        return {"rate limited", theme::warning};
    case ConnectionState::error:
        return {"error", theme::bad};
    }
    return {"not connected", theme::warning};
}

juce::String modelDetails(const ModelConnection::View& view, int waiting) {
    if (!hasModel(view))
        return "No model is connected. Examples and saved sessions play without it.";
    juce::StringArray texts;
    const auto model = modelName(view);
    texts.add(view.providerName + (model.isEmpty() ? juce::String() : ", " + model) + ".");
    if (const auto offered = offeredModel(view); offered && !offered->isTested)
        texts.add(juce::String(kNotTestedText) + ".");
    if (waiting > 0)
        texts.add(waiting == 1 ? juce::String("1 track waits for the model.")
                               : juce::String(waiting) + " tracks wait for the model.");
    if (!view.status.message.empty())
        texts.add(toText(view.status.message));
    return texts.joinIntoString(" ");
}

bool hasModel(const ModelConnection::View& view) {
    return view.isSetUp && view.route != ModelConnection::Route::none;
}

bool isActive(const ModelConnection::View& view, ModelConnection::Route route) {
    return view.isSetUp && view.route == route;
}

std::optional<ModelChoice> offeredModel(const ModelConnection::View& view) {
    const auto found = std::find_if(view.models.begin(), view.models.end(),
                                    [&](const auto& choice) { return choice.id == view.model; });
    return found != view.models.end() ? std::optional(*found) : std::nullopt;
}

juce::String modelName(const ModelConnection::View& view) {
    const auto offered = offeredModel(view);
    return toText(offered ? offered->name : view.model);
}

} // namespace octet
