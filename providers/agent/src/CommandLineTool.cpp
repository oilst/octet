#include "CommandLineTool.h"
#include "companion_protocol.h"
#include "posix_io.h"
#include "program_search.h"
#include "temporary_folder.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <unistd.h>

namespace octet::agent {
namespace {

constexpr std::size_t kMaxReasonBytes = 300;
constexpr std::size_t kMaxModelNameBytes = 200;
constexpr std::size_t kMaxConversationIdBytes = 200;
/// After a cancel, somebody can wait for the end of the server.
constexpr std::chrono::milliseconds kCleanAfterCancel{2'000};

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

bool isConversationId(std::string_view id) {
    const auto isUsable = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
    };
    return !id.empty() && id.size() <= kMaxConversationIdBytes && id.front() != '-' &&
           std::all_of(id.begin(), id.end(), isUsable);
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

ConnectionStatus CommandLineTool::notSignedIn() const {
    return {ConnectionState::notSignedIn, name() + " needs a sign-in. Open Terminal, start " + programName() +
                                              " one time and sign in. Then try again."};
}

ConnectionStatus CommandLineTool::cannotStart(const std::string& reason) const {
    return {ConnectionState::error, "GrooveLM cannot start " + name() + ": " + reason + "."};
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
        return notSignedIn();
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

ModelAnswer CommandLineTool::fail(const ModelRequest& request, ConnectionStatus status) {
    setRunStatus(status);
    return {{}, std::move(status.message), request.model};
}

ModelAnswer CommandLineTool::runProgram(const ModelRequest& request, CancelToken& token) {
    if (token.isCancelled())
        return {{}, kCancelledMessage, request.model};
    if (!request.model.empty() && !isModelName(request.model))
        return {{}, "The name of the model is not valid. Select a different model.", request.model};
    const std::string executable = findExecutable();
    if (executable.empty())
        return fail(request, notInstalled());

    // The program starts in an empty folder. Its files are next to that folder, not in it.
    const Deadline deadline = after(limits_.run); // for both ways together
    const TemporaryFolder folder;
    RunFiles files{{}, folder.file("tool.log")};
    if (!request.schema.empty()) {
        files.schema = folder.file("schema.json");
        writeFile(files.schema, request.schema);
    }
    if (request.clip != nullptr) {
        if (auto audio = audioRun(request, files)) {
            ChildCommand& command = audio->run.command;
            command.executable = executable;
            command.environment = childEnvironment();
            command.folder = folder.makeFolder("audio");
            command.limit = limits_.run;
            if (auto answer = runWithAudio(request, std::move(*audio), token))
                return std::move(*answer);
        }
    }
    const ChildCommand command{executable,
                               runArguments(request, files),
                               childEnvironment(),
                               folder.makeFolder("work"),
                               runInput(request),
                               std::chrono::milliseconds(remainingMilliseconds(deadline))};
    const ChildResult result = runChild(command, token);
    if (result.end == ChildResult::End::cancelled)
        return {{}, kCancelledMessage, request.model};
    if (result.end != ChildResult::End::exited)
        return fail(request, describeFailure(result, {}));
    Output output = readOutput(result.output);
    if (result.code != 0 || !output.error.empty())
        return fail(request, describeFailure(result, output.error));

    setRunStatus({ConnectionState::connected, {}}); // also after an empty answer, because the tool works
    if (output.text.empty())
        return {{}, name() + " gave an empty answer. Try again.", request.model};
    return {std::move(output.text), {}, request.model.empty() ? output.model : request.model};
}

// --- a request with audio (F5) ---

std::optional<ModelAnswer> CommandLineTool::runWithAudio(const ModelRequest& request, AudioRun audio,
                                                         CancelToken& token) {
    const ChildCommand& command = audio.run.command;
    for (const auto& [path, text] : audio.files) {
        const std::filesystem::path file = std::filesystem::path(command.folder) / path;
        std::filesystem::create_directories(file.parent_path());
        writeFile(file.string(), text);
    }
    AcpResult result = runAcp(audio.run, token);
    // The tool stores its conversations. Without this, the audio would stay on the disk.
    deleteConversation(command.executable, command.folder, result.sessionId, token);
    if (result.end == AcpResult::End::noAudio)
        return std::nullopt;
    return finishAudioRun(request, std::move(result));
}

ModelAnswer CommandLineTool::finishAudioRun(const ModelRequest& request, AcpResult result) {
    if (result.end != AcpResult::End::answered) {
        if (result.child.end == ChildResult::End::cancelled)
            return {{}, kCancelledMessage, request.model};
        if (result.needsSignIn)
            return fail(request, notSignedIn());
        // The tool works, so these two are problems of the request and not of the connection.
        const auto failRequest = [&](std::string message) {
            setRunStatus({ConnectionState::connected, {}});
            return ModelAnswer{{}, std::move(message), request.model};
        };
        if (result.hasUsedTool)
            return failRequest(name() +
                               " used a tool. GrooveLM stopped the request, because all tools must be off.");
        if (result.isClipRefused)
            return failRequest(kClipRefused);
        return fail(request, describeFailure(result.child, result.error));
    }
    setRunStatus({ConnectionState::connected, {}});
    if (result.text.empty())
        return {{}, name() + " gave an empty answer. Try again.", request.model};
    return {std::move(result.text), {}, std::move(result.model), false, result.usedAudio};
}

/// A failure has no effect: the user has the answer, and the privacy text tells that a copy can stay. The
/// command must also run after a cancel. A cancel during the command thus starts it again with a short limit.
void CommandLineTool::deleteConversation(const std::string& executable, const std::string& folder,
                                         const std::string& sessionId, CancelToken& token) const {
    if (!isConversationId(sessionId))
        return;
    ChildCommand command{executable, cleanArguments(sessionId), childEnvironment(), folder,
                         {},         limits_.clean};
    if (command.arguments.empty())
        return;
    try {
        if (!token.isCancelled() && runChild(command, token).end != ChildResult::End::cancelled)
            return;
        command.limit = std::min(limits_.clean, kCleanAfterCancel);
        CancelToken own;
        runChild(command, own);
    } catch (const std::exception&) { // there are no more descriptors
    }
}

} // namespace octet::agent
