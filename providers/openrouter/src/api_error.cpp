#include "api_error.h"
#include <algorithm>
#include <array>
#include <optional>

namespace octet::openrouter {
namespace {

using Json = nlohmann::json;

constexpr std::size_t kMaxReasonLength = 200;

enum class ErrorKind {
    invalidRequest,
    authentication,
    credits,
    creditsInUse,
    budget,
    permission,
    refusal,
    noCompany,
    timeout,
    tooLarge,
    cutAnswer,
    rateLimit,
    internal,
    badGateway,
    unavailable,
    unknown
};

struct KnownError {
    int status; // 0: the status is not sufficient to find this error
    std::string_view type;
    ErrorKind kind;
};
constexpr std::array<KnownError, 21> kKnownErrors{{
    {400, "invalid_request", ErrorKind::invalidRequest},
    {0, "invalid_prompt", ErrorKind::invalidRequest},
    {0, "context_length_exceeded", ErrorKind::tooLarge},
    {0, "string_too_long", ErrorKind::tooLarge},
    {0, "max_tokens_exceeded", ErrorKind::cutAnswer},
    {0, "token_limit_exceeded", ErrorKind::credits},
    {401, "authentication", ErrorKind::authentication},
    {402, "payment_required", ErrorKind::credits},
    {403, "permission_denied", ErrorKind::permission},
    {0, "content_policy_violation", ErrorKind::refusal},
    {0, "refusal", ErrorKind::refusal},
    {404, "not_found", ErrorKind::noCompany},
    {408, "timeout", ErrorKind::timeout},
    {504, "timeout", ErrorKind::timeout},
    {413, "payload_too_large", ErrorKind::tooLarge},
    {422, "unprocessable", ErrorKind::invalidRequest},
    {429, "rate_limit_exceeded", ErrorKind::rateLimit},
    {500, "server", ErrorKind::internal},
    {0, "unmapped", ErrorKind::internal},
    {502, "provider_unavailable", ErrorKind::badGateway},
    {503, "provider_overloaded", ErrorKind::unavailable},
}};

std::optional<ErrorKind> kindOfLimit(const std::string& limit) {
    if (limit == "openrouter_in_flight_budget")
        return ErrorKind::creditsInUse;
    if (limit == "openrouter_key_limit" || limit == "openrouter_guardrail_budget" ||
        limit == "openrouter_workspace_budget")
        return ErrorKind::budget;
    return std::nullopt;
}

std::optional<ErrorKind> kindOfStatus(int status) {
    for (const KnownError& known : kKnownErrors)
        if (known.status == status && status != 0)
            return known.kind;
    return std::nullopt;
}

ErrorKind errorKind(int status, const ApiError& error) {
    if (const auto kind = kindOfLimit(error.limit))
        return *kind;
    if (error.isModeration)
        return ErrorKind::refusal;
    for (const KnownError& known : kKnownErrors)
        if (known.type == error.type)
            return known.kind;
    if (const auto kind = kindOfStatus(error.code))
        return *kind;
    return kindOfStatus(status).value_or(ErrorKind::unknown);
}

std::string textOf(ErrorKind kind, const HttpResponse& response, const ApiError& error,
                   const std::string& model) {
    switch (kind) {
    case ErrorKind::invalidRequest:
        return "OpenRouter did not accept the request." +
               (error.message.empty() ? "" : " Reason: " + cutText(error.message, kMaxReasonLength));
    case ErrorKind::authentication:
        return "The key for OpenRouter is not correct. Enter a correct key in the model settings.";
    case ErrorKind::credits:
        return "Your OpenRouter account does not have sufficient credits for this request. Add credits at "
               "openrouter.ai/settings/credits.";
    case ErrorKind::creditsInUse:
        return "OpenRouter holds the credits of your account for your last requests." +
               retryAdvice(response) + " You can also add credits at openrouter.ai/settings/credits.";
    case ErrorKind::budget:
        return describeSpentBudget();
    case ErrorKind::permission:
        return "OpenRouter stopped this request. Your key does not have the permission, or a rule of your "
               "account does not allow the request. Look at the settings of your account at openrouter.ai.";
    case ErrorKind::refusal: // the message can have the text of the user, so it is not here
        return describeRefusal();
    case ErrorKind::noCompany:
        if (model.empty())
            break;
        return "No company offers the model " + model +
               " with the data rule of GrooveLM. The rule is that the company does not collect your data. "
               "Select a different model in the model settings.";
    case ErrorKind::timeout:
        return "The model used too much time for the answer. Try again.";
    case ErrorKind::tooLarge:
        return "The request is too large for this model. Use a shorter prompt.";
    case ErrorKind::cutAnswer:
        return describeCutAnswer();
    case ErrorKind::rateLimit:
        return "Your account or the model is at a limit of OpenRouter." + retryAdvice(response);
    case ErrorKind::internal:
        return "OpenRouter has an internal error. Try again later.";
    case ErrorKind::badGateway:
        return "The company that runs the model did not give a correct answer to OpenRouter. Try again "
               "later, "
               "or select a different model in the model settings.";
    case ErrorKind::unavailable:
        return "At this time, no company can run the model with the data rule of GrooveLM." +
               retryAdvice(response) + " You can also select a different model in the model settings.";
    case ErrorKind::unknown:
        break;
    }
    if (response.status == 200) // an error in the stream that is not known
        return "OpenRouter stopped with an unknown error. Try again later.";
    return "OpenRouter gave the unexpected status " + std::to_string(response.status) + ". Try again later.";
}

bool isOnlyAboutRequest(ErrorKind kind) {
    return kind == ErrorKind::invalidRequest || kind == ErrorKind::refusal || kind == ErrorKind::noCompany ||
           kind == ErrorKind::tooLarge || kind == ErrorKind::cutAnswer;
}

/// Not for an error with a different known reason, for example the credits: the user must read this reason.
bool isAboutClip(ErrorKind kind, const HttpResponse& response, const ApiError& error) {
    const int status = error.code != 0 ? error.code : response.status;
    const bool isOfFormat = status == 400 || status == 413 || status == 415;
    return isOfFormat &&
           (kind == ErrorKind::invalidRequest || kind == ErrorKind::tooLarge || kind == ErrorKind::unknown);
}

bool isShortProblem(ErrorKind kind, const HttpResponse& response) {
    // With this header, the service tells the client to wait. A second try at once is then of no use.
    const bool mustWait = std::any_of(response.headers.begin(), response.headers.end(),
                                      [](const auto& header) { return header.first == "retry-after"; });
    return !mustWait &&
           (kind == ErrorKind::internal || kind == ErrorKind::badGateway || kind == ErrorKind::unavailable);
}

} // namespace

ApiError readApiError(const Json& value) {
    const Json& object = member(value, "error");
    const Json& code = member(object, "code");
    const Json& metadata = member(object, "metadata");
    ApiError error;
    if (code.is_number_integer() && code >= 100 && code <= 599)
        error.code = code.get<int>();
    error.type = readText(member(metadata, "error_type"));
    error.limit = readText(member(metadata, "limit_source"));
    error.message = readText(member(object, "message"));
    error.isModeration =
        !member(metadata, "flagged_input").is_null() || !member(metadata, "reasons").is_null();
    return error;
}

RequestFailure describeError(const HttpResponse& response, const ApiError& error, const std::string& model,
                             bool hasClip) {
    const ErrorKind kind = errorKind(response.status, error);
    const bool isClipProblem = hasClip && isAboutClip(kind, response, error);
    std::string text = isClipProblem ? kClipRefused : textOf(kind, response, error, model);
    if (kind == ErrorKind::authentication)
        return {{ConnectionState::notSignedIn, text}, text, false, {}};
    if (kind == ErrorKind::rateLimit || kind == ErrorKind::creditsInUse)
        return limitFailure(response, std::move(text));
    if (kind == ErrorKind::credits || kind == ErrorKind::budget)
        return accountFailure(std::move(text));
    if (kind == ErrorKind::permission)
        return permissionFailure(std::move(text));
    const bool isFromService = error.code != 0 || !error.type.empty();
    if (!model.empty() && isFromService && (isClipProblem || isOnlyAboutRequest(kind)))
        return requestFailure(std::move(text));
    return connectionFailure(std::move(text), isShortProblem(kind, response));
}

std::string describeSpentBudget() {
    return "Your OpenRouter key or account is at its spending limit. Increase the limit at "
           "openrouter.ai/keys, "
           "or wait until the limit starts again.";
}

std::string describeRefusal() {
    return "The model refused this request for safety reasons. Change the prompt.";
}

std::string describeCutAnswer() {
    return "The answer of the model was too long and is not complete. Ask for a simpler part.";
}

} // namespace octet::openrouter
