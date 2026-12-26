#include "child_dialogue.h"
#include <utility>

namespace octet::agent {

ChildDialogue::ChildDialogue(const ChildCommand& command, CancelToken& token)
    : scope_(token, [this] { wake_.signal(); }), deadline_(after(command.limit)) {
    streams_.addInput(command.input);
    if (const int error = streams_.start(child_, command); error != 0) {
        end_ = ChildResult::End::notStarted;
        result_.code = error;
    }
}

void ChildDialogue::move() {
    end_ = moveData(streams_, child_, wake_.descriptor(), deadline_, result_);
}

bool ChildDialogue::write(std::string_view line) {
    if (end_)
        return false;
    streams_.addInput(line);
    streams_.addInput("\n");
    while (!end_ && streams_.hasInput())
        move();
    return !end_ && streams_.isInputOpen();
}

std::optional<std::string_view> ChildDialogue::readLine() {
    const std::string& output = result_.output;
    for (;;) {
        if (end_ && *end_ != ChildResult::End::exited) // for example, the user cancelled
            return std::nullopt;
        const std::size_t lineEnd = output.find('\n', searched_);
        if (lineEnd != std::string::npos) {
            const std::size_t start = std::exchange(nextLine_, lineEnd + 1);
            searched_ = nextLine_;
            return std::string_view(output).substr(start, lineEnd - start);
        }
        searched_ = output.size();
        if (end_ || !streams_.isOutputOpen()) {
            const std::size_t start = std::exchange(nextLine_, output.size());
            if (start == output.size())
                return std::nullopt;
            return std::string_view(output).substr(start);
        }
        move();
    }
}

ChildResult ChildDialogue::finish(std::string_view lastLine) {
    result_.output.clear();
    result_.end = end_.value_or(ChildResult::End::exited);
    if (result_.end == ChildResult::End::notStarted)
        return std::move(result_);
    if (!lastLine.empty() && !streams_.hasInput()) {
        streams_.addInput(lastLine);
        streams_.addInput("\n");
        streams_.writeInput();
    }
    if (!end_ || *end_ != ChildResult::End::exited)
        child_.terminate();
    result_.code = child_.stop();
    return std::move(result_);
}

} // namespace octet::agent
