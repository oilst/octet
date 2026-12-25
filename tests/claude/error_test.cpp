#include "ClaudeTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <stdexcept>

using namespace octet;
using namespace octet::test;

namespace {

struct ErrorCase {
    int status;
    std::string type;
    std::string part; // of the text for the user
    ConnectionState state;
};

const std::vector<ErrorCase> kErrors = {
    {400, "invalid_request_error", "did not accept", ConnectionState::connected},
    {401, "authentication_error", "not correct", ConnectionState::notSignedIn},
    {402, "billing_error", "payment", ConnectionState::error},
    {403, "permission_error", "permission", ConnectionState::error},
    {404, "not_found_error", "claude-sonnet-5-6 is not available", ConnectionState::connected},
    {413, "request_too_large", "too large", ConnectionState::connected},
    {429, "rate_limit_error", "limit", ConnectionState::rateLimited},
    {500, "api_error", "internal error", ConnectionState::error},
    {504, "timeout_error", "too much time", ConnectionState::error},
    {529, "overloaded_error", "overloaded", ConnectionState::error},
};

bool hasRepeat(int status) {
    return status == 500 || status == 529;
}

void checkStatus(const ConnectionStatus& status, ConnectionState state, const std::string& error) {
    CHECK(status.state == state);
    CHECK(status.message == (state == ConnectionState::connected ? std::string() : error));
}

} // namespace

TEST_CASE("Each error of the API has a text and a state") {
    const ErrorCase expected = GENERATE(from_range(kErrors));
    CAPTURE(expected.status);
    ClaudeRig rig;
    const FakeReply reply = errorReply(expected.status, expected.type);
    if (hasRepeat(expected.status))
        rig.transport->add(reply);
    const ModelAnswer answer = rig.send(reply, "claude-sonnet-5-6");
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, expected.part));
    CHECK(contains(answer.error, "internal text") == (expected.status == 400));
    CHECK(answer.model == "claude-sonnet-5-6");
    checkStatus(rig.provider.status(), expected.state, answer.error);
    CHECK(rig.requestCount() == (hasRepeat(expected.status) ? 2 : 1));
}

TEST_CASE("The status is sufficient if the body of an error is not readable") {
    const ErrorCase expected = GENERATE(from_range(kErrors));
    const std::string body =
        GENERATE("", "<html>Error</html>", "[]", R"({"error":"text"})", R"({"error":{"type":3}})");
    CAPTURE(expected.status, body);
    ClaudeRig rig;
    const FakeReply reply{expected.status, body, {}, {}, false};
    if (hasRepeat(expected.status))
        rig.transport->add(reply);
    const ModelAnswer answer = rig.send(reply, "claude-sonnet-5-6");
    CHECK(contains(answer.error, expected.part));
    // Without the type, the reply can come from a proxy. So it does not show that the connection is good.
    const bool isUnclear = expected.state == ConnectionState::connected;
    checkStatus(rig.provider.status(), isUnclear ? ConnectionState::error : expected.state, answer.error);
}

TEST_CASE("The type of an error is more important than its status") {
    ClaudeRig rig;
    CHECK(contains(rig.send(errorReply(400, "billing_error")).error, "payment"));
    CHECK(rig.state() == ConnectionState::error);
}

TEST_CASE("An unknown status has its number in the text") {
    ClaudeRig rig;
    CHECK(contains(rig.send(errorReply(418, "teapot_error")).error, "418"));
    CHECK(rig.state() == ConnectionState::error);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("The time to wait is in the text if it is a number") {
    const auto [value, part] = GENERATE(table<std::string, std::string>({
        {"20", "Try again in 20 seconds."},
        {"1", "Try again in 1 second."},
        {"", "Try again later."},
        {"-5", "Try again later."},
        {"99999999999999", "Try again later."},
        {"Wed, 21 Oct 2026 07:28:00 GMT", "Try again later."},
    }));
    ClaudeRig rig;
    FakeReply reply = errorReply(429, "rate_limit_error");
    reply.headers = {{"content-type", "application/json"}, {"retry-after", value}};
    const ModelAnswer answer = rig.send(reply);
    CHECK(contains(answer.error, part));
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::rateLimited, answer.error});
}

