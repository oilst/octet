#include "answer_stream.h"

namespace octet::openrouter {
namespace {

using Json = nlohmann::json;

/// Changes the target only if the chunk has a usable text.
void readInto(std::string& target, const Json& value) {
    if (std::string text = readText(value); !text.empty())
        target = std::move(text);
}

const Json& firstChoice(const Json& chunk) {
    static const Json none;
    const Json& choices = member(chunk, "choices");
    return choices.is_array() && !choices.empty() ? choices.front() : none;
}

} // namespace

/// The text "[DONE]" at the end of the stream is not JSON, so nothing here reads it. The finish reason shows
/// that the answer is complete. It comes two times, because the chunk with the usage repeats it.
void AnswerStream::readChunk(const std::string& data) {
    const Json chunk = Json::parse(data, nullptr, false);
    const Json& choice = firstChoice(chunk);
    const Json& delta = member(choice, "delta");
    readInto(model_, member(chunk, "model"));
    readInto(finishReason_, member(choice, "finish_reason"));
    text_ += readText(member(delta, "content"));
    hasRefusal_ |= !readText(member(delta, "refusal")).empty();
    if (!member(chunk, "error").is_null())
        error_ = readApiError(chunk);
    else if (!member(choice, "error").is_null() || (finishReason_ == "error" && !error_))
        error_ = readApiError(choice);
}

} // namespace octet::openrouter
