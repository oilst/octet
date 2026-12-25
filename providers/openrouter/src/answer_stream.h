// Collects the chunks of one streamed answer of the chat completions API.
#pragma once
#include "api_error.h"
#include "octet/http/sse_parser.h"
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace octet::openrouter {

class AnswerStream {
public:
    AnswerStream() : parser_([this](const std::string& data) { readChunk(data); }) {}
    AnswerStream(const AnswerStream&) = delete;
    AnswerStream& operator=(const AnswerStream&) = delete;

    void feed(std::string_view piece) { parser_.feed(piece); }

    /// Empty if the connection stopped before the end of the answer.
    const std::string& finishReason() const { return finishReason_; }
    /// The model that wrote the answer, or empty if no chunk names it.
    const std::string& model() const { return model_; }
    /// The error in the stream, if there was one.
    const std::optional<ApiError>& error() const { return error_; }
    /// True if the model explained in its own words why it does not answer.
    bool hasRefusal() const { return hasRefusal_; }
    const std::string& text() const { return text_; }

private:
    void readChunk(const std::string& data);

    SseParser parser_;
    std::string text_;
    std::string finishReason_;
    std::string model_;
    std::optional<ApiError> error_;
    bool hasRefusal_ = false;
};

} // namespace octet::openrouter
