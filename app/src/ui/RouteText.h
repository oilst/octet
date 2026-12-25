// The texts about each way to a model (requirements U9, M4, Q8).
#pragma once
#include "model/ModelConnection.h"
#include <array>

namespace octet {

struct RouteText {
    ModelConnection::Route route;
    const char* title;
    const char* label;   // a word after the title, or empty
    const char* summary; // on the card
    const char* details;
    const char* privacy; // which data goes to whom, in addition to kPrivacyText, or empty
    const char* mainButton;
};

/// In the order of the interface. The first one is the recommendation (M4).
extern const std::array<RouteText, 4> kRouteTexts;
const RouteText& textOf(ModelConnection::Route);

/// Instead of RouteText::details for the agent tool, if this program starts the tool itself.
extern const char* const kOwnAgentDetails;

/// For all routes (Q8).
extern const char* const kPrivacyText;

} // namespace octet
