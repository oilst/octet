#include "OpenRouterTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <set>

using namespace octet;
using namespace octet::test;

namespace {

HttpRequest sentRequest(OpenRouterRig& rig, const ModelRequest& request) {
    rig.transport->add(answerReply(message("{}")));
    CHECK(rig.provider.send(request, rig.token).text == "{}");
    return rig.transport->requests().back();
}

Json sentBody(const ModelRequest& request) {
    OpenRouterRig rig;
    return Json::parse(sentRequest(rig, request).body);
}

} // namespace

TEST_CASE("The provider names itself and its tested models, and the first model is the default") {
    OpenRouterRig rig;
    CHECK(rig.provider.id() == "openrouter");
    CHECK(rig.provider.name() == "OpenRouter");
    const std::vector<ModelChoice> expected = {{kOpus, "Claude Opus 5.6"},
                                               {kSonnet, "Claude Sonnet 5.6"},
                                               {kHaiku, "Claude Haiku 5.5"},
                                               {kFable, "Claude Fable 5.2"}};
    CHECK(rig.provider.models() == expected);
    CHECK(rig.provider.models().front().isTested);
    CHECK(rig.requestCount() == 0);
}

TEST_CASE("A request has the headers and the body of the chat completions API") {
    OpenRouterRig rig;
    const HttpRequest http = sentRequest(rig, OpenRouterRig::request());
    CHECK(http.method == "POST");
    CHECK(http.url == "https://openrouter.ai/api/v1/chat/completions");
    CHECK_FALSE(contains(http.body, kTestKey));
    // No header names the app or the user.
    const std::vector<std::pair<std::string, std::string>> headers = {{"Authorization", "Bearer " + kTestKey},
                                                                      {"Content-Type", "application/json"}};
    CHECK(http.headers == headers);

    const Json expected = Json::parse(R"({
        "model": "anthropic/claude-opus-5.6",
        "max_tokens": 32000,
        "stream": true,
        "provider": {"data_collection": "deny", "require_parameters": true},
        "reasoning": {"effort": "medium"},
        "messages": [
            {"role": "system", "content": [
                {"type": "text", "text": "The rules.", "cache_control": {"type": "ephemeral"}}]},
            {"role": "user", "content": "A warm pad."}
        ],
        "response_format": {"type": "json_schema", "json_schema": {
            "name": "answer",
            "strict": true,
            "schema": {
                "type": "object",
                "properties": {"title": {"type": "string"}, "code": {"type": "string"}}
            }
        }}
    })");
    CHECK(Json::parse(http.body) == expected);
}

TEST_CASE("Each request has the data rule") {
    const std::string model =
        GENERATE(as<std::string>{}, "", kSonnet, kHaiku, "openai/gpt-6-sol", "a-model-of-the-future");
    ModelRequest request = OpenRouterRig::request(model);
    request.isSimple = GENERATE(true, false);
    if (GENERATE(true, false)) {
        request.system.clear();
        request.schema.clear();
    }
    const Json rule = {{"data_collection", "deny"}, {"require_parameters", true}};
    CHECK(sentBody(request)["provider"] == rule);
}

TEST_CASE("The schema keeps the order of its properties") {
    OpenRouterRig rig;
    const std::string body = sentRequest(rig, OpenRouterRig::request()).body;
    CHECK(body.find("\"title\"") < body.find("\"code\""));
}

TEST_CASE("A simple request has a low effort and goes to Haiku") {
    ModelRequest request = OpenRouterRig::request(GENERATE(kFable, std::string("openai/gpt-6-sol")));
    request.isSimple = true;
    const Json body = sentBody(request);
    CHECK(body["reasoning"]["effort"] == "low");
    CHECK(body["model"] == kHaiku);
}

TEST_CASE("Empty optional texts are not in the body") {
    ModelRequest request = OpenRouterRig::request();
    request.system.clear();
    request.schema.clear();
    const Json body = sentBody(request);
    CHECK_FALSE(body.contains("response_format"));
    REQUIRE(body["messages"].size() == 1);
    CHECK(body["messages"][0]["role"] == "user");
}

TEST_CASE("The body has no parameter that excludes companies without need") {
    // Few companies know max_completion_tokens, and some models do not accept a temperature.
    const std::set<std::string> allowed = {"model",    "max_tokens", "stream",         "provider",
                                           "messages", "reasoning",  "response_format"};
    const Json body =
        sentBody(OpenRouterRig::request(GENERATE(as<std::string>{}, "", kHaiku, "openai/gpt-6-sol")));
    for (const auto& item : body.items())
        CHECK(allowed.count(item.key()) == 1);
}

TEST_CASE("Only the models that need a mark for the cache get one") {
    const auto [model, hasMark] = GENERATE(table<std::string, bool>({{kOpus, true},
                                                                     {kHaiku, true},
                                                                     {"anthropic/claude-opus-5", true},
                                                                     {"qwen/qwen3-coder-plus", true},
                                                                     {"qwen/qwen3.5-plus-02-15", false},
                                                                     {"openai/gpt-6-sol", false},
                                                                     {"google/gemini-4-neon", false}}));
    CAPTURE(model);
    const Json body = sentBody(OpenRouterRig::request(model));
    const Json& block = body["messages"][0]["content"][0];
    CHECK(block["text"] == "The rules.");
    CHECK(block.contains("cache_control") == hasMark);
}

