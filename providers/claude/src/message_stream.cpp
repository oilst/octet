#include "message_stream.h"
#include <algorithm>

namespace octet {
namespace {

using Json = nlohmann::json;

/// Changes the target only if the event has a usable text.
void readInto(std::string& target, const Json& value) {
    if (std::string text = readText(value); !text.empty())
        target = std::move(text);
}

} // namespace

bool MessageStream::hasText() const {
    return std::any_of(textBlocks_.begin(), textBlocks_.end(),
                       [](const std::string& text) { return !text.empty(); });
}

std::string MessageStream::text() const {
    if (textBlocks_.empty())
        return {};
    // If the first model stops in the middle of its text, the next model can continue that text in a new
    // block. Then only all the blocks together are the JSON text.
    if (hasFallback_ && !Json::accept(textBlocks_.back())) {
        std::string all;
        for (const std::string& text : textBlocks_)
            all += text;
        if (Json::accept(all))
            return all;
    }
    return textBlocks_.back();
}

void MessageStream::readEvent(const std::string& data) {
    const Json event = Json::parse(data, nullptr, false);
    const std::string type = readText(member(event, "type"));
    if (type == "message_start") {
        readInto(model_, member(member(event, "message"), "model"));
    } else if (type == "content_block_start") {
        startBlock(member(event, "content_block"));
    } else if (type == "content_block_delta") {
        const Json& delta = member(event, "delta");
        if (readText(member(delta, "type")) != "text_delta")
            return;
        if (textBlocks_.empty())
            textBlocks_.emplace_back();
        textBlocks_.back() += readText(member(delta, "text"));
    } else if (type == "message_delta") {
        readInto(stopReason_, member(member(event, "delta"), "stop_reason"));
        readUsage(member(event, "usage"));
    } else if (type == "message_stop") {
        isComplete_ = true;
    } else if (type == "error") {
        error_ = readApiError(event);
    }
}

void MessageStream::startBlock(const Json& block) {
    const std::string type = readText(member(block, "type"));
    if (type == "text") {
        textBlocks_.push_back(readText(member(block, "text")));
    } else if (type == "fallback") {
        hasFallback_ = true;
        readInto(model_, member(member(block, "to"), "model"));
    }
}

/// Some answers of a fallback model have no fallback block, but the usage names the model.
void MessageStream::readUsage(const Json& usage) {
    const Json& iterations = member(usage, "iterations");
    if (!iterations.is_array())
        return;
    for (const Json& iteration : iterations)
        if (readText(member(iteration, "type")) == "fallback_message")
            readInto(model_, member(iteration, "model"));
}

} // namespace octet
