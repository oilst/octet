#include "OpenRouterTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <stdexcept>

using namespace octet;
using namespace octet::test;

namespace {

struct ErrorCase {
    int status;
    std::string type; // empty if the documentation has no type for the status
    std::string part; // of the text for the user
    ConnectionState state;
};

const std::vector<ErrorCase> kErrors = {
    {400, "invalid_request", "did not accept", ConnectionState::connected},
    {401, "authentication", "not correct", ConnectionState::notSignedIn},
    {402, "payment_required", "Add credits at openrouter.ai/settings/credits", ConnectionState::error},
    {403, "permission_denied", "permission", ConnectionState::error},
    {404, "not_found", "No company offers the model " + kSonnet + " with the data rule of GrooveLM",
     ConnectionState::connected},
    {408, "timeout", "too much time", ConnectionState::error},
    {413, "payload_too_large", "too large", ConnectionState::connected},
    {422, "unprocessable", "did not accept", ConnectionState::connected},
    {429, "rate_limit_exceeded", "limit", ConnectionState::rateLimited},
    {500, "server", "internal error", ConnectionState::error},
    {502, "provider_unavailable", "did not give a correct answer", ConnectionState::error},
    {503, "provider_overloaded", "no company can run the model", ConnectionState::error},
    {504, "timeout", "too much time", ConnectionState::error},
};

bool hasRepeat(int status) {
    return status == 500 || status == 502 || status == 503;
}

bool showsReason(int status) {
    return status == 400 || status == 422;
}

void checkStatus(const ConnectionStatus& status, ConnectionState state, const std::string& error) {
    CHECK(status.state == state);
    CHECK(status.message == (state == ConnectionState::connected ? std::string() : error));
}

FakeReply limitReply(int status, const std::string& limit) {
    Json body = errorObject(status);
    body["error"]["metadata"] = {{"limit_source", limit}, {"remedy_hint", "internal text"}};
    return {status, body.dump(), {}, {}, false};
}

} // namespace

TEST_CASE("Each error of OpenRouter has a text and a state") {
    const ErrorCase expected = GENERATE(from_range(kErrors));
    const bool hasType = GENERATE(true, false);
    const bool isInStream = GENERATE(true, false);
    CAPTURE(expected.status, hasType, isInStream);
    const std::string type = hasType ? expected.type : "";
    const FakeReply reply = isInStream ? answerReply(kProcessing + errorChunk(expected.status, type))
                                       : errorReply(expected.status, type);
    OpenRouterRig rig;
    if (hasRepeat(expected.status))
        rig.transport->add(reply);
    const ModelAnswer answer = rig.send(reply, kSonnet);
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, expected.part));
    CHECK(contains(answer.error, "internal text") == showsReason(expected.status));
    checkStatus(rig.provider.status(), expected.state, answer.error);
    CHECK(rig.requestCount() == (hasRepeat(expected.status) ? 2 : 1));
}

TEST_CASE("The status is sufficient if the body of an error is not readable") {
    const ErrorCase expected = GENERATE(from_range(kErrors));
    const std::string body = GENERATE("", "<html>Error</html>", "[]", R"({"error":"text"})",
                                      R"({"error":{"code":"400","metadata":[]}})",
                                      R"({"error":{"code":1e300}})", R"({"error":{"code":4294967696}})");
    CAPTURE(expected.status, body);
    OpenRouterRig rig;
    const FakeReply reply{expected.status, body, {}, {}, false};
    if (hasRepeat(expected.status))
        rig.transport->add(reply);
    const ModelAnswer answer = rig.send(reply, kSonnet);
    CHECK(contains(answer.error, expected.part));
    // The reply can come from a proxy. So it does not show that the connection is good.
    const bool isUnclear = expected.state == ConnectionState::connected;
    checkStatus(rig.provider.status(), isUnclear ? ConnectionState::error : expected.state, answer.error);
}

