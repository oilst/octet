#include "CommandLineTool.h"
#include "companion_protocol.h"
#include "posix_io.h"
#include "program_search.h"
#include "temporary_folder.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <unistd.h>

namespace octet::agent {
namespace {

constexpr std::size_t kMaxReasonBytes = 300;
constexpr std::size_t kMaxModelNameBytes = 200;

void writeFile(const std::string& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
    file.close();
    if (!file)
        throw std::runtime_error("it cannot write a temporary file");
}

std::string toLowerCase(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return text;
}

/// The end of the text on one line, because a tool writes the reason last.
std::string shortReason(const std::string& text) {
    std::string line;
    for (const char c : text) {
        const bool isSpace = static_cast<unsigned char>(c) <= ' ';
        if (!isSpace)
            line += c;
        else if (!line.empty() && line.back() != ' ')
            line += ' ';
    }
    if (!line.empty() && line.back() == ' ')
        line.pop_back();
    if (line.size() <= kMaxReasonBytes)
        return line;
    std::size_t start = line.size() - kMaxReasonBytes;
    while (start < line.size() && (static_cast<unsigned char>(line[start]) & 0xC0u) == 0x80u)
        ++start; // not inside a character
    return "..." + line.substr(start);
}

std::string withReason(std::string message, const std::string& reason) {
    return reason.empty() ? message : message + " It reported: " + reason;
}

} // namespace

bool isModelName(std::string_view name) {
    const auto isUsable = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               std::string_view("-._:/@").find(c) != std::string_view::npos;
    };
    return !name.empty() && name.size() <= kMaxModelNameBytes && name.front() != '-' &&
           std::all_of(name.begin(), name.end(), isUsable);
}

CommandLineTool::CommandLineTool(std::string executable, AgentToolLimits limits)
    : executable_(std::move(executable)), limits_(limits) {}

ConnectionStatus CommandLineTool::status() const {
    const std::lock_guard lock(mutex_);
    return status_;
}

bool CommandLineTool::isInstalled() const {
    const std::lock_guard lock(mutex_);
    return isInstalled_;
}

std::vector<ModelChoice> CommandLineTool::models() const {
    const std::lock_guard lock(mutex_);
    return models_;
}

void CommandLineTool::setRunStatus(ConnectionStatus status) {
    const std::lock_guard lock(mutex_);
    limit_.reset();
    if (status.state == ConnectionState::rateLimited)
        limit_ = {status, std::chrono::steady_clock::now() + limits_.limitHold};
    status_ = std::move(status);
    ++runStatusCount_;
}

void CommandLineTool::forgetLimit() {
    const std::lock_guard lock(mutex_);
    limit_.reset();
}

std::string CommandLineTool::findExecutable() const {
    if (executable_.empty())
        return findProgram(programName());
    return ::access(executable_.c_str(), X_OK) == 0 ? executable_ : std::string();
}

ConnectionStatus CommandLineTool::notInstalled() const {
    return {ConnectionState::notConnected, name() + " is not installed. Install the command line tool " +
                                               programName() + ", then try again."};
}

ConnectionStatus CommandLineTool::cannotStart(const std::string& reason) const {
    return {ConnectionState::error, "The companion app cannot start " + name() + ": " + reason + "."};
}

ConnectionStatus CommandLineTool::describeFailure(const ChildResult& result,
                                                  const std::string& reportedError) const {
    switch (result.end) {
    case ChildResult::End::notStarted:
        return cannotStart(std::strerror(result.code));
    case ChildResult::End::timedOut:
        return {ConnectionState::error, name() + " did not answer in time. Try again."};
    case ChildResult::End::tooMuchOutput:
        return {ConnectionState::error, "The answer of " + name() + " is too long. Try again."};
    default:
        break;
    }
    const std::string reason = shortReason(reportedError.empty() ? result.errors : reportedError);
    switch (readFailure(toLowerCase(reportedError + "\n" + result.errors))) {
    case ConnectionState::notSignedIn:
        return {ConnectionState::notSignedIn, name() + " needs a sign-in. Open Terminal, start " +
                                                  programName() + " one time and sign in. Then try again."};
    case ConnectionState::rateLimited:
        return {ConnectionState::rateLimited,
                withReason(name() + " reached a limit of your plan. Wait for some time, then try again.",
                           reason)};
    default:
        return {ConnectionState::error, withReason(name() + " did not complete the request.", reason)};
    }
}

