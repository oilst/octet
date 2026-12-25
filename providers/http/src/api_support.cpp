#include "octet/http/api_support.h"
#include <utility>

namespace octet {
namespace {

constexpr std::size_t kMaxErrorBodyBytes = 64'000;
constexpr std::size_t kMaxSecondsDigits = 6;
constexpr std::chrono::seconds kLimitHold{60};
constexpr std::chrono::seconds kPermissionHold{60};
constexpr std::chrono::seconds kAccountHold{600};

} // namespace

const nlohmann::json& member(const nlohmann::json& object, const char* key) {
    static const nlohmann::json none;
    const auto found = object.is_object() ? object.find(key) : object.end();
    return found == object.end() ? none : *found;
}

std::string readText(const nlohmann::json& value) {
    return value.is_string() ? value.get<std::string>() : std::string();
}

std::string cutText(std::string_view text, std::size_t maxCharacters) {
    std::size_t characters = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const bool startsCharacter = (static_cast<unsigned char>(text[i]) & 0xC0u) != 0x80u;
        if (startsCharacter && ++characters > maxCharacters)
            return std::string(text.substr(0, i));
    }
    return std::string(text);
}

std::string withoutKey(std::string text, const std::string& key) {
    if (key.empty())
        return text;
    constexpr std::string_view replacement = "[key]";
    for (std::size_t at = text.find(key); at != std::string::npos; at = text.find(key, at)) {
        text.replace(at, key.size(), replacement);
        at += replacement.size();
    }
    return text;
}

std::optional<std::chrono::seconds> retryTime(const HttpResponse& response) {
    for (const auto& [name, value] : response.headers) {
        const bool isNumber = !value.empty() && value.size() <= kMaxSecondsDigits &&
                              value.find_first_not_of("0123456789") == std::string::npos;
        if (name == "retry-after" && isNumber)
            return std::chrono::seconds(std::stoi(value));
    }
    return std::nullopt;
}

std::string retryAdvice(const HttpResponse& response) {
    const auto time = retryTime(response);
    if (!time)
        return " Try again later.";
    return " Try again in " + std::to_string(time->count()) + (time->count() == 1 ? " second." : " seconds.");
}

HttpReply transmit(HttpTransport& transport, const HttpRequest& request, CancelToken& token,
                   const std::function<void(std::string_view)>& onPiece, std::size_t maxBodyBytes) {
    HttpReply reply;
    std::size_t size = 0;
    // The transport gets its own token. So this function can stop a body that is too large, and the token of
    // the caller does not show that the user cancelled the request.
    CancelToken transportToken;
    const CancelToken::Scope scope(token, [&] { transportToken.cancel(); });
    const auto onData = [&](std::string_view piece) {
        if (reply.isTooLarge)
            return;
        // An exception must not go through the transport.
        try {
            size += piece.size();
            if (size <= maxBodyBytes) {
                reply.bodyStart += piece.substr(0, kMaxErrorBodyBytes - reply.bodyStart.size());
                onPiece(piece);
                return;
            }
        } catch (...) { // there is not sufficient memory
        }
        reply.isTooLarge = true;
        transportToken.cancel();
    };
    reply.response = transport.send(request, onData, transportToken);
    return reply;
}

RequestFailure connectionFailure(std::string text, bool canTryAgain) {
    return {{ConnectionState::error, text}, text, canTryAgain, {}};
}

RequestFailure requestFailure(std::string text, bool canTryAgain) {
    return {{ConnectionState::connected, {}}, std::move(text), canTryAgain, {}};
}

RequestFailure limitFailure(const HttpResponse& response, std::string text) {
    return {{ConnectionState::rateLimited, text}, text, false, retryTime(response).value_or(kLimitHold)};
}

RequestFailure accountFailure(std::string text) {
    return {{ConnectionState::error, text}, text, false, kAccountHold};
}

RequestFailure permissionFailure(std::string text) {
    return {{ConnectionState::error, text}, text, false, kPermissionHold};
}

} // namespace octet