TEST_CASE("The type of an error is more important than its status") {
    const auto [status, type, part] = GENERATE(table<int, std::string, std::string>({
        {400, "invalid_prompt", "did not accept"},
        {400, "context_length_exceeded", "too large"},
        {400, "string_too_long", "too large"},
        {400, "max_tokens_exceeded", "too long and is not complete"},
        {400, "token_limit_exceeded", "credits"},
        {403, "content_policy_violation", "safety"},
        {403, "refusal", "safety"},
        {403, "payment_required", "credits"},
    }));
    CAPTURE(type);
    OpenRouterRig rig;
    CHECK(contains(rig.send(errorReply(status, type)).error, part));
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("The limit that stopped a request decides what the user can do") {
    const auto [status, limit, part, state] = GENERATE(table<int, std::string, std::string, ConnectionState>({
        {402, "openrouter_credits", "Add credits", ConnectionState::error},
        {402, "openrouter_key_limit", "spending limit", ConnectionState::error},
        {403, "openrouter_key_limit", "spending limit", ConnectionState::error},
        {403, "openrouter_guardrail_budget", "spending limit", ConnectionState::error},
        {403, "openrouter_workspace_budget", "spending limit", ConnectionState::error},
        {402, "openrouter_in_flight_budget", "holds the credits", ConnectionState::rateLimited},
        {429, "openrouter_new_account", "at a limit", ConnectionState::rateLimited},
        {429, "openrouter_guardrail_rate_limit", "at a limit", ConnectionState::rateLimited},
    }));
    CAPTURE(status, limit);
    OpenRouterRig rig;
    const ModelAnswer answer = rig.send(limitReply(status, limit));
    CHECK(contains(answer.error, part));
    CHECK_FALSE(contains(answer.error, "internal text"));
    checkStatus(rig.provider.status(), state, answer.error);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("A moderation error does not repeat the text of the user") {
    Json body = errorObject(403, "", "Your input was flagged: a secret pad");
    body["error"]["metadata"] = {{"reasons", {"a secret pad"}},
                                 {"flagged_input", "a secret pad"},
                                 {"provider_name", "Anthropic"},
                                 {"model_slug", kOpus}};
    OpenRouterRig rig;
    const ModelAnswer answer = rig.send({403, body.dump(), {}, {}, false});
    CHECK(answer.error == "The model refused this request for safety reasons. Change the prompt.");
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::connected, {}});
}

TEST_CASE("The reason of a refused request has 200 characters at most") {
    OpenRouterRig rig;
    std::string longText;
    for (int i = 0; i < 300; ++i)
        longText += "\xC3\xA4";
    const ModelAnswer answer = rig.send(errorReply(400, "invalid_request", longText));
    CHECK(answer.error.ends_with(": " + longText.substr(0, 400)));
}

