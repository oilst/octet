#include "ui/RouteText.h"
#include <algorithm>

namespace octet {

using Route = ModelConnection::Route;

const std::array<RouteText, 4> kRouteTexts{
    {{Route::claudeApi, "Claude API", "recommended", "Uses the API of Anthropic with your own key.",
      "The key goes to the keychain of macOS. It never goes into a session or a project.", "",
      "Use the Claude API"},
     {Route::openRouter, "OpenRouter", "", "Uses the models of many companies with one key.",
      "The key goes to the keychain of macOS. It never goes into a session or a project.",
      // This is the setting data_collection "deny". It does not mean that nobody stores the text.
      "OpenRouter sends the text to a company that offers the model. Octet permits only companies that, as "
      "far as OpenRouter knows, do not store the text to train models. A company can still keep the text "
      "for some time, for example to find abuse.",
      "Use OpenRouter"},
     {Route::agent, "Antigravity", "experimental",
      "Uses the agent tool on this computer with your account. You need no key.",
      "Octet uses the installed agent tool with your account. You need no key. A plugin cannot start the "
      "tool. Open the Octet app or the Octet Companion app by hand, and keep it open.",
      "", "Use Antigravity"},
     {Route::none, "Work without a model", "", "The examples and saved sessions still play.",
      "The examples and saved sessions still play, and you can paste tracks. Octet sends nothing to a "
      "provider. You can connect a model at any time: click the state of the model in the header.",
      "", "Work without a model"}}};

const RouteText& textOf(Route route) {
    return *std::find_if(kRouteTexts.begin(), kRouteTexts.end(),
                         [&](const RouteText& text) { return text.route == route; });
}

const char* const kOwnAgentDetails =
    "Octet starts the installed agent tool with your account. You need no key. While this app is open, Octet "
    "in a DAW can also use the tool.";

const char* const kPrivacyText =
    "Octet sends your prompts, the code, the knobs and the notes of the tracks, and facts about the session "
    "(tempo, scale, other tracks) to the provider that you select. Octet never sends audio. The terms and "
    "the costs of the provider apply. With the Claude API and with OpenRouter, a small Claude model (Haiku "
    "5.5) reads each new prompt first and replaces the names of artists and songs, also if you select a "
    "different model.";

} // namespace octet
