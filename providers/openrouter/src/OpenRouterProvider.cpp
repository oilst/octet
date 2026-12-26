#include "octet/openrouter/OpenRouterProvider.h"
#include "answer_stream.h"
#include "api_error.h"
#include "octet/core/Base64.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <iterator>
#include <set>
#include <utility>

namespace octet {
namespace {

using openrouter::AnswerStream;
using Json = nlohmann::json;
using OrderedJson = nlohmann::ordered_json; // keeps the order of the properties in the schema

constexpr const char* kAnswerUrl = "https://openrouter.ai/api/v1/chat/completions";
constexpr const char* kKeyUrl = "https://openrouter.ai/api/v1/key";
constexpr const char* kModelsUrl = "https://openrouter.ai/api/v1/models";
constexpr const char* kSimpleModel = "anthropic/claude-haiku-5.5";
constexpr int kMaxTokens = 32000;
// The answer, the instructions with the reference text, and the request with a previous answer.
constexpr int kMinContextTokens = 80000;
constexpr auto kListLifetime = std::chrono::hours(1);
/// Some models send one chunk of more than 300 bytes for each token, also for their thoughts.
constexpr std::size_t kMaxAnswerBytes = 32'000'000;
constexpr std::size_t kMaxNameLength = 80;
constexpr std::size_t kMaxFinishReasonLength = 40;

/// All companies that offer these models support the effort "low" and "medium".
const std::vector<ModelChoice>& testedModels() {
    static const std::vector<ModelChoice> models = {{"anthropic/claude-opus-5.6", "Claude Opus 5.6"},
                                                    {"anthropic/claude-sonnet-5.6", "Claude Sonnet 5.6"},
                                                    {kSimpleModel, "Claude Haiku 5.5"},
                                                    {"anthropic/claude-fable-5.2", "Claude Fable 5.2"}};
    return models;
}

bool isTested(const std::string& model) {
    return std::any_of(testedModels().begin(), testedModels().end(),
                       [&](const ModelChoice& tested) { return tested.id == model; });
}

// --- requests ---

/// It has no HTTP-Referer and no title of the app: they are optional, and only for rankings of OpenRouter.
HttpRequest makeRequest(std::string method, std::string url, const std::string& key) {
    HttpRequest request;
    request.method = std::move(method);
    request.url = std::move(url);
    request.headers = {{"Authorization", "Bearer " + key}};
    return request;
}

/// These models keep the instructions in a cache only if the request marks them. Most other models use a
/// cache without a mark.
bool needsCacheMark(const std::string& model) {
    constexpr std::array<std::string_view, 6> others = {"deepseek/deepseek-v3.2", "qwen/qwen3-max",
                                                        "qwen/qwen-plus",         "qwen/qwen3.6-plus",
                                                        "qwen/qwen3-coder-plus",  "qwen/qwen3-coder-flash"};
    return model.starts_with("anthropic/") || std::find(others.begin(), others.end(), model) != others.end();
}

/// `clip` is null if the model gets no audio (F5).
OrderedJson makeUserContent(const std::string& prompt, const AudioClip* clip) {
    if (clip == nullptr)
        return prompt;
    OrderedJson audio = {{"format", "wav"}};
    audio["data"] = encodeBase64(clip->wav);
    OrderedJson audioBlock = {{"type", "input_audio"}};
    audioBlock["input_audio"] = std::move(audio);
    OrderedJson content = OrderedJson::array();
    content.push_back({{"type", "text"}, {"text", prompt + "\n\n" + std::string(attachedClipNote())}});
    content.push_back(std::move(audioBlock));
    return content;
}

OrderedJson makeMessages(const ModelRequest& request, const std::string& model, const AudioClip* clip) {
    OrderedJson messages = OrderedJson::array();
    if (!request.system.empty()) {
        OrderedJson block = {{"type", "text"}, {"text", request.system}};
        if (needsCacheMark(model))
            block["cache_control"] = {{"type", "ephemeral"}};
        messages.push_back({{"role", "system"}, {"content", OrderedJson::array({std::move(block)})}});
    }
    OrderedJson message = {{"role", "user"}};
    message["content"] = makeUserContent(request.prompt, clip);
    messages.push_back(std::move(message));
    return messages;
}

/// Empty if the schema is not a JSON object.
std::string makeBody(const ModelRequest& request, const std::string& model, bool hasEffort,
                     const AudioClip* clip) {
    OrderedJson body = {{"model", model}, {"max_tokens", kMaxTokens}, {"stream", true}};
    // The owner decided the data rule: always, without a switch. The other rule excludes the companies that
    // ignore the schema. It also excludes them for each other parameter that they do not know.
    body["provider"] = {{"data_collection", "deny"}, {"require_parameters", true}};
    if (hasEffort)
        body["reasoning"]["effort"] = request.isSimple ? "low" : "medium";
    body["messages"] = makeMessages(request, model, clip);
    if (!request.schema.empty()) {
        OrderedJson schema = OrderedJson::parse(request.schema, nullptr, false);
        if (!schema.is_object())
            return {};
        body["response_format"] = {
            {"type", "json_schema"},
            {"json_schema", {{"name", "answer"}, {"strict", true}, {"schema", std::move(schema)}}}};
    }
    return body.dump(-1, ' ', false, OrderedJson::error_handler_t::replace);
}

// --- problems of an answer ---

/// The parts of a request that decide the text of a failure. `model` is empty if it was not for a model.
struct Sent {
    std::string model;
    bool hasClip = false;
};

RequestFailure apiFailure(const HttpResponse& response, openrouter::ApiError error, const Sent& sent,
                          const std::string& key) {
    error.message = withoutKey(std::move(error.message), key);
    if (sent.hasClip) // the text can repeat a part of the request
        error.message = withoutBase64(error.message);
    return openrouter::describeError(response, error, sent.model, sent.hasClip);
}

/// The problems that a request to a model and a refresh have in common.
std::optional<RequestFailure> findFailure(const HttpReply& reply, const Sent& sent, const std::string& key) {
    if (reply.isTooLarge)
        return connectionFailure("The answer of OpenRouter is too large. Try again.");
    if (reply.response.status == 0)
        return connectionFailure(reply.response.error.empty()
                                     ? "There is no connection to OpenRouter. Check your network."
                                     : withoutKey(reply.response.error, key));
    // OpenRouter sends the status before the model starts, so an error can also have the status 200.
    const Json body = Json::parse(reply.bodyStart, nullptr, false);
    if (reply.response.status != 200 || !member(body, "error").is_null())
        return apiFailure(reply.response, openrouter::readApiError(body), sent, key);
    return std::nullopt;
}

std::optional<RequestFailure> findFailure(const HttpReply& reply, const AnswerStream& stream, const Sent& sent,
                                          const std::string& key) {
    std::optional<RequestFailure> failure = findFailure(reply, sent, key);
    if (!failure && stream.error())
        failure = apiFailure(reply.response, *stream.error(), sent, key);
    if (failure) {
        failure->canTryAgain = failure->canTryAgain && stream.text().empty();
        return failure;
    }
    const std::string& reason = stream.finishReason();
    if (stream.hasRefusal() || reason == "content_filter")
        return requestFailure(openrouter::describeRefusal());
    if (reason.empty())
        return connectionFailure(
            "The connection to OpenRouter stopped before the end of the answer. Try again.");
    if (reason == "length")
        return requestFailure(openrouter::describeCutAnswer());
    if (reason != "stop")
        return requestFailure("The model stopped before the end of the answer. Reason: " +
                              cutText(reason, kMaxFinishReasonLength) + ".");
    if (stream.text().empty()) // OpenRouter recommends a second try, because the model can be in its start
        return requestFailure("The model sent an empty answer. Try again.", true);
    return std::nullopt;
}

/// What the data of a correct key tells about the next request.
ConnectionStatus readKeyData(const Json& data) {
    if (!data.is_object())
        return {ConnectionState::error,
                "OpenRouter gave an answer that GrooveLM cannot read. Try again later."};
    if (member(data, "is_management_key") == true)
        return {ConnectionState::notSignedIn,
                "This key is a management key of OpenRouter. It cannot send requests to a model. Create a "
                "normal key at openrouter.ai/keys, and enter it in the model settings."};
    const Json& remaining = member(member(data, "effective_budget"), "remaining_usd");
    if (remaining.is_number() && remaining <= 0)
        return {ConnectionState::error, openrouter::describeSpentBudget()};
    return {ConnectionState::connected, {}};
}

// --- the list of the models ---

bool hasItem(const Json& list, const char* item) {
    return list.is_array() && std::find(list.begin(), list.end(), Json(item)) != list.end();
}

/// A limit that is not known does not exclude the model.
bool isBelow(const Json& limit, int minimum) {
    return limit.is_number() && limit < minimum;
}

/// The user wants all models of this family without "Show all", also the ids for "the latest version".
bool isGemini(std::string_view id) {
    return id.starts_with("google/gemini") || id.starts_with("~google/gemini");
}

/// True if the model can write a track with the body of makeBody().
bool canDoTask(const Json& model) {
    const Json& architecture = member(model, "architecture");
    const Json& parameters = member(model, "supported_parameters");
    // Other models of the list also make pictures or audio.
    const bool writesOnlyText = member(architecture, "output_modalities") == Json::array({"text"});
    // A router selects a different model for each request. An id for "the latest version" is also one.
    const std::string id = readText(member(model, "id"));
    const bool isRouter = member(architecture, "tokenizer") == "Router" && !isGemini(id);
    // The answer comes hours later.
    const bool isBatch = id.ends_with(":batch");
    // OpenRouter uses only companies that permit an answer of max_tokens and each parameter of the body.
    const bool isTooSmall =
        isBelow(member(member(model, "top_provider"), "max_completion_tokens"), kMaxTokens) ||
        isBelow(member(model, "context_length"), kMinContextTokens);
    return writesOnlyText && !isRouter && !isBatch && !isTooSmall &&
           hasItem(parameters, "structured_outputs") && hasItem(parameters, "response_format") &&
           hasItem(parameters, "max_tokens");
}

/// F5. A list without this fact is a "no", because the clip must not go to a model that cannot hear it.
AudioInput audioInput(const Json& model) {
    return hasItem(member(member(model, "architecture"), "input_modalities"), "audio") ? AudioInput::supported
                                                                                       : AudioInput::none;
}

bool hasMediumEffort(const Json& model) {
    return hasItem(member(model, "supported_parameters"), "reasoning") &&
           hasItem(member(member(model, "reasoning"), "supported_efforts"), "medium");
}

std::string lowerCase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

bool isBefore(const ModelChoice& a, const ModelChoice& b) {
    return std::pair(lowerCase(a.name), a.id) < std::pair(lowerCase(b.name), b.id);
}

} // namespace

OpenRouterProvider::OpenRouterProvider(std::shared_ptr<HttpTransport> transport,
                                       std::function<ApiKey()> readKey,
                                       std::function<Clock::time_point()> now)
    : ApiProvider(std::move(transport), std::move(readKey), "OpenRouter", now), now_(std::move(now)) {}

std::vector<ModelChoice> OpenRouterProvider::models() const {
    std::vector<ModelChoice> models = testedModels();
    const std::lock_guard lock(listMutex_);
    std::transform(otherModels_.begin(), otherModels_.end(), std::back_inserter(models),
                   [](const OtherModel& model) { return model.choice; });
    return models;
}

std::string OpenRouterProvider::simpleModel() const {
    return kSimpleModel;
}

ConnectionStatus OpenRouterProvider::look(const std::string& key, CancelToken& token) {
    const HttpReply reply =
        transmit(transport(), makeRequest("GET", kKeyUrl, key), token, [](std::string_view) {});
    if (auto failure = findFailure(reply, {}, key))
        return std::move(failure->status);
    return readKeyData(member(Json::parse(reply.bodyStart, nullptr, false), "data"));
}

void OpenRouterProvider::lookFurther(const std::string& key, CancelToken& token) {
    {
        const std::lock_guard lock(listMutex_);
        if (isLoadingList_ || (listTime_ && now_() - *listTime_ < kListLifetime))
            return;
        isLoadingList_ = true;
    }
    std::vector<OtherModel> models = loadModels(key, token);
    const std::lock_guard lock(listMutex_);
    isLoadingList_ = false;
    if (models.empty()) // keep the old list, and try again at the next refresh
        return;
    otherModels_ = std::move(models);
    listTime_ = now_();
}

std::vector<OpenRouterProvider::OtherModel> OpenRouterProvider::loadModels(const std::string& key,
                                                                           CancelToken& token) const {
    try {
        std::string body;
        const HttpReply reply = transmit(transport(), makeRequest("GET", kModelsUrl, key), token,
                                         [&](std::string_view piece) { body += piece; });
        if (reply.isTooLarge || reply.response.status != 200)
            return {};
        const Json list = Json::parse(body, nullptr, false);
        const Json& data = member(list, "data");
        if (!data.is_array())
            return {};
        std::vector<OtherModel> models;
        std::set<std::string> ids;
        for (const Json& item : data) {
            const std::string id = readText(member(item, "id"));
            if (id.empty() || isTested(id) || !canDoTask(item) || !ids.insert(id).second)
                continue;
            const std::string name = cutText(readText(member(item, "name")), kMaxNameLength);
            models.push_back({{id, name.empty() ? id : name, false, isGemini(id), audioInput(item)},
                              hasMediumEffort(item)});
        }
        std::sort(models.begin(), models.end(),
                  [](const OtherModel& a, const OtherModel& b) { return isBefore(a.choice, b.choice); });
        return models;
    } catch (...) { // there is not sufficient memory
        return {};
    }
}

/// Without the list, only the tested models are sure. The others then use their own effort.
bool OpenRouterProvider::canSendEffort(const std::string& model) const {
    if (isTested(model))
        return true;
    const std::lock_guard lock(listMutex_);
    return std::any_of(otherModels_.begin(), otherModels_.end(), [&](const OtherModel& other) {
        return other.choice.id == model && other.hasMediumEffort;
    });
}

bool OpenRouterProvider::canHear(const std::string& model) const {
    const std::lock_guard lock(listMutex_);
    return std::any_of(otherModels_.begin(), otherModels_.end(), [&](const OtherModel& other) {
        return other.choice.id == model && other.choice.audio == AudioInput::supported;
    });
}

ApiProvider::Result OpenRouterProvider::ask(const ModelRequest& request, const std::string& model,
                                            const std::string& key, CancelToken& token) {
    HttpRequest http = makeRequest("POST", kAnswerUrl, key);
    http.headers.emplace_back("Content-Type", "application/json");
    const Sent sent{model, request.clip != nullptr && canHear(model)};
    http.body = makeBody(request, model, canSendEffort(model), sent.hasClip ? request.clip.get() : nullptr);
    if (http.body.empty())
        return {{{}, "GrooveLM cannot send the request, because its schema is not correct.", model},
                std::nullopt,
                {}};

    // One more try for a short problem of the service. With a clip, it would be a second upload that the user
    // does not see (F5).
    bool canRepeat = !sent.hasClip;
    bool isRepeated = false; // the first answer was empty, so the measurement must not count it as good
    for (;;) {
        AnswerStream stream;
        const HttpReply reply = transmit(
            transport(), http, token, [&](std::string_view piece) { stream.feed(piece); }, kMaxAnswerBytes);
        if (token.isCancelled())
            return {};
        auto failure = findFailure(reply, stream, sent, key);
        if (failure && failure->canTryAgain && std::exchange(canRepeat, false)) {
            isRepeated = failure->status.state == ConnectionState::connected;
            continue;
        }
        const std::string& author = stream.model().empty() ? model : stream.model();
        if (failure)
            return {{{}, std::move(failure->error), author, isRepeated},
                    std::move(failure->status),
                    failure->hold};
        return {{stream.text(), {}, author, isRepeated, sent.hasClip},
                ConnectionStatus{ConnectionState::connected, {}},
                {}};
    }
}

} // namespace octet