void CommandLineTool::refresh(CancelToken& token) {
    try {
        look(token);
    } catch (const std::exception& e) {
        const std::lock_guard lock(mutex_);
        status_ = cannotStart(e.what());
    }
}

void CommandLineTool::look(CancelToken& token) {
    if (token.isCancelled())
        return;
    const std::string executable = findExecutable();
    if (executable.empty()) {
        const std::lock_guard lock(mutex_);
        isInstalled_ = false;
        models_.clear();
        status_ = notInstalled();
        return;
    }
    const std::uint64_t runsBefore = [&] {
        const std::lock_guard lock(mutex_);
        return runStatusCount_;
    }();
    const TemporaryFolder folder;
    const ChildCommand command{executable, listArguments(), childEnvironment(), folder.makeFolder("work"),
                               {},         limits_.look};
    const ChildResult result = runChild(command, token);
    if (result.end == ChildResult::End::cancelled)
        return;
    const bool isGood = result.end == ChildResult::End::exited && result.code == 0;
    auto status = isGood ? ConnectionStatus{ConnectionState::connected, {}} : describeFailure(result, {});
    auto models = isGood ? readModels(result.output) : std::vector<ModelChoice>();

    const std::lock_guard lock(mutex_);
    isInstalled_ = true;
    // A run that ended during the look knows more, for example that a limit is reached.
    const bool isAtLimit = limit_ && std::chrono::steady_clock::now() < limit_->end;
    if (runStatusCount_ == runsBefore)
        status_ = isGood && isAtLimit ? limit_->status : std::move(status);
    if (isGood)
        models_ = std::move(models);
}

ModelAnswer CommandLineTool::run(const ModelRequest& request, CancelToken& token) {
    try {
        return runProgram(request, token);
    } catch (const std::exception& e) {
        ConnectionStatus status = cannotStart(e.what());
        setRunStatus(status);
        return {{}, std::move(status.message), request.model};
    }
}

ModelAnswer CommandLineTool::runProgram(const ModelRequest& request, CancelToken& token) {
    if (token.isCancelled())
        return {{}, kCancelledMessage, request.model};
    if (!request.model.empty() && !isModelName(request.model))
        return {{}, "The name of the model is not valid. Select a different model.", request.model};
    const auto fail = [&](ConnectionStatus status) {
        setRunStatus(status);
        return ModelAnswer{{}, std::move(status.message), request.model};
    };
    const std::string executable = findExecutable();
    if (executable.empty())
        return fail(notInstalled());

    // The program starts in an empty folder. Its files are next to that folder, not in it.
    const TemporaryFolder folder;
    RunFiles files{{}, folder.file("tool.log")};
    if (!request.schema.empty()) {
        files.schema = folder.file("schema.json");
        writeFile(files.schema, request.schema);
    }
    const ChildCommand command{executable,         runArguments(request, files),
                               childEnvironment(), folder.makeFolder("work"),
                               runInput(request),  limits_.run};
    const ChildResult result = runChild(command, token);
    if (result.end == ChildResult::End::cancelled)
        return {{}, kCancelledMessage, request.model};
    if (result.end != ChildResult::End::exited)
        return fail(describeFailure(result, {}));
    Output output = readOutput(result.output);
    if (result.code != 0 || !output.error.empty())
        return fail(describeFailure(result, output.error));

    setRunStatus({ConnectionState::connected, {}}); // also after an empty answer, because the tool works
    if (output.text.empty())
        return {{}, name() + " gave an empty answer. Try again.", request.model};
    return {std::move(output.text), {}, request.model.empty() ? output.model : request.model};
}

} // namespace octet::agent
