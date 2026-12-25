#include "api_error.h"
#include <array>
#include <optional>

namespace octet {
namespace {

constexpr std::size_t kMaxReasonLength = 200;

struct KnownError {
    int status;
    std::string_view type;
    ErrorKind kind;
};
constexpr std::array<KnownError, 10> kKnownErrors{{
    {400, "invalid_request_error", ErrorKind::invalidRequest},
    {401, "authentication_error", ErrorKind::authentication},
    {402, "billing_error", ErrorKind::billing},
    {403, "permission_error", ErrorKind::permission},
    {404, "not_found_error", ErrorKind::notFound},
    {413, "request_too_large", ErrorKind::tooLarge},
    {429, "rate_limit_error", ErrorKind::rateLimit},
    {500, "api_error", ErrorKind::internal},
    {504, "timeout_error", ErrorKind::timeout},
    {529, "overloaded_error", ErrorKind::overloaded},
}};

std::optional<ErrorKind> kindOfType(const std::string& type) {
    for (const KnownError& known : kKnownErrors)
        if (known.type == type)
            return known.kind;
    return std::nullopt;
}

} // namespace

ApiError readApiError(const nlohmann::json& value) {
    const nlohmann::json& error = member(value, "error");
    return {readText(member(error, "type")), readText(member(error, "message"))};
}

ErrorKind errorKind(int status, const std::string& type) {
    if (const auto kind = kindOfType(type))
        return *kind;
    for (const KnownError& known : kKnownErrors)
        if (known.status == status)
            return known.kind;
    return ErrorKind::unknown;
}

bool isOnlyAboutRequest(const ApiError& error) {
    // Only the type counts here: a proxy can also send the status 400 or 404.
    const auto kind = kindOfType(error.type);
    return kind == ErrorKind::invalidRequest || kind == ErrorKind::notFound || kind == ErrorKind::tooLarge;
}

std::string describeError(const HttpResponse& response, const ApiError& error, const std::string& model) {
    switch (errorKind(response.status, error.type)) {
    case ErrorKind::invalidRequest:
        return "The Claude API did not accept the request." +
               (error.message.empty() ? "" : " Reason: " + cutText(error.message, kMaxReasonLength));
    case ErrorKind::authentication:
        return "The key for the Claude API is not correct. Enter a correct key in the model settings.";
    case ErrorKind::billing:
        return "The Claude API has a problem with the payment of your account. Open the billing page of the "
               "Claude Console.";
    case ErrorKind::permission:
        return "Your key does not have the permission for this request. Open the settings of the key in the "
               "Claude Console.";
    case ErrorKind::notFound:
        if (model.empty())
            break;
        return "The model " + model +
               " is not available for this key. Select a different model in the model settings.";
    case ErrorKind::tooLarge:
        return "The request is too large for the Claude API. Use a shorter prompt.";
    case ErrorKind::rateLimit:
        return "Your account is at a limit of the Claude API." + retryAdvice(response) +
               " The Claude Console shows your limits.";
    case ErrorKind::internal:
        return "The Claude API has an internal error. Try again later.";
    case ErrorKind::timeout:
        return "The Claude API used too much time for the answer. Try again.";
    case ErrorKind::overloaded:
        return "The Claude API is overloaded. Try again later.";
    case ErrorKind::unknown:
        break;
    }
    if (response.status == 200) // an error event of a type that is not known
        return "The Claude API stopped with an unknown error. Try again later.";
    return "The Claude API gave the unexpected status " + std::to_string(response.status) +
           ". Try again later.";
}

} // namespace octet
