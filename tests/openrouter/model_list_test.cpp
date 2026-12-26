#include "OpenRouterTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;

namespace {

std::vector<std::string> names(const std::vector<ModelChoice>& models) {
    std::vector<std::string> names;
    for (const ModelChoice& model : models)
        names.push_back(model.name);
    return names;
}

} // namespace

TEST_CASE("The other models come after the tested ones, sorted by name and not tested") {
    OpenRouterRig rig;
    rig.refreshWithList({listedModel("z-ai/glm-5.3:free", "Z.ai: GLM 5.3 (free)"),
                         listedModel(kSonnet, "Anthropic: Claude Sonnet 5.6"),
                         listedModel("openai/gpt-6-sol", "OpenAI: GPT-6 Sol"),
                         listedModel("inclusionai/ling-3.2-flash", "inclusionAI: Ling 3.2 Flash"),
                         listedModel("google/gemini-4-neon", "Google: Gemini 4 Neon"),
                         listedModel(kOpus, "Anthropic: Claude Opus 5.6"),
                         listedModel("openai/gpt-6-sol", "OpenAI: GPT-6 Sol")});
    const std::vector<ModelChoice> models = rig.provider.models();
    REQUIRE(models.size() == 8);
    CHECK(models[0] == ModelChoice{kOpus, "Claude Opus 5.6", true});
    CHECK(models[3] == ModelChoice{kFable, "Claude Fable 5.2", true});
    CHECK(models[4] == ModelChoice{"google/gemini-4-neon", "Google: Gemini 4 Neon", false, true});
    CHECK(models[5] == ModelChoice{"inclusionai/ling-3.2-flash", "inclusionAI: Ling 3.2 Flash", false});
    CHECK(models[6] == ModelChoice{"openai/gpt-6-sol", "OpenAI: GPT-6 Sol", false});
    CHECK(models[7] == ModelChoice{"z-ai/glm-5.3:free", "Z.ai: GLM 5.3 (free)", false});
}

TEST_CASE("A model that cannot write a track is not in the list") {
    Json model = listedModel("a/model", "Model");
    bool isInList = false;
    SECTION("it can do the task") {
        isInList = true;
    }
    SECTION("it has no structured answers") {
        model["supported_parameters"] = {"max_tokens", "response_format"};
    }
    SECTION("no company permits a limit for the length") {
        model["supported_parameters"] = {"max_completion_tokens", "response_format", "structured_outputs"};
    }
    SECTION("no company knows the parameter that has the schema") {
        model["supported_parameters"] = {"max_tokens", "structured_outputs"};
    }
    SECTION("it makes pictures") {
        model["architecture"]["output_modalities"] = {"image"};
    }
    SECTION("it makes text and pictures") {
        model["architecture"]["output_modalities"] = {"image", "text"};
    }
    SECTION("it answers later") {
        model["id"] = "a/model:batch";
    }
    SECTION("it is a router") {
        model["architecture"]["tokenizer"] = "Router";
    }
    SECTION("its answers are too short") {
        model["top_provider"]["max_completion_tokens"] = 31999;
    }
    SECTION("its answers are just long enough") {
        model["top_provider"]["max_completion_tokens"] = 32000;
        isInList = true;
    }
    SECTION("the length of its answers is not known") {
        model["top_provider"]["max_completion_tokens"] = nullptr;
        isInList = true;
    }
    SECTION("it cannot read the reference text") {
        model["context_length"] = 79999;
    }
    SECTION("it has no id") {
        model.erase("id");
    }
    SECTION("it is not an object") {
        model = "text";
    }
    OpenRouterRig rig;
    CHECK(rig.refreshWithList({model, listedModel("a/other", "Other")}).state == ConnectionState::connected);
    CHECK(rig.otherModels().size() == (isInList ? 2 : 1));
}

