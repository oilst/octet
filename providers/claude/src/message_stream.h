// Collects the events of one streamed answer of the Messages API.
#pragma once
#include "api_error.h"
#include "octet/http/sse_parser.h"
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

class MessageStream {
public:
    MessageStream() : parser_([this](const std::string& data) { readEvent(data); }) {}
    MessageStream(const MessageStream&) = delete;
    MessageStream& operator=(const MessageStream&) = delete;

    void feed(std::string_view piece) { parser_.feed(piece); }

    /// False if the connection stopped before the end of the answer.
    bool isComplete() const { return isComplete_; }
    const std::string& stopReason() const { return stopReason_; }
    /// The model that wrote the answer, or empty if no event names it.
    const std::string& model() const { return model_; }
    /// The error event, if there was one.
    const std::optional<ApiError>& error() const { return error_; }
    bool hasText() const;
    /// The last text block.
    std::string text() const;

private:
    void readEvent(const std::string& data);
    void startBlock(const nlohmann::json& block);
    void readUsage(const nlohmann::json& usage);

    SseParser parser_;
    std::vector<std::string> textBlocks_;
    std::string stopReason_;
    std::string model_;
    std::optional<ApiError> error_;
    bool hasFallback_ = false;
    bool isComplete_ = false;
};

} // namespace octet
