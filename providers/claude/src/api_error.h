// The errors of the Claude API and their texts for the user.
#pragma once
#include "octet/http/api_support.h"
#include <string>

namespace octet {

/// The object {"type":"error","error":{...}}, from the body of a response or from an event.
struct ApiError {
    std::string type;    // empty if the API did not tell it
    std::string message; // for developers. The program never makes a decision with it.
};
ApiError readApiError(const nlohmann::json&);

enum class ErrorKind {
    invalidRequest,
    authentication,
    billing,
    permission,
    notFound,
    tooLarge,
    rateLimit,
    internal,
    timeout,
    overloaded,
    unknown
};
/// Uses the type, or the status if the type is not known.
ErrorKind errorKind(int status, const std::string& type);
/// True if the API knows the key and only this one request is wrong.
bool isOnlyAboutRequest(const ApiError&);

/// Full sentences for the user. `model` is empty if the request was not for a model.
std::string describeError(const HttpResponse&, const ApiError&, const std::string& model);

} // namespace octet
