#include "octet/claude/ClaudeProvider.h"
#include "api_error.h"
#include "message_stream.h"
#include <algorithm>
#include <utility>

namespace octet {
namespace {

using OrderedJson = nlohmann::ordered_json; // keeps the order of the properties in the schema

constexpr const char* kMessagesUrl = "https://api.anthropic.com/v1/messages";
constexpr const char* kModelsUrl = "https://api.anthropic.com/v1/models?limit=1";
constexpr const char* kApiVersion = "2026-10-21";
constexpr const char* kFallbackBeta = "server-side-fallback-2026-07-01";
constexpr const char* kDefaultModel = "claude-opus-5-6";
constexpr int kMaxTokens = 32000;
constexpr std::size_t kMaxStopReasonLength = 40;

HttpRequest makeRequest(std::string method, std::string url, const std::string& key) {
    HttpRequest request;
    request.method = std::move(method);
    request.url = std::move(url);
    request.headers = {{"x-api-key", key}, {"anthropic-version", kApiVersion}};
    return request;
}

/// Empty if the schema is not a JSON object.
std::string makeBody(const ModelRequest& request, const std::string& model, bool hasFallback) {
    OrderedJson body = {{"model", model}, {"max_tokens", kMaxTokens}, {"stream", true}};
    if (!request.system.empty())
        body["system"] = OrderedJson::array(
            {{{"type", "text"}, {"text", request.system}, {"cache_control", {{"type", "ephemeral"}}}}});
    body["messages"] = OrderedJson::array({{{"role", "user"}, {"content", request.prompt}}});
    body["output_config"]["effort"] = request.isSimple ? "low" : "medium";
    if (!request.schema.empty()) {
        OrderedJson schema = OrderedJson::parse(request.schema, nullptr, false);
        if (!schema.is_object())
            return {};
        body["output_config"]["format"] = {{"type", "json_schema"}, {"schema", std::move(schema)}};
    }
    if (hasFallback)
        body["fallbacks"] = "default";
    return body.dump(-1, ' ', false, OrderedJson::error_handler_t::replace);
}

RequestFailure apiFailure(const HttpResponse& response, ApiError error, const std::string& model,
                          const std::string& key) {
    error.message = withoutKey(std::move(error.message), key);
    std::string text = describeError(response, error, model);
    const ErrorKind kind = errorKind(response.status, error.type);
    if (kind == ErrorKind::authentication)
        return {{ConnectionState::notSignedIn, text}, text, false, {}};
    if (kind == ErrorKind::rateLimit)
        return limitFailure(response, std::move(text));
    if (kind == ErrorKind::billing)
        return accountFailure(std::move(text));
    if (kind == ErrorKind::permission)
        return permissionFailure(std::move(text));
    if (!model.empty() && isOnlyAboutRequest(error))
        return requestFailure(std::move(text));
    return connectionFailure(std::move(text), kind == ErrorKind::internal || kind == ErrorKind::overloaded);
}

/// The problems that a message request and a refresh have in common.
std::optional<RequestFailure> findFailure(const HttpReply& reply, const std::string& model,
                                          const std::string& key) {
    if (reply.isTooLarge)
        return connectionFailure("The answer of the Claude API is too large. Try again.");
    if (reply.response.status == 0)
        return connectionFailure(reply.response.error.empty()
                                     ? "There is no connection to the Claude API. Check your network."
                                     : withoutKey(reply.response.error, key));
    if (reply.response.status != 200)
        return apiFailure(reply.response,
                          readApiError(nlohmann::json::parse(reply.bodyStart, nullptr, false)), model, key);
    return std::nullopt;
}

std::optional<RequestFailure> findFailure(const HttpReply& reply, const MessageStream& stream,
                                          const std::string& model, const std::string& key) {
    std::optional<RequestFailure> failure = findFailure(reply, model, key);
    if (!failure && stream.error())
        failure = apiFailure(reply.response, *stream.error(), model, key);
    if (failure) {
        failure->canTryAgain = failure->canTryAgain && !stream.hasText();
        return failure;
    }
    if (!stream.isComplete())
        return connectionFailure(
            "The connection to the Claude API stopped before the end of the answer. Try again.");
    const std::string& reason = stream.stopReason();
    if (reason == "refusal")
        return requestFailure("The model refused this request for safety reasons. Change the prompt.");
    if (reason == "max_tokens")
        return requestFailure(
            "The answer of the model was too long and is not complete. Ask for a simpler part.");
    if (reason == "schema_enforcement_failed")
        return requestFailure("The model did not write an answer in the correct format. Try again.", true);
    if (reason != "end_turn")
        return requestFailure("The model stopped before the end of the answer. Reason: " +
                              (reason.empty() ? "unknown" : cutText(reason, kMaxStopReasonLength)) + ".");
    if (!stream.hasText())
        return requestFailure("The model sent an empty answer. Try again.");
    return std::nullopt;
}

} // namespace

ClaudeProvider::ClaudeProvider(std::shared_ptr<HttpTransport> transport, std::function<ApiKey()> readKey,
                               std::function<Clock::time_point()> now)
    : ApiProvider(std::move(transport), std::move(readKey), "the Claude API", std::move(now)) {}

std::vector<ModelChoice> ClaudeProvider::models() const {
    return {{kDefaultModel, "Claude Opus 5.6"},
            {"claude-sonnet-5-6", "Claude Sonnet 5.6"},
            {"claude-haiku-5-5", "Claude Haiku 5.5"},
            {"claude-fable-5-2", "Claude Fable 5.2"}};
}

std::string ClaudeProvider::simpleModel() const {
    return "claude-haiku-5-5";
}

ConnectionStatus ClaudeProvider::look(const std::string& key, CancelToken& token) {
    const HttpReply reply =
        transmit(transport(), makeRequest("GET", kModelsUrl, key), token, [](std::string_view) {});
    const auto failure = findFailure(reply, {}, key);
    return failure ? failure->status : ConnectionStatus{ConnectionState::connected, {}};
}

ApiProvider::Result ClaudeProvider::ask(const ModelRequest& request, const std::string& model,
                                        const std::string& key, CancelToken& token) {
    const bool hasFallback = !model.starts_with("claude-haiku"); // the API refuses it for these models
    HttpRequest http = makeRequest("POST", kMessagesUrl, key);
    http.headers.emplace_back("content-type", "application/json");
    if (hasFallback)
        http.headers.emplace_back("anthropic-beta", kFallbackBeta);
    http.body = makeBody(request, model, hasFallback);
    if (http.body.empty())
        return {{{}, "GrooveLM cannot send the request, because its schema is not correct.", model},
                std::nullopt,
                {}};

    // One more try for a problem of the service, and one more for an answer in an incorrect format.
    bool canRepeatForService = true;
    bool canRepeatForFormat = true;
    for (;;) {
        MessageStream stream;
        const HttpReply reply =
            transmit(transport(), http, token, [&](std::string_view piece) { stream.feed(piece); });
        if (token.isCancelled())
            return {};
        auto failure = findFailure(reply, stream, model, key);
        if (failure && failure->canTryAgain) {
            const bool isService = failure->status.state != ConnectionState::connected;
            if (std::exchange(isService ? canRepeatForService : canRepeatForFormat, false))
                continue;
        }
        const std::string& author = stream.model().empty() ? model : stream.model();
        const bool isRepeated = !canRepeatForFormat;
        if (failure)
            return {{{}, std::move(failure->error), author, isRepeated},
                    std::move(failure->status),
                    failure->hold};
        return {
            {stream.text(), {}, author, isRepeated}, ConnectionStatus{ConnectionState::connected, {}}, {}};
    }
}

} // namespace octet
