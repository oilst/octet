// The bodies of the Claude API that the tests use, and a provider with a fake transport.
#pragma once
#include "FakeTransport.h"
#include "octet/claude/ClaudeProvider.h"
#include <atomic>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace octet::test {

using Json = nlohmann::json;

inline const std::string kTestKey = "test-key-1234567890";

inline std::string event(const Json& data, const std::string& lineEnd = "\n") {
    return "event: " + data["type"].get<std::string>() + lineEnd + "data: " + data.dump() + lineEnd + lineEnd;
}
inline std::string messageStart(const std::string& model) {
    return event({{"type", "message_start"}, {"message", {{"id", "msg_1"}, {"model", model}}}});
}
inline std::string blockStart(int index, const Json& block) {
    return event({{"type", "content_block_start"}, {"index", index}, {"content_block", block}});
}
inline std::string blockDelta(int index, const Json& delta) {
    return event({{"type", "content_block_delta"}, {"index", index}, {"delta", delta}});
}
inline std::string blockStop(int index) {
    return event({{"type", "content_block_stop"}, {"index", index}});
}
inline std::string textDelta(int index, const std::string& text) {
    return blockDelta(index, {{"type", "text_delta"}, {"text", text}});
}
/// A complete text block in two deltas.
inline std::string textBlock(int index, const std::string& text) {
    const std::size_t half = text.size() / 2;
    return blockStart(index, {{"type", "text"}, {"text", ""}}) + textDelta(index, text.substr(0, half)) +
           textDelta(index, text.substr(half)) + blockStop(index);
}
inline std::string fallbackBlock(int index, const std::string& from, const std::string& to) {
    const Json block = {{"type", "fallback"}, {"from", {{"model", from}}}, {"to", {{"model", to}}}};
    return blockStart(index, block) + blockStop(index);
}
inline std::string messageEnd(const std::string& stopReason, const Json& usage = {{"output_tokens", 12}}) {
    return event({{"type", "message_delta"}, {"delta", {{"stop_reason", stopReason}}}, {"usage", usage}}) +
           event({{"type", "message_stop"}});
}
inline std::string message(const std::string& text, const std::string& stopReason = "end_turn",
                           const std::string& model = "claude-opus-5-6") {
    return messageStart(model) + textBlock(0, text) + messageEnd(stopReason);
}
inline Json errorObject(const std::string& type, const std::string& text = "internal text") {
    return {{"type", "error"}, {"error", {{"type", type}, {"message", text}}}};
}
inline FakeReply errorReply(int status, const std::string& type, const std::string& text = "internal text") {
    return {status, errorObject(type, text).dump(), {}, {}, false};
}
inline FakeReply answerReply(const std::string& body) {
    return {200, body, {}, {}, false};
}

struct ClaudeRig {
    using Clock = ClaudeProvider::Clock;

    std::shared_ptr<FakeTransport> transport = std::make_shared<FakeTransport>();
    std::atomic<Clock::duration> time{Clock::duration::zero()};
    std::atomic<int> keyReads{0};
    ApiKey key{kTestKey, {}}; // change it only while no request runs
    ClaudeProvider provider{transport,
                            [this] {
                                ++keyReads;
                                return key;
                            },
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
    ModelAnswer send(const std::string& model = "") { return provider.send(request(model), token); }
    ModelAnswer send(FakeReply reply, const std::string& model = "") {
        transport->add(std::move(reply));
        return send(model);
    }
    ConnectionStatus refresh(FakeReply reply = {200, "{\"data\":[]}", {}, {}, false}) {
        transport->add(std::move(reply));
        provider.refresh(token);
        return provider.status();
    }
    ConnectionState state() const { return provider.status().state; }
    std::size_t requestCount() const { return transport->requests().size(); }
};

inline bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

} // namespace octet::test
