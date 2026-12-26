#include "octet/agent/AgentProvider.h"
#include "companion_protocol.h"
#include "posix_io.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <exception>
#include <mutex>
#include <utility>

namespace octet {
namespace {

using namespace agent;

constexpr const char* kServerStopped = "The server for the agent tool stopped. Try again.";

std::string connectMessage(int error) {
    switch (error) {
    case ENOENT:
    case ECONNREFUSED:
        return "No program starts the agent tool now. Open the newest version of GrooveLM Companion or of "
               "the "
               "GrooveLM app, then try again.";
    case EPERM:
    case EACCES:
        return "This host blocks the connection to GrooveLM Companion and to the GrooveLM app. Enter an API "
               "key in "
               "the model "
               "settings, or use a different host.";
    default:
        return std::string("GrooveLM cannot connect to the server for the agent tool: ") +
               std::strerror(error) + ".";
    }
}

std::string transferMessage(IoEnd end) {
    switch (end) {
    case IoEnd::closed:
        return "The server for the agent tool closed the connection. Make sure that GrooveLM Companion or "
               "the "
               "GrooveLM "
               "app still runs, then try again.";
    case IoEnd::timedOut:
        return "The server for the agent tool does not answer. Quit GrooveLM Companion and the GrooveLM app, "
               "open "
               "one of "
               "them again, then try again.";
    case IoEnd::tooLong:
        return "The answer of the agent tool is too long. Try again.";
    default:
        return std::string("The connection to the server for the agent tool failed: ") +
               std::strerror(errno) + ".";
    }
}

/// Sends one line and reads one line. `end` is `done` if there is an answer. If not, `problem` has the
/// reason for the user.
struct Exchange {
    IoEnd end = IoEnd::failed;
    std::string problem;
    std::string answer;
    bool isConnected = true;
};

Exchange exchangeLines(const std::string& path, std::string_view request, Deadline deadline, int wake) {
    sockaddr_un address{};
    if (std::string problem = makeAddress(path, address); !problem.empty())
        return {IoEnd::failed, std::move(problem), {}};
    const Descriptor socket = makeSocket();
    if (const int error = connectTo(socket.get(), address, wake, deadline); error != 0)
        return {error == ECANCELED ? IoEnd::cancelled : IoEnd::failed, connectMessage(error), {}, false};

    Exchange result;
    result.end = writeAll(socket.get(), request, wake, deadline);
    // A companion that refuses the request closes the connection early, but its answer has the reason.
    if (result.end == IoEnd::done || result.end == IoEnd::closed)
        result.end = readLine(socket.get(), result.answer, kMaxReplyBytes, wake, deadline);
    if (result.end != IoEnd::done)
        result.problem = transferMessage(result.end);
    return result;
}

} // namespace

struct AgentProvider::Impl {
    std::string path;
    Limits limits;
    ServerStarter startServer;
    /// Each look starts the tool, so only the first refresh() and lookAgain() ask for one.
    std::atomic<bool> needsLook{true};
    std::atomic<bool> isUserCheck{false};
    mutable std::mutex mutex;
    ToolReport tool{.name = kDefaultToolName, .isInstalled = false, .status = {}, .models = {}};

    /// Returns why this program has no server, or an empty text.
    std::string prepare() {
        if (!startServer)
            return {};
        try {
            ServerStart start = startServer();
            if (start.isNew)
                needsLook = true; // it knows nothing about the tool
            return std::move(start.problem);
        } catch (const std::exception& e) {
            return std::string("GrooveLM cannot start the server for the agent tool: ") + e.what() + ".";
        }
    }

