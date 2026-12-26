#include "companion_protocol.h"
#include "octet/core/Base64.h"
#include "octet/core/JsonReader.h"
#include <algorithm>
#include <array>
#include <memory>
#include <utility>

namespace octet::agent {
namespace {

constexpr std::size_t kMaxJsonDepth = 64;
constexpr const char* kVersionMessage =
    "The programs of GrooveLM have different versions. Update GrooveLM and GrooveLM Companion.";

// These names are part of the protocol, so they are separate from the names for the user.
constexpr std::array<std::pair<const char*, ConnectionState>, 5> kStates{{
    {"notConnected", ConnectionState::notConnected},
    {"notSignedIn", ConnectionState::notSignedIn},
    {"connected", ConnectionState::connected},
    {"rateLimited", ConnectionState::rateLimited},
    {"error", ConnectionState::error},
}};

constexpr std::array<std::pair<const char*, AudioInput>, 3> kAudioInputs{{
    {"none", AudioInput::none},
    {"unknown", AudioInput::unknown},
    {"supported", AudioInput::supported},
}};

/// The first name of the list if the value is not in it.
template <typename Names, typename Value> const char* nameOf(const Names& names, Value wanted) {
    for (const auto& [name, value] : names)
        if (value == wanted)
            return name;
    return names.front().first;
}

template <typename Value, std::size_t count>
std::optional<Value> valueOf(const std::array<std::pair<const char*, Value>, count>& names,
                             std::string_view text) {
    for (const auto& [name, value] : names)
        if (text == name)
            return value;
    return std::nullopt;
}

/// Not the data of a WAV file, but sufficient to find other content.
bool isWavFile(std::string_view bytes) {
    return bytes.size() >= 12 && bytes.starts_with("RIFF") && bytes.substr(8, 4) == "WAVE";
}

/// Reads the audio of a request (F5). Returns the problem, or an empty text.
std::string readClip(const Json& message, const char* unreadable, std::shared_ptr<const AudioClip>& clip) {
    const Json& value = member(message, "clip");
    if (value.is_null())
        return {};
    if (!value.is_string())
        return unreadable;
    const auto& text = value.get_ref<const std::string&>();
    if (text.size() > base64Size(kMaxClipBytes))
        return kTooLongMessage;
    auto bytes = decodeBase64(text);
    if (!bytes || !isWavFile(*bytes))
        return unreadable;
    if (bytes->size() > kMaxClipBytes)
        return kTooLongMessage;
    clip = std::make_shared<const AudioClip>(std::move(*bytes));
    return {};
}

/// Looks at the version first, because a different version can have different members.
std::string readMessage(std::string_view line, Json& message, const char* unreadable) {
    auto parsed = parseJson(line);
    if (!parsed || !parsed->is_object() || !member(*parsed, "protocol").is_number_integer())
        return unreadable;
    if (member(*parsed, "protocol") != kProtocolVersion)
        return kVersionMessage;
    message = std::move(*parsed);
    return {};
}

Json writeTool(const ToolReport& tool) {
    auto models = Json::array();
    for (const ModelChoice& model : tool.models)
        models.push_back(
            {{"id", model.id}, {"name", model.name}, {"audio", nameOf(kAudioInputs, model.audio)}});
    return {{"name", tool.name},
            {"installed", tool.isInstalled},
            {"state", nameOf(kStates, tool.status.state)},
            {"message", tool.status.message},
            {"models", std::move(models)}};
}

ToolReport readTool(const Json& value, ConnectionState state) {
    ToolReport tool;
    tool.name = readText(value, "name");
    tool.isInstalled = member(value, "installed") == true;
    tool.status = {state, readText(value, "message")};
    if (const Json& models = member(value, "models"); models.is_array())
        for (const Json& model : models)
            if (std::string id = readText(model, "id"); !id.empty()) {
                const auto audio = valueOf(kAudioInputs, readText(model, "audio")).value_or(AudioInput::none);
                // Nobody tested these models.
                tool.models.push_back({std::move(id), readText(model, "name"), false, false, audio});
            }
    return tool;
}

} // namespace

std::optional<Json> parseJson(std::string_view text) {
    return JsonReader::read(text, kMaxJsonDepth);
}

const Json& member(const Json& object, const char* key) {
    static const Json none;
    const auto found = object.is_object() ? object.find(key) : object.end();
    return found == object.end() ? none : *found;
}

std::string readText(const Json& object, const char* key) {
    const Json& value = member(object, key);
    return value.is_string() ? value.get<std::string>() : std::string();
}

std::string toLine(const Json& value) {
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string writeRequest(const Request& request) {
    Json message{{"protocol", kProtocolVersion}};
    if (request.kind == Request::Kind::status) {
        message["request"] = "status";
        message["look"] = request.isNewLook;
        message["check"] = request.isUserCheck;
    } else {
        message["request"] = "run";
        message["system"] = request.model.system;
        message["prompt"] = request.model.prompt;
        message["schema"] = request.model.schema;
        message["model"] = request.model.model;
        message["simple"] = request.model.isSimple;
        if (request.model.clip != nullptr)
            message["clip"] = encodeBase64(request.model.clip->wav);
    }
    return toLine(message) + '\n';
}

bool isTooLong(const Request& request, std::string_view line) {
    const std::size_t clipBytes = request.model.clip != nullptr ? request.model.clip->wav.size() : 0;
    return clipBytes > kMaxClipBytes || line.size() > kMaxTextBytes + base64Size(clipBytes);
}

std::string readRequest(std::string_view line, Request& request) {
    constexpr const char* unreadable =
        "The server for the agent tool received a request that it cannot read.";
    Json message;
    if (std::string problem = readMessage(line, message, unreadable); !problem.empty())
        return problem;
    const std::string kind = readText(message, "request");
    if (kind == "status") {
        request.kind = Request::Kind::status;
        request.isNewLook = member(message, "look") == true;
        request.isUserCheck = member(message, "check") == true;
        return {};
    }
    if (kind != "run" || !member(message, "prompt").is_string())
        return unreadable;
    request.kind = Request::Kind::run;
    request.model = {readText(message, "system"), readText(message, "prompt"), readText(message, "schema"),
                     readText(message, "model"), member(message, "simple") == true};
    if (std::string problem = readClip(message, unreadable, request.model.clip); !problem.empty())
        return problem;
    return isTooLong(request, line) ? kTooLongMessage : "";
}

std::string writeReply(const Reply& reply) {
    Json message{{"protocol", kProtocolVersion}};
    if (!reply.error.empty()) {
        message["error"] = reply.error;
    } else {
        message["tool"] = writeTool(reply.tool);
        message["answer"] = {
            {"text", reply.answer.text},
            {"error", reply.answer.error},
            {"model", reply.answer.model},
            {"usedAudio", reply.answer.usedAudio},
        };
    }
    return toLine(message) + '\n';
}

std::string readReply(std::string_view line, Reply& reply) {
    constexpr const char* unreadable = "GrooveLM cannot read the answer of the server for the agent tool. "
                                       "Update GrooveLM and GrooveLM Companion.";
    Json message;
    if (std::string problem = readMessage(line, message, unreadable); !problem.empty())
        return problem;
    if (std::string error = readText(message, "error"); !error.empty())
        return error;
    const Json& tool = member(message, "tool");
    const auto state = valueOf(kStates, readText(tool, "state"));
    if (!state)
        return unreadable;
    reply.tool = readTool(tool, *state);
    const Json& answer = member(message, "answer");
    reply.answer = {readText(answer, "text"), readText(answer, "error"), readText(answer, "model"), false,
                    member(answer, "usedAudio") == true};
    return {};
}

} // namespace octet::agent