TEST_CASE("An unknown status has its number in the text") {
    OpenRouterRig rig;
    CHECK(contains(rig.send(errorReply(418, "teapot")).error, "418"));
    CHECK(rig.state() == ConnectionState::error);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("The time to wait is in the text if it is a number") {
    const int status = GENERATE(402, 429, 503);
    const auto [value, part] = GENERATE(table<std::string, std::string>({
        {"20", "Try again in 20 seconds."},
        {"1", "Try again in 1 second."},
        {"Wed, 21 Oct 2026 07:28:00 GMT", "Try again later."},
    }));
    CAPTURE(status, value);
    OpenRouterRig rig;
    FakeReply reply = status == 402 ? limitReply(402, "openrouter_in_flight_budget") : errorReply(status);
    reply.headers = {{"content-type", "application/json"}, {"retry-after", value}};
    const ModelAnswer answer = rig.send(reply);
    CHECK(contains(answer.error, part));
    CHECK(rig.provider.status().message == answer.error);
    CHECK(rig.requestCount() == 1); // the provider does not try again before this time
}

TEST_CASE("The second try after a problem of the service can work") {
    const FakeReply first =
        GENERATE(errorReply(500, "server"), errorReply(502), errorReply(503, "provider_overloaded"),
                 answerReply(errorChunk(502, "provider_unavailable")),
                 answerReply(kProcessing + textChunk("") + errorChunk(500, "server")));
    OpenRouterRig rig;
    rig.transport->add(first);
    const ModelAnswer answer = rig.send(answerReply(message("{}")));
    CHECK(answer.text == "{}");
    CHECK_FALSE(answer.isRepeated); // the model did not write an empty answer
    CHECK(rig.state() == ConnectionState::connected);
    const auto requests = rig.transport->requests();
    REQUIRE(requests.size() == 2);
    CHECK(requests[0].body == requests[1].body);
}

TEST_CASE("There is no second try after text arrived") {
    OpenRouterRig rig;
    const ModelAnswer answer =
        rig.send(answerReply(textChunk("{\"a\"") + errorChunk(502, "provider_unavailable")));
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, "did not give a correct answer"));
    CHECK(rig.state() == ConnectionState::error);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("There is only one more try, also for two different problems") {
    OpenRouterRig rig;
    rig.transport->add(answerReply(message("")));
    CHECK(contains(rig.send(errorReply(500, "server")).error, "internal error"));
    CHECK(rig.requestCount() == 2);
}

TEST_CASE("An error in the stream is an error also if the stream ends correctly") {
    OpenRouterRig rig;
    const std::string error = GENERATE(
        errorChunk(599, "error_of_the_future"), event({{"error", "text"}}), event(chunk({}, "error")),
        event({{"choices", {{{"finish_reason", "error"}, {"error", {{"message", "text"}}}}}}}));
    const ModelAnswer answer = rig.send(answerReply(error + message("{}")));
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, "unknown error"));
    CHECK(rig.state() == ConnectionState::error);
}

TEST_CASE("The error of a choice counts as the error of the stream") {
    OpenRouterRig rig;
    Json data = chunk({{"content", ""}}, GENERATE("error", "stop"));
    data["choices"][0].update(errorObject(429, "rate_limit_exceeded"));
    rig.send(answerReply(event(data)));
    CHECK(rig.state() == ConnectionState::rateLimited);
}

TEST_CASE("An error can come as JSON with the status 200") {
    OpenRouterRig rig;
    const ModelAnswer answer = rig.send(answerReply(errorObject(402, "payment_required").dump()));
    CHECK(contains(answer.error, "credits"));
    CHECK(rig.state() == ConnectionState::error);
}

TEST_CASE("Without an answer, the text of the transport is the error") {
    OpenRouterRig rig;
    const std::string text = GENERATE("There is no network.", "");
    const ModelAnswer answer = rig.send(FakeReply{0, {}, {}, text, false});
    CHECK(answer.error ==
          (text.empty() ? "There is no connection to OpenRouter. Check your network." : text));
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::error, answer.error});
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("The key is never in a text for the user") {
    OpenRouterRig rig;
    ModelAnswer answer;
    SECTION("OpenRouter repeats it") {
        // The cut at 200 characters must not leave a part of the key.
        const std::string text = std::string(195, 'x') + kTestKey + " " + kTestKey;
        answer = rig.send(errorReply(400, "invalid_request", text));
        CHECK_FALSE(contains(answer.error, kTestKey.substr(0, 5)));
    }
    SECTION("the stream repeats it") {
        answer = rig.send(answerReply(event(errorObject(400, "invalid_request", "Bad key " + kTestKey))));
        CHECK(contains(answer.error, "Bad key [key]"));
    }
    SECTION("the transport repeats it") {
        answer = rig.send(FakeReply{0, {}, {}, "Bad header " + kTestKey + ".", false});
        CHECK(answer.error == "Bad header [key].");
    }
    CHECK_FALSE(answer.error.empty());
    CHECK_FALSE(contains(answer.error, kTestKey));
    CHECK_FALSE(contains(rig.provider.status().message, kTestKey));
}