TEST_CASE("The second try after a problem of the service can work") {
    const FakeReply first = GENERATE(errorReply(500, "api_error"), errorReply(529, "overloaded_error"),
                                     answerReply(event(errorObject("overloaded_error"))),
                                     answerReply(messageStart("m") + event(errorObject("api_error"))));
    ClaudeRig rig;
    rig.transport->add(first);
    const ModelAnswer answer = rig.send(answerReply(message("{}")));
    CHECK(answer.text == "{}");
    CHECK_FALSE(answer.isRepeated); // the model did not write a wrong answer
    CHECK(rig.state() == ConnectionState::connected);
    CHECK(rig.requestCount() == 2);
}

TEST_CASE("There is no second try after text arrived") {
    ClaudeRig rig;
    const std::string body =
        messageStart("m") + textBlock(0, "{\"a\"") + event(errorObject("overloaded_error"));
    const ModelAnswer answer = rig.send(answerReply(body));
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, "overloaded"));
    CHECK(rig.state() == ConnectionState::error);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("The two reasons for one more try are independent, and there are three requests at most") {
    ClaudeRig rig;
    const FakeReply wrong = answerReply(message("{", "schema_enforcement_failed"));
    rig.transport->add(errorReply(529, "overloaded_error"));
    rig.transport->add(wrong);
    CHECK(contains(rig.send(errorReply(529, "overloaded_error")).error, "overloaded"));
    CHECK(rig.requestCount() == 3);
}

TEST_CASE("An error event is an error also if the stream ends correctly") {
    ClaudeRig rig;
    const std::string type = GENERATE("rate_limit_error", "error_of_the_future");
    const ModelAnswer answer = rig.send(answerReply(event(errorObject(type)) + message("{}")));
    CHECK(answer.text.empty());
    CHECK_FALSE(answer.error.empty());
    CHECK(rig.state() ==
          (type == "rate_limit_error" ? ConnectionState::rateLimited : ConnectionState::error));
}

TEST_CASE("Without an answer, the text of the transport is the error") {
    ClaudeRig rig;
    const std::string text = GENERATE("There is no network.", "");
    const ModelAnswer answer = rig.send(FakeReply{0, {}, {}, text, false});
    CHECK(answer.error ==
          (text.empty() ? "There is no connection to the Claude API. Check your network." : text));
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::error, answer.error});
}

TEST_CASE("The reason of a refused request has 200 characters at most") {
    ClaudeRig rig;
    std::string longText;
    for (int i = 0; i < 300; ++i)
        longText += "\xC3\xA4";
    const ModelAnswer answer = rig.send(errorReply(400, "invalid_request_error", longText));
    CHECK(answer.error.ends_with(": " + longText.substr(0, 400)));
}

TEST_CASE("The key is never in a text for the user") {
    ClaudeRig rig;
    ModelAnswer answer;
    SECTION("the API repeats it") {
        // The cut at 200 characters must not leave a part of the key.
        const std::string text = std::string(195, 'x') + kTestKey + " " + kTestKey;
        answer = rig.send(errorReply(400, "invalid_request_error", text));
        CHECK_FALSE(contains(answer.error, kTestKey.substr(0, 5)));
    }
    SECTION("the transport repeats it") {
        answer = rig.send(FakeReply{0, {}, {}, "Bad header " + kTestKey + ".", false});
        CHECK(answer.error == "Bad header [key].");
    }
    SECTION("the store of the system repeats it") {
        rig.key.problem = "Cannot decode " + kTestKey + ".";
        answer = rig.send();
        CHECK(answer.error == "Cannot decode [key].");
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
    ClaudeProvider provider(std::make_shared<ThrowingTransport>(), [] { return ApiKey{kTestKey, {}}; });
    CancelToken token;
    provider.refresh(token);
    const ModelAnswer answer = provider.send(ClaudeRig::request(), token);
    CHECK_FALSE(answer.error.empty());
    CHECK_FALSE(contains(answer.error, kTestKey));
}