    /// Updates the status. Returns an empty text, or the reason why there is no reply. `startProblem` comes
    /// from prepare(). It matters only if there is also no other program with a server.
    std::string request(const Request& request, const std::string& startProblem,
                        std::chrono::milliseconds limit, CancelToken& token, Reply& reply) {
        try {
            const std::string line = writeRequest(request);
            if (isTooLong(request, line))
                return kTooLongMessage; // the connection has no problem
            Exchange result = exchange(line, limit, token);
            if (!result.isConnected && !startProblem.empty())
                result.problem = startProblem;
            else if (startServer && (!result.isConnected || result.end == IoEnd::closed))
                result.problem = kServerStopped; // this program starts a new one for the next question
            return finish(std::move(result), reply);
        } catch (const std::exception& e) {
            return fail(std::string("GrooveLM cannot ask the server for the agent tool: ") + e.what() + ".");
        }
    }

private:
    Exchange exchange(const std::string& line, std::chrono::milliseconds limit, CancelToken& token) const {
        const WakePipe wake;
        const CancelToken::Scope scope(token, [&wake] { wake.signal(); });
        return exchangeLines(path, line, after(limit), wake.descriptor());
    }

    std::string finish(Exchange exchange, Reply& reply) {
        if (exchange.end == IoEnd::cancelled)
            return kCancelledMessage;
        if (exchange.end != IoEnd::done)
            return fail(std::move(exchange.problem));
        if (std::string problem = readReply(exchange.answer, reply); !problem.empty())
            return fail(std::move(problem));
        const std::lock_guard lock(mutex);
        tool = reply.tool;
        if (tool.name.empty())
            tool.name = kDefaultToolName;
        return {};
    }

    std::string fail(std::string message) {
        const std::lock_guard lock(mutex);
        tool.status = {ConnectionState::error, message};
        return message;
    }
};

AgentProvider::AgentProvider(std::string socketPath, ServerStarter startServer)
    : AgentProvider(std::move(socketPath), Limits(), std::move(startServer)) {}

AgentProvider::AgentProvider(std::string socketPath, Limits limits, ServerStarter startServer)
    : impl_(std::make_unique<Impl>()) {
    impl_->path = std::move(socketPath);
    impl_->limits = limits;
    impl_->startServer = std::move(startServer);
}

AgentProvider::~AgentProvider() = default;

std::string AgentProvider::name() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->tool.name;
}

ConnectionStatus AgentProvider::status() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->tool.status;
}

std::vector<ModelChoice> AgentProvider::models() const {
    const std::lock_guard lock(impl_->mutex);
    // The program cannot see the default model of the tool, so the server decides about the audio (F5).
    std::vector<ModelChoice> models{
        {"", "Default of " + impl_->tool.name, true, false, AudioInput::unknown}};
    models.insert(models.end(), impl_->tool.models.begin(), impl_->tool.models.end());
    return models;
}

void AgentProvider::lookAgain() {
    impl_->isUserCheck = true;
}

void AgentProvider::refresh(CancelToken& token) {
    const std::string startProblem = impl_->prepare();
    Request request;
    request.isUserCheck = impl_->isUserCheck.exchange(false);
    request.isNewLook = impl_->needsLook.exchange(false) || request.isUserCheck;
    Reply reply;
    if (impl_->request(request, startProblem, impl_->limits.status, token, reply).empty())
        return;
    // The server can be a new one the next time, and it did not do the check of the user.
    impl_->needsLook = true;
    if (request.isUserCheck)
        impl_->isUserCheck = true;
}

/// F5. False also for a model that is not in the list, because nobody knows if it hears audio.
bool AgentProvider::canHear(const std::string& id) const {
    const auto list = models();
    return std::any_of(list.begin(), list.end(), [&](const ModelChoice& choice) {
        return choice.id == id && choice.audio != AudioInput::none;
    });
}

ModelAnswer AgentProvider::send(const ModelRequest& model, CancelToken& token) {
    const std::string startProblem = impl_->prepare();
    Request request{Request::Kind::run, false, false, model};
    if (!canHear(model.model))
        request.model.clip.reset();
    Reply reply;
    std::string problem = impl_->request(request, startProblem, impl_->limits.run, token, reply);
    ModelAnswer answer = std::move(reply.answer);
    if (problem.empty() && answer.text.empty() && answer.error.empty())
        problem = "The agent tool gave an empty answer. Try again.";
    if (!problem.empty())
        answer = {{}, std::move(problem), {}};
    if (answer.model.empty())
        answer.model = model.model;
    return answer;
}

} // namespace octet
