// The errors of OpenRouter and their texts for the user.
#pragma once
#include "octet/http/api_support.h"
#include <string>

// The provider for the Claude API has functions with the same names.
namespace octet::openrouter {

/// The object {"error":{"code":...,"message":...,"metadata":{...}}}, from the body of a response or from the
/// stream.
struct ApiError {
    int code = 0;        // the HTTP status that belongs to the error, or 0 if there is none
    std::string type;    // empty if OpenRouter did not tell it
    std::string limit;   // which limit of the account stopped the request, or empty
    std::string message; // for developers. The program never makes a decision with it.
    bool isModeration = false;
};
ApiError readApiError(const nlohmann::json&);

/// `model` is empty if the request was not for a model. An answer that has only a status can come from a
/// proxy, so it does not show that the connection is good. With `hasClip`, a request that OpenRouter did not
/// accept gives kClipRefused, because GrooveLM knows that the same request without audio is correct (F5).
RequestFailure describeError(const HttpResponse&, const ApiError&, const std::string& model,
                             bool hasClip = false);

/// The spending limit of the key or of the account.
std::string describeSpentBudget();
std::string describeRefusal();
std::string describeCutAnswer();

} // namespace octet::openrouter
