#include "ClaudeTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <optional>
#include <set>

using namespace octet;
using namespace octet::test;

namespace {

std::optional<std::string> header(const HttpRequest& request, const std::string& name) {
    for (const auto& [key, value] : request.headers)
        if (key == name)
            return value;
    return std::nullopt;
}

HttpRequest sentRequest(const ModelRequest& request) {
    ClaudeRig rig;
    rig.transport->add(answerReply(message("{}")));
    rig.provider.send(request, rig.token);
    REQUIRE(rig.requestCount() == 1);
    return rig.transport->requests().front();
}

} // namespace

TEST_CASE("The provider names itself and its models, and the first model is the default") {
    ClaudeRig rig;
    CHECK(rig.provider.id() == "claude-api");
    CHECK(rig.provider.name() == "Claude API");
    const std::vector<ModelChoice> expected = {{"claude-opus-5-6", "Claude Opus 5.6"},
                                               {"claude-sonnet-5-6", "Claude Sonnet 5.6"},
                                               {"claude-haiku-5-5", "Claude Haiku 5.5"},
                                               {"claude-fable-5-2", "Claude Fable 5.2"}};
    CHECK(rig.provider.models() == expected);
    CHECK(rig.keyReads == 0);
    CHECK(rig.requestCount() == 0);
}

TEST_CASE("A request has the headers and the body of the Messages API") {
    const HttpRequest http = sentRequest(ClaudeRig::request());
    CHECK(http.method == "POST");
    CHECK(http.url == "https://api.anthropic.com/v1/messages");
    CHECK(header(http, "content-type") == "application/json");
    CHECK(header(http, "x-api-key") == kTestKey);
    CHECK(header(http, "anthropic-version") == "2026-10-21");
    CHECK(header(http, "anthropic-beta") == "server-side-fallback-2026-07-01");
    CHECK_FALSE(contains(http.body, kTestKey));

    const Json expected = Json::parse(R"({
        "model": "claude-opus-5-6",
        "max_tokens": 32000,
        "stream": true,
        "system": [{"type": "text", "text": "The rules.", "cache_control": {"type": "ephemeral"}}],
        "messages": [{"role": "user", "content": "A warm pad."}],
        "output_config": {
            "effort": "medium",
            "format": {"type": "json_schema", "schema": {
                "type": "object",
                "properties": {"title": {"type": "string"}, "code": {"type": "string"}}
            }}
        },
        "fallbacks": "default"
    })");
    CHECK(Json::parse(http.body) == expected);
}

TEST_CASE("The schema keeps the order of its properties") {
    const HttpRequest http = sentRequest(ClaudeRig::request());
    CHECK(http.body.find("\"title\"") < http.body.find("\"code\""));
}

TEST_CASE("A simple request has a low effort and goes to Haiku") {
    ModelRequest request = ClaudeRig::request("claude-fable-5-2");
    request.isSimple = true;
    const Json body = Json::parse(sentRequest(request).body);
    CHECK(body["output_config"]["effort"] == "low");
    CHECK(body["model"] == "claude-haiku-5-5");
}

TEST_CASE("Empty optional texts are not in the body") {
    ModelRequest request = ClaudeRig::request();
    request.system.clear();
    request.schema.clear();
    const Json body = Json::parse(sentRequest(request).body);
    CHECK_FALSE(body.contains("system"));
    CHECK_FALSE(body["output_config"].contains("format"));
}

TEST_CASE("The body has no field that the API refuses") {
    const std::string model = GENERATE("", "claude-sonnet-5-6", "claude-haiku-5-5", "claude-fable-5-2");
    const Json body = Json::parse(sentRequest(ClaudeRig::request(model)).body);
    const std::set<std::string> allowed = {"model",    "max_tokens",    "stream",   "system",
                                           "messages", "output_config", "fallbacks"};
    for (const auto& item : body.items())
        CHECK(allowed.count(item.key()) == 1);
    CHECK(body["messages"].size() == 1);
}

TEST_CASE("Only Haiku has no fallback for a refusal") {
    const std::string model = GENERATE("claude-sonnet-5-6", "claude-fable-5-2", "a-model-of-the-future",
                                       "claude-haiku-5-5", "claude-haiku-9");
    const bool hasFallback = !model.starts_with("claude-haiku");
    const HttpRequest http = sentRequest(ClaudeRig::request(model));
    const Json body = Json::parse(http.body);
    CHECK(body["model"] == model);
    CHECK(body.contains("fallbacks") == hasFallback);
    CHECK(header(http, "anthropic-beta").has_value() == hasFallback);
}

TEST_CASE("Text that is not correct UTF-8 does not stop a request") {
    ModelRequest request = ClaudeRig::request();
    request.prompt = "pad \xFF";
    CHECK(Json::parse(sentRequest(request).body)["messages"][0]["content"] == "pad \xEF\xBF\xBD");
}

TEST_CASE("A schema that is not a JSON object gives an error and sends nothing") {
    ClaudeRig rig;
    ModelRequest request = ClaudeRig::request();
    request.schema = GENERATE("{", "[]", "3");
    const ModelAnswer answer = rig.provider.send(request, rig.token);
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, "schema"));
    CHECK(rig.requestCount() == 0);
}