TEST_CASE("An exception of the transport does not leave the provider") {
    class ThrowingTransport : public HttpTransport {
        HttpResponse send(const HttpRequest&, const std::function<void(std::string_view)>&,
                          CancelToken&) override {
            throw std::runtime_error("text with " + kTestKey);
        }
    };
    OpenRouterProvider provider(std::make_shared<ThrowingTransport>(), [] { return ApiKey{kTestKey, {}}; });
    CancelToken token;
    provider.refresh(token);
    const ModelAnswer answer = provider.send(OpenRouterRig::request(), token);
    CHECK_FALSE(answer.error.empty());
    CHECK_FALSE(contains(answer.error, kTestKey));
}

namespace {

ModelAnswer sendClip(OpenRouterRig& rig, FakeReply reply) {
    rig.refreshWithList({hearingModel()});
    rig.transport->add(std::move(reply));
    return rig.provider.send(OpenRouterRig::requestWithClip(), rig.token);
}
constexpr std::size_t kRefreshRequests = 2; // the key and the list

} // namespace

TEST_CASE("A request with a clip never goes out two times (F5)") {
    const FakeReply reply = GENERATE(errorReply(500, "server"), errorReply(502), errorReply(503),
                                     answerReply(errorChunk(502, "provider_unavailable")),
                                     answerReply(message("")));
    OpenRouterRig rig;
    const ModelAnswer answer = sendClip(rig, reply);
    CHECK(answer.text.empty());
    CHECK_FALSE(answer.error.empty());
    CHECK_FALSE(answer.usedAudio);
    CHECK(rig.requestCount() == kRefreshRequests + 1);
}

TEST_CASE("A refused clip has its own text (F5)") {
    const auto [status, type] = GENERATE(table<int, std::string>({{400, "invalid_request"},
                                                                  {400, ""},
                                                                  {400, "context_length_exceeded"},
                                                                  {413, "payload_too_large"},
                                                                  {415, ""},
                                                                  {415, "error_of_the_future"}}));
    const bool isInStream = GENERATE(true, false);
    CAPTURE(status, type, isInStream);
    OpenRouterRig rig;
    const ModelAnswer answer =
        sendClip(rig, isInStream ? answerReply(errorChunk(status, type)) : errorReply(status, type));
    CHECK(answer.error ==
          "The provider did not accept the audio. Select a different model, or remove the audio file.");
    CHECK_FALSE(answer.usedAudio);
    CHECK(rig.state() == ConnectionState::connected);
    CHECK(rig.requestCount() == kRefreshRequests + 1);
}

TEST_CASE("A different reason stays visible for a request with a clip (F5)") {
    const auto [status, type, part] = GENERATE(table<int, std::string, std::string>({
        {400, "token_limit_exceeded", "credits"},
        {400, "max_tokens_exceeded", "too long and is not complete"},
        {403, "refusal", "safety"},
        {404, "not_found", "No company offers"},
        {429, "rate_limit_exceeded", "limit"},
    }));
    CAPTURE(type);
    OpenRouterRig rig;
    CHECK(contains(sendClip(rig, errorReply(status, type)).error, part));
}

TEST_CASE("The audio is never in a text for the user (F5)") {
    OpenRouterRig rig;
    const std::string data = encodeBase64(kClipBytes);
    const ModelAnswer answer = sendClip(rig, errorReply(422, "unprocessable", "Bad data: " + data + " end"));
    CHECK(contains(answer.error, "Bad data: [audio] end"));
    CHECK_FALSE(contains(answer.error, data.substr(0, 20)));
}

TEST_CASE("Without a clip, the errors are as before (F5)") {
    OpenRouterRig rig;
    rig.refreshWithList({hearingModel()});
    rig.transport->add(errorReply(413, "payload_too_large"));
    CHECK(rig.send("google/gemini-4-neon").error ==
          "The request is too large for this model. Use a shorter prompt.");
}
