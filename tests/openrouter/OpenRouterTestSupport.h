// The bodies of OpenRouter that the tests use, and a provider with a fake transport. The field names and the
// error objects are from the documentation of OpenRouter.
#pragma once
#include "FakeTransport.h"
#include "octet/core/Base64.h"
#include "octet/openrouter/OpenRouterProvider.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace octet::test {

using Json = nlohmann::json;

inline const std::string kTestKey = "sk-or-v1-0123456789abcdef";
inline const std::string kOpus = "anthropic/claude-opus-5.6";
inline const std::string kSonnet = "anthropic/claude-sonnet-5.6";
inline const std::string kHaiku = "anthropic/claude-haiku-5.5";
inline const std::string kFable = "anthropic/claude-fable-5.2";
inline const std::string kDone = "data: [DONE]\n\n";
inline const std::string kProcessing = ": OPENROUTER PROCESSING\n\n";

inline std::string event(const Json& data) {
    return "data: " + data.dump() + "\n\n";
}
/// `finishReason` is null while the answer continues.
inline Json chunk(const Json& delta, const Json& finishReason = nullptr, const std::string& model = kOpus) {
    return {{"id", "gen-abc123"},
            {"object", "chat.completion.chunk"},
            {"created", 1234567890},
            {"model", model},
            {"provider", "Anthropic"},
            {"choices",
             {{{"index", 0},
               {"delta", delta},
               {"finish_reason", finishReason},
               {"native_finish_reason", finishReason}}}}};
}
inline std::string textChunk(const std::string& text) {
    return event(chunk({{"role", "assistant"}, {"content", text}}));
}
/// The last chunk of the answer, then the chunk with the usage, which repeats the finish reason.
inline std::string answerEnd(const std::string& finishReason) {
    const Json last = chunk({{"role", "assistant"}, {"content", ""}}, finishReason);
    Json usage = last;
    usage["usage"] = {{"prompt_tokens", 10339}, {"completion_tokens", 60}, {"total_tokens", 10399}};
    return event(last) + event(usage) + kDone;
}
inline std::string message(const std::string& text, const std::string& finishReason = "stop") {
    const std::size_t half = text.size() / 2;
    return kProcessing + textChunk(text.substr(0, half)) + textChunk(text.substr(half)) +
           answerEnd(finishReason);
}

inline Json errorObject(int code, const std::string& type = "", const std::string& text = "internal text") {
    Json error = {{"code", code}, {"message", text}};
    if (!type.empty())
        error["metadata"]["error_type"] = type;
    return {{"error", error}};
}
/// An error in the middle of the stream.
inline std::string errorChunk(int code, const std::string& type) {
    Json data = chunk({{"content", ""}}, "error");
    data.update(errorObject(code, type));
    return event(data);
}
inline FakeReply errorReply(int status, const std::string& type = "",
                            const std::string& text = "internal text") {
    return {status, errorObject(status, type, text).dump(), {}, {}, false};
}
inline FakeReply answerReply(const std::string& body) {
    return {200, body, {}, {}, false};
}

/// A part of the documented answer of GET /api/v1/key.
inline Json keyData() {
    return {{"label", "sk-or-v1-012...def"},
            {"is_management_key", false},
            {"limit", nullptr},
            {"limit_remaining", nullptr},
            {"budgets", Json::array()},
            {"effective_budget", nullptr},
            {"usage", 420.0},
            {"is_free_tier", false}};
}
inline FakeReply keyReply(const Json& data = keyData()) {
    return answerReply(Json{{"data", data}}.dump());
}

/// A model that can do the task.
inline Json listedModel(const std::string& id, const std::string& name) {
    return {
        {"id", id},
        {"name", name},
        {"context_length", 1000000},
        {"architecture",
         {{"input_modalities", {"text", "image"}}, {"output_modalities", {"text"}}, {"tokenizer", "Other"}}},
        {"top_provider", {{"context_length", 1000000}, {"max_completion_tokens", 128000}}},
        {"supported_parameters",
         {"max_tokens", "reasoning", "reasoning_effort", "response_format", "structured_outputs"}},
        {"reasoning", {{"mandatory", false}, {"supported_efforts", {"high", "medium", "low"}}}}};
}
/// The same, but it also accepts audio (F5).
inline Json hearingModel(const std::string& id = "google/gemini-4-neon") {
    Json model = listedModel(id, "Hearing");
    model["architecture"]["input_modalities"] = {"text", "image", "audio"};
    return model;
}
inline FakeReply listReply(const std::vector<Json>& models) {
    return answerReply(Json{{"data", models}, {"total_count", models.size()}}.dump());
}

/// The digits of its base64 text are easy to find.
inline const std::string kClipBytes = "RIFF" + std::string(600, '\0') + "\xFF\xFE";

struct OpenRouterRig {
    using Clock = OpenRouterProvider::Clock;

    std::shared_ptr<FakeTransport> transport = std::make_shared<FakeTransport>();
    std::atomic<Clock::duration> time{Clock::duration::zero()};
    ApiKey key{kTestKey, {}}; // change it only while no request runs
    OpenRouterProvider provider{transport, [this] { return key; },
                                [this] { return Clock::time_point(time.load()); }};
    CancelToken token;

    static ModelRequest request(const std::string& model = "") {
        ModelRequest request;
        request.system = "The rules.";
        request.prompt = "A warm pad.";
        request.schema = R"({"type":"object",
                             "properties":{"title":{"type":"string"},"code":{"type":"string"}}})";
        request.model = model;
        return request;
    }
    static ModelRequest requestWithClip(const std::string& model = "google/gemini-4-neon") {
        ModelRequest request = OpenRouterRig::request(model);
        request.clip = std::make_shared<const AudioClip>(kClipBytes);
        return request;
    }
    ModelAnswer send(const std::string& model = "") { return provider.send(request(model), token); }
    ModelAnswer send(FakeReply reply, const std::string& model = "") {
        transport->add(std::move(reply));
        return send(model);
    }
    /// Without a list, the provider asks for one, and the fake transport refuses it.
    ConnectionStatus refresh(FakeReply keyAnswer = keyReply()) {
        transport->add(std::move(keyAnswer));
        provider.refresh(token);
        return provider.status();
    }
    ConnectionStatus refreshWithList(const std::vector<Json>& models) {
        transport->add(keyReply());
        transport->add(listReply(models));
        provider.refresh(token);
        return provider.status();
    }
    /// The models after the tested ones.
    std::vector<ModelChoice> otherModels() const {
        std::vector<ModelChoice> models = provider.models();
        models.erase(models.begin(), models.begin() + 4);
        return models;
    }
    ConnectionState state() const { return provider.status().state; }
    std::size_t requestCount() const { return transport->requests().size(); }
};

inline bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

} // namespace octet::test
