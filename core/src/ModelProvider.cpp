#include "octet/core/ModelProvider.h"

namespace octet {

std::string_view name(ConnectionState state) {
    switch (state) {
    case ConnectionState::notConnected:
        return "not connected";
    case ConnectionState::notSignedIn:
        return "not signed in";
    case ConnectionState::connected:
        return "connected";
    case ConnectionState::rateLimited:
        return "rate limited";
    case ConnectionState::error:
        return "error";
    }
    return "error";
}

} // namespace octet
