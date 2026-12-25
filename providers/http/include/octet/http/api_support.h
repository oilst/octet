// Small functions that the API providers share. Not for the app.
#pragma once
#include "octet/core/ModelProvider.h"
#include "octet/http/HttpTransport.h"
#include <chrono>
#include <cstddef>
#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace octet {

/// The member of an object, or null if the value has no such member.
const nlohmann::json& member(const nlohmann::json& object, const char* key);
/// Empty if the value is not a text.
std::string readText(const nlohmann::json& value);

/// Cuts between characters (Unicode code points), never inside one.
std::string cutText(std::string_view text, std::size_t maxCharacters);
/// Removes the key, because a text of a server or of the system can contain it.
std::string withoutKey(std::string text, const std::string& key);
/// The time of the header retry-after. Empty if there is no header, or if it has a date.
std::optional<std::chrono::seconds> retryTime(const HttpResponse&);
/// " Try again in 20 seconds.", or " Try again later." if there is no time.
std::string retryAdvice(const HttpResponse&);

struct HttpReply {
    HttpResponse response;
    std::string bodyStart; // sufficient for the JSON text of an error
    bool isTooLarge = false;
};
constexpr std::size_t kMaxBodyBytes = 4'000'000;
/// `onPiece` gets the body while it arrives. A body that is too large stops.
HttpReply transmit(HttpTransport&, const HttpRequest&, CancelToken&,
                   const std::function<void(std::string_view)>& onPiece,
                   std::size_t maxBodyBytes = kMaxBodyBytes);

/// The state and the text for a request without a usable answer.
struct RequestFailure {
    ConnectionStatus status;
    std::string error;
    bool canTryAgain = false; // the same request can work a moment later
    /// See ApiProvider::Result.
    std::chrono::seconds hold{0};
};
RequestFailure connectionFailure(std::string text, bool canTryAgain = false);
/// The connection is good, but the request has no answer.
RequestFailure requestFailure(std::string text, bool canTryAgain = false);
/// The state is `rateLimited`. It holds for the time that the service tells, or else for one minute.
RequestFailure limitFailure(const HttpResponse&, std::string text);
/// A problem with the account, for example its payment. Only the user can correct it, so it holds longer.
RequestFailure accountFailure(std::string text);
/// The account does not permit the request. It holds for one minute, because the reason can be only this
/// model.
RequestFailure permissionFailure(std::string text);

} // namespace octet