TEST_CASE("Each Gemini model that can write a track is in the short list, but nobody tested it") {
    Json latest = listedModel("~google/gemini-pro-latest", "Google: Gemini Pro Latest");
    latest["architecture"]["tokenizer"] = "Router";
    Json otherLatest = listedModel("~openai/gpt-latest", "OpenAI: GPT Latest");
    otherLatest["architecture"]["tokenizer"] = "Router";
    Json picture = listedModel("google/gemini-3-pro-image", "Google: Nano Banana Pro");
    picture["architecture"]["output_modalities"] = {"image", "text"};
    OpenRouterRig rig;
    rig.refreshWithList({latest, otherLatest, picture,
                         listedModel("google/gemini-4-carbon", "Google: Gemini 4 Carbon"),
                         listedModel("google/gemini-4-carbon:batch", "Google: Gemini 4 Carbon (batch)"),
                         listedModel("google/gemma-5", "Google: Gemma 5")});
    CHECK(rig.otherModels() ==
          std::vector<ModelChoice>{{"google/gemini-4-carbon", "Google: Gemini 4 Carbon", false, true},
                                   {"~google/gemini-pro-latest", "Google: Gemini Pro Latest", false, true},
                                   {"google/gemma-5", "Google: Gemma 5", false, false}});
}

TEST_CASE("A model without a name has its id as the name, and a long name is cut") {
    Json unnamed = listedModel("a/unnamed", "");
    OpenRouterRig rig;
    rig.refreshWithList({unnamed, listedModel("b/long", std::string(500, 'b'))});
    CHECK(names(rig.otherModels()) == std::vector<std::string>{"a/unnamed", std::string(80, 'b')});
}

TEST_CASE("The provider gets the list one time per hour at most") {
    OpenRouterRig rig;
    rig.refreshWithList({listedModel("a/first", "First")});
    CHECK(rig.requestCount() == 2);
    rig.time = std::chrono::minutes(59);
    rig.provider.forgetKey(); // the list does not depend on the key
    rig.refresh();
    CHECK(rig.requestCount() == 3);
    CHECK(names(rig.otherModels()) == std::vector<std::string>{"First"});
    rig.time = std::chrono::minutes(60);
    rig.refreshWithList({listedModel("a/second", "Second")});
    CHECK(rig.requestCount() == 5);
    CHECK(names(rig.otherModels()) == std::vector<std::string>{"Second"});
}

TEST_CASE("A failure of the list does not change the connection or the old list") {
    OpenRouterRig rig;
    const bool hasOldList = GENERATE(true, false);
    if (hasOldList)
        rig.refreshWithList({listedModel("a/first", "First")});
    rig.time = std::chrono::hours(2);
    const FakeReply reply =
        GENERATE(errorReply(500), errorReply(401), FakeReply{0, {}, {}, "There is no network.", false},
                 answerReply("<html>"), answerReply("{}"), answerReply(R"({"data":{"id":"a/b"}})"),
                 answerReply(R"({"data":[]})"), answerReply("{\"data\":[]}" + std::string(5'000'000, ' ')));
    rig.transport->add(keyReply());
    rig.transport->add(reply);
    rig.provider.refresh(rig.token);
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::connected, {}});
    CHECK(rig.otherModels().size() == (hasOldList ? 1 : 0));
    // The next refresh tries again.
    rig.refreshWithList({listedModel("a/second", "Second")});
    CHECK(names(rig.otherModels()) == std::vector<std::string>{"Second"});
}

TEST_CASE("The list can be cut at any byte") {
    OpenRouterRig rig;
    rig.transport->setPieceSize(GENERATE(1u, 2u, 3u, 7u, 64u));
    rig.refreshWithList({listedModel("a/b", "P\xC3\xA4"
                                            "d")});
    CHECK(names(rig.otherModels()) == std::vector<std::string>{"P\xC3\xA4"
                                                               "d"});
}

TEST_CASE("The list tells which models hear audio, and the tested ones do not (F5)") {
    Json unknown = listedModel("a/unknown", "Unknown");
    unknown["architecture"].erase("input_modalities");
    Json wrong = listedModel("a/wrong", "Wrong");
    wrong["architecture"]["input_modalities"] = "audio";
    Json claude = hearingModel(kOpus); // the program knows the tested models
    OpenRouterRig rig;
    rig.refreshWithList({hearingModel(), listedModel("a/deaf", "Deaf"), unknown, wrong, claude});
    REQUIRE(rig.provider.models().size() == 8);
    for (const ModelChoice& model : rig.provider.models()) {
        CAPTURE(model.id);
        CHECK(model.audio ==
              (model.id == "google/gemini-4-neon" ? AudioInput::supported : AudioInput::none));
    }
}
