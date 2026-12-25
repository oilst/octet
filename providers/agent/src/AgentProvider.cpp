#include "octet/agent/AgentProvider.h"
#include "companion_protocol.h"
#include "posix_io.h"
#include <atomic>
#include <cerrno>
#include <cstring>
#include <exception>
#include <mutex>
#include <utility>

namespace octet {
namespace {

using namespace agent;

std::string connectMessage(int error) {
    switch (error) {
    case ENOENT:
    case ECONNREFUSED:
        return "The Octet Companion app is not running. Open Octet Companion, then try again.";
    case EPERM:
    case EACCES:
        return "This host blocks the connection to the Octet Companion app. Enter an API key in the model "
               "settings, or use a different host.";
    default:
        return std::string("Octet cannot connect to the companion app: ") + std::strerror(error) + ".";
    }
}

std::string transferMessage(IoEnd end) {
    switch (end) {
    case IoEnd::closed:
        return "The companion app closed the connection. Make sure that it still runs, then try again.";
    case IoEnd::timedOut:
        return "The companion app does not answer. Quit it, open it again, then try again.";
    case IoEnd::tooLong:
        return "The answer of the companion app is too long. Try again.";
    default:
        return std::string("The connection to the companion app failed: ") + std::strerror(errno) + ".";
    }
}

/// Sends one line and reads one line. `end` is `done` if there is an answer. If not, `problem` has the
/// reason for the user.
struct Exchange {
    IoEnd end = IoEnd::failed;
    std::string problem;
    std::string answer;
};

Exchange exchangeLines(const std::string& path, std::string_view request, Deadline deadline, int wake) {
    sockaddr_un address{};
    if (std::string problem = makeAddress(path, address); !problem.empty())
        return {IoEnd::failed, std::move(problem), {}};
    const Descriptor socket = makeSocket();
    if (const int error = connectTo(socket.get(), address, wake, deadline); error != 0)
        return {error == ECANCELED ? IoEnd::cancelled : IoEnd::failed, connectMessage(error), {}};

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
    /// Each look starts the tool, so only the first refresh() and lookAgain() ask for one.
    std::atomic<bool> needsLook{true};
    std::atomic<bool> isUserCheck{false};
    mutable std::mutex mutex;
    ToolReport tool{.name = kDefaultToolName, .isInstalled = false, .status = {}, .models = {}};

    /// Updates the status. Returns an empty text, or the reason why there is no reply.
    std::string request(const Request& request, std::chrono::milliseconds limit, CancelToken& token,
                        Reply& reply) {
        try {
            const std::string line = writeRequest(request);
            if (line.size() > kMaxRequestBytes)
                return "The request is too long for the companion app."; // the connection has no problem
            return finish(exchange(line, limit, token), reply);
        } catch (const std::exception& e) {
            return fail(std::string("Octet cannot ask the companion app: ") + e.what() + ".");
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

AgentProvider::AgentProvider(std::string socketPath) : AgentProvider(std::move(socketPath), Limits()) {}

AgentProvider::AgentProvider(std::string socketPath, Limits limits) : impl_(std::make_unique<Impl>()) {
    impl_->path = std::move(socketPath);
    impl_->limits = limits;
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
    std::vector<ModelChoice> models{{"", "Default of " + impl_->tool.name}};
    models.insert(models.end(), impl_->tool.models.begin(), impl_->tool.models.end());
    return models;
}

void AgentProvider::lookAgain() {
    impl_->isUserCheck = true;
}

void AgentProvider::refresh(CancelToken& token) {
    Request request;
    request.isUserCheck = impl_->isUserCheck.exchange(false);
    request.isNewLook = impl_->needsLook.exchange(false) || request.isUserCheck;
    Reply reply;
    if (impl_->request(request, impl_->limits.status, token, reply).empty())
        return;
    // The companion can be a new one the next time, and it did not do the check of the user.
    impl_->needsLook = true;
    if (request.isUserCheck)
        impl_->isUserCheck = true;
}

ModelAnswer AgentProvider::send(const ModelRequest& model, CancelToken& token) {
    Reply reply;
    std::string problem =
        impl_->request({Request::Kind::run, false, false, model}, impl_->limits.run, token, reply);
    ModelAnswer answer = std::move(reply.answer);
    if (problem.empty() && answer.text.empty() && answer.error.empty())
        problem = "The companion app sent an empty answer. Try again.";
    if (!problem.empty())
        answer = {{}, std::move(problem), {}};
    if (answer.model.empty())
        answer.model = model.model;
    return answer;
}

} // namespace octet
