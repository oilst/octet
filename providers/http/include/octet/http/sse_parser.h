// Splits a body with server-sent events into the data of each event.
#pragma once
#include <functional>
#include <string>
#include <string_view>

namespace octet {

/// Accepts pieces that are cut at any byte. An event without its empty line at the end does not count.
class SseParser {
public:
    explicit SseParser(std::function<void(const std::string&)> onEvent) : onEvent_(std::move(onEvent)) {}

    void feed(std::string_view piece) {
        for (std::size_t end = piece.find('\n'); end != std::string_view::npos; end = piece.find('\n')) {
            line_ += piece.substr(0, end);
            piece.remove_prefix(end + 1);
            if (line_.ends_with('\r'))
                line_.pop_back();
            readLine(line_);
            line_.clear();
        }
        line_ += piece;
    }

private:
    /// The name of the event is not necessary, because the data of the API has the type also.
    void readLine(std::string_view line) {
        constexpr std::string_view field = "data:";
        if (line.empty()) {
            if (hasData_)
                onEvent_(data_);
            data_.clear();
            hasData_ = false;
        } else if (line.starts_with(field)) {
            line.remove_prefix(field.size());
            if (line.starts_with(' '))
                line.remove_prefix(1);
            if (hasData_)
                data_ += '\n';
            data_ += line;
            hasData_ = true;
        }
    }

    std::function<void(const std::string&)> onEvent_;
    std::string line_; // the start of a line that is not complete
    std::string data_;
    bool hasData_ = false;
};

} // namespace octet