TEST_CASE("Only a model with the medium effort gets it") {
    OpenRouterRig rig;
    Json medium = listedModel("a/medium", "Medium");
    Json high = listedModel("a/high", "High");
    high["reasoning"]["supported_efforts"] = {"max", "high", "low"};
    Json tokens = listedModel("a/tokens", "Tokens"); // it thinks, but has no list of efforts
    tokens["reasoning"] = {{"mandatory", false}};
    Json none = listedModel("a/none", "None");
    none.erase("reasoning");
    Json parameter = listedModel("a/parameter", "Parameter");
    parameter["supported_parameters"] = {"max_tokens", "response_format", "structured_outputs"};

    // Before the list arrives, the program does not know the model.
    CHECK_FALSE(Json::parse(sentRequest(rig, OpenRouterRig::request("a/medium")).body).contains("reasoning"));
    rig.refreshWithList({medium, high, tokens, none, parameter});
    REQUIRE(rig.otherModels().size() == 5);
    const auto [model, hasEffort] = GENERATE(table<std::string, bool>({{"a/medium", true},
                                                                       {"a/high", false},
                                                                       {"a/tokens", false},
                                                                       {"a/none", false},
                                                                       {"a/parameter", false},
                                                                       {"a/unknown", false},
                                                                       {kSonnet, true}}));
    CAPTURE(model);
    const Json body = Json::parse(sentRequest(rig, OpenRouterRig::request(model)).body);
    CHECK(body.contains("reasoning") == hasEffort);
    if (hasEffort)
        CHECK(body["reasoning"] == Json{{"effort", "medium"}});
}

TEST_CASE("Text that is not correct UTF-8 does not stop a request") {
    ModelRequest request = OpenRouterRig::request();
    request.prompt = "pad \xFF";
    CHECK(sentBody(request)["messages"][1]["content"] == "pad \xEF\xBF\xBD");
}

TEST_CASE("A schema that is not a JSON object gives an error and sends nothing") {
    OpenRouterRig rig;
    ModelRequest request = OpenRouterRig::request();
    request.schema = GENERATE("{", "[]", "3");
    const ModelAnswer answer = rig.provider.send(request, rig.token);
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, "schema"));
    CHECK(rig.requestCount() == 0);
}

TEST_CASE("A model that hears audio gets the clip after the prompt with the note (F5)") {
    OpenRouterRig rig;
    rig.refreshWithList({hearingModel()});
    rig.transport->add(answerReply(message("{}")));
    const ModelAnswer answer = rig.provider.send(OpenRouterRig::requestWithClip(), rig.token);
    CHECK(answer.text == "{}");
    CHECK(answer.usedAudio);
    const Json body = Json::parse(rig.transport->requests().back().body);
    const Json expected = Json::array(
        {{{"type", "text"},
          {"text", "A warm pad.\n\nThe clip is attached as audio. Listen to it. If it does not agree with a "
                   "measured value, trust the value only if its confidence is high."}},
         {{"type", "input_audio"},
           {"input_audio", {{"data", encodeBase64(kClipBytes)}, {"format", "wav"}}}}});
    CHECK(body["messages"][1] == Json{{"role", "user"}, {"content", expected}});
    // The rest is as in each other request.
    Json without = body;
    without["messages"][1]["content"] = "A warm pad.";
    CHECK(without == Json::parse(sentRequest(rig, OpenRouterRig::request("google/gemini-4-neon")).body));
}

TEST_CASE("A model that is not known to hear audio gets only the text (F5)") {
    OpenRouterRig rig;
    if (GENERATE(true, false))
        rig.refreshWithList({listedModel("google/gemini-4-neon", "Neon"), hearingModel("a/other")});
    ModelRequest request = OpenRouterRig::requestWithClip(GENERATE(as<std::string>{}, "google/gemini-4-neon",
                                                                   kOpus, "", "a/unknown"));
    rig.transport->add(answerReply(message("{}")));
    const ModelAnswer answer = rig.provider.send(request, rig.token);
    CHECK(answer.text == "{}");
    CHECK_FALSE(answer.usedAudio);
    CHECK(Json::parse(rig.transport->requests().back().body)["messages"][1]["content"] == "A warm pad.");
}

TEST_CASE("A simple request never has audio, because it goes to Haiku (F5)") {
    OpenRouterRig rig;
    rig.refreshWithList({hearingModel()});
    ModelRequest request = OpenRouterRig::requestWithClip();
    request.isSimple = true;
    rig.transport->add(answerReply(message("{}")));
    CHECK_FALSE(rig.provider.send(request, rig.token).usedAudio);
    CHECK_FALSE(contains(rig.transport->requests().back().body, "input_audio"));
}

TEST_CASE("A clip of 30 seconds goes out completely (F5)") {
    OpenRouterRig rig;
    rig.refreshWithList({hearingModel()});
    std::string wav = "RIFF";
    for (std::size_t i = 0; wav.size() < 2'646'044; ++i)
        wav += static_cast<char>(i * 7 % 256);
    ModelRequest request = OpenRouterRig::requestWithClip();
    request.clip = std::make_shared<const AudioClip>(wav);
    rig.transport->add(answerReply(message("{}")));
    CHECK(rig.provider.send(request, rig.token).usedAudio);
    const Json body = Json::parse(rig.transport->requests().back().body);
    const std::string data = body["messages"][1]["content"][1]["input_audio"]["data"];
    CHECK((decodeBase64(data) == wav)); // with brackets, so that a failure does not print the clip
}
