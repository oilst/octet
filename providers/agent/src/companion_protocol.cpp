#include "companion_protocol.h"
#include <array>
#include <utility>

namespace octet::agent {
namespace {

constexpr int kMaxJsonDepth = 64;
constexpr const char* kVersionMessage =
    "The programs of Octet have different versions. Update Octet and Octet Companion.";

// These names are part of the protocol, so they are separate from the names for the user.
constexpr std::array<std::pair<const char*, ConnectionState>, 5> kStates{{
    {"notConnected", ConnectionState::notConnected},
    {"notSignedIn", ConnectionState::notSignedIn},
    {"connected", ConnectionState::connected},
    {"rateLimited", ConnectionState::rateLimited},
    {"error", ConnectionState::error},
}};

const char* stateName(ConnectionState state) {
    for (const auto& [name, value] : kStates)
        if (value == state)
            return name;
    return "error";
}

std::optional<ConnectionState> readState(const Json& tool) {
    const std::string text = readText(tool, "state");
    for (const auto& [name, value] : kStates)
        if (text == name)
            return value;
    return std::nullopt;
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
        models.push_back({{"id", model.id}, {"name", model.name}});
    return {{"name", tool.name},
            {"installed", tool.isInstalled},
            {"state", stateName(tool.status.state)},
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
            if (std::string id = readText(model, "id"); !id.empty())
                tool.models.push_back({std::move(id), readText(model, "name"), false}); // nobody tested them
    return tool;
}

} // namespace

std::optional<Json> parseJson(std::string_view text) {
    const auto keep = [](int depth, Json::parse_event_t, const Json&) { return depth <= kMaxJsonDepth; };
    Json value = Json::parse(text, keep, false);
    if (value.is_discarded())
        return std::nullopt;
    return value;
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
    }
    return toLine(message) + '\n';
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
    return {};
}

std::string writeReply(const Reply& reply) {
    Json message{{"protocol", kProtocolVersion}};
    if (!reply.error.empty()) {
        message["error"] = reply.error;
    } else {
        message["tool"] = writeTool(reply.tool);
        message["answer"] = {
            {"text", reply.answer.text}, {"error", reply.answer.error}, {"model", reply.answer.model}};
    }
    return toLine(message) + '\n';
}

std::string readReply(std::string_view line, Reply& reply) {
    constexpr const char* unreadable =
        "Octet cannot read the answer of the server for the agent tool. Update Octet and Octet Companion.";
    Json message;
    if (std::string problem = readMessage(line, message, unreadable); !problem.empty())
        return problem;
    if (std::string error = readText(message, "error"); !error.empty())
        return error;
    const Json& tool = member(message, "tool");
    const auto state = readState(tool);
    if (!state)
        return unreadable;
    reply.tool = readTool(tool, *state);
    const Json& answer = member(message, "answer");
    reply.answer = {readText(answer, "text"), readText(answer, "error"), readText(answer, "model")};
    return {};
}

} // namespace octet::agent
